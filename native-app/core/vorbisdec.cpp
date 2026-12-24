// vorbisdec.cpp: see vorbisdec.h
#include "vorbisdec.h"
#include <stdlib.h>
#include <string.h>

extern "C" {
#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "vorbis/stb_vorbis.c"
}

namespace yt {

static const int kBlock = 2048;                 // samples per channel per DecodeFrame
static const int kWork = 3 * 1024 * 1024;       // stb_vorbis setup + temporary memory

struct VorbisDecoder::Impl {
    unsigned char* data;
    size_t size;
    char* work;
    stb_vorbis* v;
    FlacInfo info;
    const char* err;
    unsigned long long pos;                      // next sample to be decoded (stb_vorbis only knows block starts)
    Impl() : data(0), size(0), work(0), v(0), err(""), pos(0) {}
    ~Impl() { Close(); }
    void Close() {
        v = 0;                                   // all of its memory lives in work
        free(work); work = 0;
        free(data); data = 0;
        size = 0;
    }
};

VorbisDecoder::VorbisDecoder() : iImpl(new Impl) {}
VorbisDecoder::~VorbisDecoder() { delete iImpl; }

bool VorbisDecoder::Open(FlacInput* aIn) {
    Impl& m = *iImpl;
    m.Close();
    m.err = "";
    unsigned long long total = aIn->SizeBytes();
    if (total > KMaxFileBytes) { m.err = "ogg file too big (over 12 MB)"; return false; }
    size_t cap = total ? (size_t)total : 1u << 20;
    m.data = (unsigned char*)malloc(cap);
    if (!m.data) { m.err = "out of memory"; return false; }
    if (!aIn->Seek(0)) { m.err = "seek failed"; return false; }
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
    if (n < 64) { m.err = "short file"; m.Close(); return false; }
    m.size = n;
    m.work = (char*)malloc(kWork);
    if (!m.work) { m.err = "out of memory"; m.Close(); return false; }
    stb_vorbis_alloc a;
    a.alloc_buffer = m.work;
    a.alloc_buffer_length_in_bytes = kWork;
    int error = 0;
    m.v = stb_vorbis_open_memory(m.data, (int)m.size, &error, &a);
    if (!m.v) {
        m.err = error == VORBIS_outofmem ? "ogg needs too much memory"
              : (error == VORBIS_invalid_stream || error == VORBIS_missing_capture_pattern ||
                 error == VORBIS_invalid_first_page || error == VORBIS_invalid_setup
                 ? "not an Ogg Vorbis file (Opus is not supported yet)" : "cannot open the ogg file");
        m.Close();
        return false;
    }
    stb_vorbis_info vi = stb_vorbis_get_info(m.v);
    if (vi.channels < 1 || vi.channels > 2) { m.err = "only mono and stereo ogg"; m.Close(); return false; }
    unsigned int len = stb_vorbis_stream_length_in_samples(m.v);
    stb_vorbis_seek_start(m.v);
    m.pos = 0;
    m.info = FlacInfo();
    m.info.sampleRate = vi.sample_rate;
    m.info.channels = (unsigned int)vi.channels;
    m.info.bitsPerSample = 16;
    m.info.totalSamples = len;
    m.info.minBlockSize = m.info.maxBlockSize = (unsigned int)kBlock;
    return true;
}

const FlacInfo& VorbisDecoder::Info() const { return iImpl->info; }
const char* VorbisDecoder::Error() const { return iImpl->err; }

int VorbisDecoder::DecodeFrame(int* aOut) {
    Impl& m = *iImpl;
    if (!m.v) return -1;
    int ch = (int)m.info.channels;
    short buf[kBlock * 2];
    int n = stb_vorbis_get_samples_short_interleaved(m.v, ch, buf, kBlock * ch);
    if (n <= 0) {
        int e = stb_vorbis_get_error(m.v);
        if (e == VORBIS__no_error || e == VORBIS_need_more_data) return 0;     // end of the stream
        m.err = "ogg decode error";
        return -1;
    }
    for (int i = 0; i < n * ch; i++) aOut[i] = buf[i];
    m.pos += (unsigned long long)n;
    return n;
}

unsigned long long VorbisDecoder::DecodedFrames() const {
    return iImpl->pos;
}

bool VorbisDecoder::Rewind() {
    if (!iImpl->v) return false;
    stb_vorbis_seek_start(iImpl->v);
    iImpl->pos = 0;
    return true;
}

bool VorbisDecoder::SeekSample(unsigned long long aSample) {
    if (!iImpl->v) return false;
    if (!stb_vorbis_seek(iImpl->v, (unsigned int)aSample)) return false;
    iImpl->pos = aSample;
    return true;
}

bool OggReadTags(FlacInput* aIn, Tags& aTags, FlacInfo* aInfoOut) {
    unsigned char buf[65536];
    if (!aIn->Seek(0)) return false;
    size_t n = 0;
    while (n < sizeof buf) { size_t r = aIn->Read(buf + n, sizeof buf - n); if (r == 0) break; n += r; }
    if (n < 27 || memcmp(buf, "OggS", 4) != 0) return false;
    // walk the pages: packet 0 is the identification header, packet 1 the comments
    Vec<unsigned char> pkt;
    int pktNo = 0;
    bool haveId = false;
    size_t pos = 0;
    while (pktNo < 2 && pos + 27 <= n && memcmp(buf + pos, "OggS", 4) == 0) {
        int segs = buf[pos + 26];
        if (pos + 27 + (size_t)segs > n) break;
        size_t off = pos + 27 + (size_t)segs;
        for (int i = 0; i < segs; i++) {
            size_t len = buf[pos + 27 + (size_t)i];
            if (pktNo < 2) {
                if (off + len > n) return haveId;      // the header runs past what was read
                for (size_t k = 0; k < len; k++) pkt.push_back(buf[off + k]);
                if (len < 255) {                       // packet complete
                    if (pktNo == 0) {
                        if (pkt.size() < 30 || memcmp(&pkt[0], "\x01vorbis", 7) != 0) return false;
                        if (aInfoOut) {
                            const unsigned char* p = &pkt[0];
                            aInfoOut->channels = p[11];
                            aInfoOut->sampleRate = (unsigned int)p[12] | ((unsigned int)p[13] << 8) |
                                                   ((unsigned int)p[14] << 16) | ((unsigned int)p[15] << 24);
                            aInfoOut->bitsPerSample = 16;
                        }
                        haveId = true;
                    } else if (pkt.size() > 7 && memcmp(&pkt[0], "\x03vorbis", 7) == 0) {
                        ParseVorbisComment(&pkt[0] + 7, pkt.size() - 7, aTags);
                    }
                    pkt.clear();
                    pktNo++;
                }
            }
            off += len;
        }
        pos = off;
    }
    return haveId;
}

}
