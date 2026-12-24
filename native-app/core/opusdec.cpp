// opusdec.cpp: see opusdec.h. Own Ogg demuxer (page index built once at Open) + libopus packets.
#include "opusdec.h"
#include "vorbisdec.h"   // OggHeadPackets
#include <stdlib.h>
#include <string.h>
#include "opus/include/opus.h"

namespace yt {

static const int kMaxFrame = 5760;       // 120 ms at 48 kHz: the longest Opus packet
static const long long kPreRoll = 3840;  // 80 ms decoded and dropped before a seek target (RFC 7845 4.6)

static unsigned int Le16(const unsigned char* p) { return (unsigned int)p[0] | ((unsigned int)p[1] << 8); }
static unsigned int Le32(const unsigned char* p) { return Le16(p) | (Le16(p + 2) << 16); }

struct OggPage {
    size_t off;                          // of "OggS"
    long long gran;                      // -1: no packet ends on this page
};

struct OpusDecoder::Impl {
    unsigned char* data;
    size_t size;
    Vec<OggPage> pages;                  // pages of the Opus stream only, in file order
    ::OpusDecoder* dec;
    short* pcm;                          // kMaxFrame * channels
    FlacInfo info;
    const char* err;
    long long preskip, startRaw, endRaw; // raw = 48 kHz sample count incl. pre-skip (granule units)
    size_t audioPage;                    // first page after the two headers
    // packet reader
    size_t pg; int seg; size_t segOff; bool inPkt;
    Vec<unsigned char> pkt;
    long long raw;                       // raw position of the next packet's first sample
    long long skipTo;                    // raw samples before this are decoded but not output
    Impl() : data(0), size(0), dec(0), pcm(0), err(""), preskip(0), startRaw(0), endRaw(0), audioPage(0),
             pg(0), seg(0), segOff(0), inPkt(false), raw(0), skipTo(0) {}
    ~Impl() { Close(); }
    void Close() {
        if (dec) opus_decoder_destroy(dec);
        dec = 0;
        delete[] pcm; pcm = 0;
        free(data); data = 0;
        size = 0;
        pages.clear();
    }
    const unsigned char* Hdr(size_t i) const { return data + pages[i].off; }
    void At(size_t aPage) { pg = aPage; seg = 0; segOff = 0; inPkt = false; pkt.clear(); }
    // Next complete packet into pkt; false at the end. aPageOut: page it ends on.
    bool NextPacket(size_t* aPageOut = 0) {
        while (pg < pages.size()) {
            const unsigned char* h = Hdr(pg);
            int nseg = h[26];
            const unsigned char* lace = h + 27;
            const unsigned char* body = lace + nseg;
            if (seg == 0 && segOff == 0) {
                bool cont = (h[5] & 1) != 0;
                if (!cont && inPkt) { pkt.clear(); inPkt = false; }      // unfinished packet: drop it
                if (cont && !inPkt) {                                    // tail of a packet we never saw
                    while (seg < nseg) { int l = lace[seg]; segOff += (size_t)l; seg++; if (l < 255) break; }
                }
            }
            while (seg < nseg) {
                int l = lace[seg++];
                for (int k = 0; k < l; k++) pkt.push_back(body[segOff + (size_t)k]);
                segOff += (size_t)l;
                inPkt = true;
                if (l < 255) { inPkt = false; if (aPageOut) *aPageOut = pg; return true; }
            }
            pg++; seg = 0; segOff = 0;
        }
        return false;
    }
    void Restart(size_t aPage, long long aRaw, long long aSkipTo) {
        At(aPage);
        raw = aRaw;
        skipTo = aSkipTo;
        opus_decoder_ctl(dec, OPUS_RESET_STATE);
    }
};

static bool ParseHead(const Vec<unsigned char>& p, int& aCh, long long& aPreskip, int& aGain) {
    if (p.size() < 19 || memcmp(&p[0], "OpusHead", 8) != 0 || (p[8] & 0xF0) != 0) return false;
    aCh = p[9];
    aPreskip = (long long)Le16(&p[10]);
    aGain = (int)(short)Le16(&p[16]);                       // Q7.8 dB
    // shortcut: mapping family 0 only (mono / stereo); multichannel family 1 files are rejected
    return p[18] == 0 && aCh >= 1 && aCh <= 2;
}

OpusDecoder::OpusDecoder() : iImpl(new Impl) {}
OpusDecoder::~OpusDecoder() { delete iImpl; }

bool OpusDecoder::Open(FlacInput* aIn) {
    Impl& m = *iImpl;
    m.Close();
    m.err = "";
    unsigned long long total = aIn->SizeBytes();
    if (total > KMaxFileBytes) { m.err = "opus file too big (over 12 MB)"; return false; }
    size_t cap = total ? (size_t)total : 1u << 20;
    m.data = (unsigned char*)malloc(cap);
    if (!m.data) { m.err = "out of memory"; return false; }
    if (!aIn->Seek(0)) { m.err = "seek failed"; m.Close(); return false; }
    size_t n = 0;
    for (;;) {
        if (n == cap) {
            if (total || cap >= KMaxFileBytes) break;
            size_t nc = cap * 2;
            unsigned char* p = (unsigned char*)realloc(m.data, nc);
            if (!p) { m.err = "out of memory"; m.Close(); return false; }
            m.data = p; cap = nc;
        }
        size_t r = aIn->Read(m.data + n, cap - n);
        if (r == 0) break;
        n += r;
    }
    m.size = n;
    // page index of the first logical stream (other multiplexed / chained streams are ignored)
    bool haveSerial = false;
    unsigned int serial = 0;
    size_t pos = 0;
    while (pos + 27 <= n) {
        const unsigned char* h = m.data + pos;
        if (memcmp(h, "OggS", 4) != 0 || h[4] != 0) { pos++; continue; }          // resync
        size_t hl = 27 + (size_t)h[26];
        if (pos + hl > n) break;
        size_t bl = 0;
        for (int i = 0; i < h[26]; i++) bl += h[27 + i];
        if (pos + hl + bl > n) break;                                              // cut-off last page
        unsigned int s = Le32(h + 14);
        if (!haveSerial) { serial = s; haveSerial = true; }
        if (s == serial) {
            OggPage pgx;
            pgx.off = pos;
            unsigned long long g = (unsigned long long)Le32(h + 6) | ((unsigned long long)Le32(h + 10) << 32);
            pgx.gran = g == ~0ULL ? -1 : (long long)g;
            m.pages.push_back(pgx);
        }
        pos += hl + bl;
    }
    if (m.pages.size() == 0) { m.err = "not an Ogg file"; m.Close(); return false; }
    m.At(0);
    int ch = 0, gain = 0;
    if (!m.NextPacket() || !ParseHead(m.pkt, ch, m.preskip, gain)) {
        m.err = m.pkt.size() >= 8 && memcmp(&m.pkt[0], "OpusHead", 8) == 0 ? "only mono and stereo opus"
                                                                            : "not an Ogg Opus file";
        m.Close();
        return false;
    }
    m.pkt.clear();
    size_t tagsPage = 0;
    if (!m.NextPacket(&tagsPage)) { m.err = "opus headers cut off"; m.Close(); return false; }
    m.pkt.clear();
    m.audioPage = tagsPage + 1;                                                    // OpusTags ends its page
    int e = 0;
    m.dec = opus_decoder_create(48000, ch, &e);
    m.pcm = new short[(size_t)kMaxFrame * (size_t)ch];
    if (!m.dec || !m.pcm) { m.err = "out of memory"; m.Close(); return false; }
    if (gain) opus_decoder_ctl(m.dec, OPUS_SET_GAIN(gain));
    // where the audio starts: granule of the first audio page minus the packets that end on it
    m.startRaw = 0;
    m.endRaw = 0;
    for (size_t i = m.pages.size(); i-- > m.audioPage;)
        if (m.pages[i].gran >= 0) { m.endRaw = m.pages[i].gran; break; }
    if (m.audioPage < m.pages.size() && m.pages[m.audioPage].gran >= 0 && !(m.Hdr(m.audioPage)[5] & 4)) {
        m.At(m.audioPage);
        long long sum = 0;
        size_t endPg = 0;
        while (m.NextPacket(&endPg) && endPg == m.audioPage) {
            int ns = opus_packet_get_nb_samples(&m.pkt[0], (opus_int32)m.pkt.size(), 48000);
            if (ns > 0) sum += ns;
            m.pkt.clear();
        }
        long long s = m.pages[m.audioPage].gran - sum;
        m.startRaw = s > 0 ? s : 0;
    }
    m.Restart(m.audioPage, m.startRaw, m.preskip);
    m.info = FlacInfo();
    m.info.sampleRate = 48000;
    m.info.channels = (unsigned int)ch;
    m.info.bitsPerSample = 16;
    m.info.totalSamples = m.endRaw > m.preskip ? (unsigned long long)(m.endRaw - m.preskip) : 0;
    m.info.minBlockSize = 120;
    m.info.maxBlockSize = (unsigned int)kMaxFrame;
    return true;
}

const FlacInfo& OpusDecoder::Info() const { return iImpl->info; }
const char* OpusDecoder::Error() const { return iImpl->err; }

int OpusDecoder::DecodeFrame(int* aOut) {
    Impl& m = *iImpl;
    if (!m.dec) return -1;
    int ch = (int)m.info.channels;
    for (;;) {
        if (m.raw >= m.endRaw && m.endRaw > 0) return 0;
        m.pkt.clear();
        if (!m.NextPacket()) return 0;
        if (m.pkt.size() == 0) continue;                         // zero-length packet: nothing to play
        int n = opus_decode(m.dec, &m.pkt[0], (opus_int32)m.pkt.size(), m.pcm, kMaxFrame, 0);
        if (n < 0) { m.err = "opus decode error"; return -1; }
        long long a = m.raw, b = m.raw + n;
        m.raw = b;
        if (a < m.skipTo) a = m.skipTo;
        if (m.endRaw > 0 && b > m.endRaw) b = m.endRaw;          // end trimming (last page granule)
        if (b <= a) continue;
        int first = (int)(a - (m.raw - n));
        int cnt = (int)(b - a);
        const short* s = m.pcm + (size_t)first * (size_t)ch;
        for (int i = 0; i < cnt * ch; i++) aOut[i] = s[i];
        return cnt;
    }
}

unsigned long long OpusDecoder::DecodedFrames() const {
    const Impl& m = *iImpl;
    long long r = m.raw > m.skipTo ? m.raw : m.skipTo;
    if (m.endRaw > 0 && r > m.endRaw) r = m.endRaw;              // the last packet is trimmed at the end granule
    long long p = r - m.preskip;
    return p > 0 ? (unsigned long long)p : 0;
}

bool OpusDecoder::Rewind() {
    Impl& m = *iImpl;
    if (!m.dec) return false;
    m.Restart(m.audioPage, m.startRaw, m.preskip);
    return true;
}

bool OpusDecoder::SeekSample(unsigned long long aSample) {
    Impl& m = *iImpl;
    if (!m.dec) return false;
    long long t = (long long)aSample + m.preskip;
    if (m.endRaw > 0 && t > m.endRaw) return false;
    long long want = t - kPreRoll;
    // last page whose packets all end by the pre-roll start; decoding resumes with the packet after them
    size_t k = m.pages.size();
    for (size_t i = m.audioPage; i < m.pages.size(); i++) {
        if (m.pages[i].gran < 0) continue;
        if (m.pages[i].gran > want) break;
        k = i;
    }
    if (k == m.pages.size()) { m.Restart(m.audioPage, m.startRaw, t); return true; }
    const unsigned char* h = m.Hdr(k);
    int nseg = h[26];
    if (h[27 + nseg - 1] < 255) {
        m.Restart(k + 1, m.pages[k].gran, t);
        return true;
    }
    // page k ends inside a packet: start at that packet's first segment
    int last = -1;
    size_t off = 0, startOff = 0;
    for (int i = 0; i < nseg; i++) { off += h[27 + i]; if (h[27 + i] < 255) { last = i; startOff = off; } }
    m.Restart(k, m.pages[k].gran, t);
    m.seg = last + 1;
    m.segOff = startOff;
    return true;
}

bool OggIsOpus(FlacInput* aIn) {
    unsigned char b[27 + 255 + 8];
    if (!aIn->Seek(0)) return false;
    size_t n = 0;
    while (n < sizeof b) { size_t r = aIn->Read(b + n, sizeof b - n); if (r == 0) break; n += r; }
    if (n < 27 || memcmp(b, "OggS", 4) != 0) return false;
    size_t body = 27 + (size_t)b[26];
    return body + 8 <= n && memcmp(b + body, "OpusHead", 8) == 0;
}

bool OpusReadTags(FlacInput* aIn, Tags& aTags, FlacInfo* aInfoOut) {
    Vec<unsigned char> id, com;
    if (!OggHeadPackets(aIn, id, com)) return false;
    int ch = 0, gain = 0;
    long long preskip = 0;
    if (!ParseHead(id, ch, preskip, gain)) return false;
    if (aInfoOut) {
        aInfoOut->channels = (unsigned int)ch;
        aInfoOut->sampleRate = 48000;                 // Opus always decodes at 48 kHz (the header rate is informational)
        aInfoOut->bitsPerSample = 16;
    }
    if (com.size() > 8 && memcmp(&com[0], "OpusTags", 8) == 0)
        ParseVorbisComment(&com[0] + 8, com.size() - 8, aTags);
    return true;
}

}
