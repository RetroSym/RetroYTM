// aprobe: see aprobe.h
#include "aprobe.h"
#include <string.h>
#include <stdlib.h>

namespace yt {

static unsigned int Be16(const unsigned char* p) { return ((unsigned int)p[0] << 8) | p[1]; }
static unsigned int Be32(const unsigned char* p)
{
    return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) | ((unsigned int)p[2] << 8) | p[3];
}
static unsigned int Le16(const unsigned char* p) { return (unsigned int)p[0] | ((unsigned int)p[1] << 8); }
static unsigned int Le32(const unsigned char* p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) | ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

static size_t ReadAt(FlacInput* aIn, unsigned long long aPos, unsigned char* aBuf, size_t aLen)
{
    if (!aIn->Seek(aPos)) return 0;
    size_t got = 0;
    while (got < aLen) {
        size_t n = aIn->Read(aBuf + got, aLen - got);
        if (n == 0) break;
        got += n;
    }
    return got;
}

int SnapKbps(int aKbps)
{
    static const int KStd[] = { 32, 48, 64, 96, 112, 128, 160, 192, 224, 256, 320 };
    for (size_t i = 0; i < sizeof(KStd) / sizeof(KStd[0]); i++) {
        int s = KStd[i];
        if (aKbps * 100 >= s * 96 && aKbps * 100 <= s * 104) return s;
    }
    return aKbps;
}

int AvgKbps(unsigned long long aBytes, unsigned long long aMs)
{
    if (aMs == 0 || aBytes == 0) return 0;
    unsigned long long k = (aBytes * 8ULL + aMs / 2) / aMs;     // bits per ms = kbit/s
    if (k > 100000) return 0;
    return SnapKbps((int)k);
}

unsigned long Id3v2Size(const unsigned char* h, size_t n)
{
    if (n < 10 || h[0] != 'I' || h[1] != 'D' || h[2] != '3') return 0;
    if ((h[6] | h[7] | h[8] | h[9]) & 0x80) return 0;
    unsigned long sz = ((unsigned long)h[6] << 21) | ((unsigned long)h[7] << 14) | ((unsigned long)h[8] << 7) | h[9];
    sz += 10;
    if (h[5] & 0x10) sz += 10;       // footer
    return sz;
}

// ------------------------------------------------------------------ MP3
struct Mp3Hdr {
    int ver;        // 1 MPEG-1, 2 MPEG-2, 25 MPEG-2.5
    int layer;      // 1..3
    int kbps, rate, len, spf, mono;
};

static bool Mp3Parse(const unsigned char* p, Mp3Hdr& h)
{
    if (p[0] != 0xFF || (p[1] & 0xE0) != 0xE0) return false;
    int vb = (p[1] >> 3) & 3, lb = (p[1] >> 1) & 3;
    int bi = (p[2] >> 4) & 15, si = (p[2] >> 2) & 3, pad = (p[2] >> 1) & 1;
    if (vb == 1 || lb == 0 || bi == 0 || bi == 15 || si == 3) return false;
    h.ver = vb == 3 ? 1 : (vb == 2 ? 2 : 25);
    h.layer = 4 - lb;
    static const int KBr[5][15] = {
        { 0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448 },   // V1 L1
        { 0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384 },      // V1 L2
        { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320 },       // V1 L3
        { 0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256 },      // V2 L1
        { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160 } };         // V2 L2/L3
    int row = h.ver == 1 ? h.layer - 1 : (h.layer == 1 ? 3 : 4);
    h.kbps = KBr[row][bi];
    static const int KSr[3] = { 44100, 48000, 32000 };
    h.rate = KSr[si] / (h.ver == 1 ? 1 : (h.ver == 2 ? 2 : 4));
    h.mono = ((p[3] >> 6) & 3) == 3;
    if (h.layer == 1) { h.spf = 384; h.len = (12 * h.kbps * 1000 / h.rate + pad) * 4; }
    else if (h.layer == 2 || h.ver == 1) { h.spf = 1152; h.len = 144 * h.kbps * 1000 / h.rate + pad; }
    else { h.spf = 576; h.len = 72 * h.kbps * 1000 / h.rate + pad; }
    return h.len >= 21;
}

static bool ProbeMp3Buf(unsigned char* buf, size_t n, unsigned long long aStart, unsigned long long aFileSize, AudioSpec& aOut);

bool ProbeMp3(FlacInput* aIn, unsigned long long aStart, unsigned long long aFileSize, AudioSpec& aOut)
{
    static const size_t KBuf = 12288;
    unsigned char* buf = (unsigned char*)malloc(KBuf);      // heap: the UI thread stack is 64 KB
    if (!buf) return false;
    bool r = ProbeMp3Buf(buf, ReadAt(aIn, aStart, buf, KBuf), aStart, aFileSize, aOut);
    free(buf);
    return r;
}

static bool ProbeMp3Buf(unsigned char* buf, size_t n, unsigned long long aStart, unsigned long long aFileSize, AudioSpec& aOut)
{
    if (n < 64) return false;
    // the first header whose next frame also starts with a header of the same kind
    size_t at = 0;
    Mp3Hdr h;
    bool found = false;
    for (; at + 4 <= n; at++) {
        if (!Mp3Parse(buf + at, h)) continue;
        size_t nx = at + (size_t)h.len;
        Mp3Hdr h2;
        if (nx + 4 <= n) {
            if (!Mp3Parse(buf + nx, h2) || h2.ver != h.ver || h2.layer != h.layer || h2.rate != h.rate) continue;
        } else if (at > 0) continue;           // can't check it: only trust one right at the start
        found = true;
        break;
    }
    if (!found) return false;
    aOut = AudioSpec();
    aOut.codec = CodecMp3;
    aOut.rate = h.rate;
    aOut.channels = h.mono ? 1 : 2;
    aOut.kbps = h.kbps;
    unsigned long long audioBytes = aFileSize > aStart + at ? aFileSize - aStart - at : 0;
    // Xing / Info header in the first frame (after the side information), else VBRI
    size_t side = h.ver == 1 ? (h.mono ? 17 : 32) : (h.mono ? 9 : 17);
    size_t xo = at + 4 + side;
    unsigned long frames = 0;
    bool xing = false, info = false;
    if (xo + 12 <= n && (memcmp(buf + xo, "Xing", 4) == 0 || memcmp(buf + xo, "Info", 4) == 0)) {
        info = memcmp(buf + xo, "Info", 4) == 0;
        xing = true;
        unsigned int flags = Be32(buf + xo + 4);
        if (flags & 1) frames = Be32(buf + xo + 8);
        if ((flags & 2) && xo + 16 <= n) {
            unsigned int b = Be32(buf + (flags & 1 ? xo + 12 : xo + 8));
            if (b > 0 && b <= audioBytes) audioBytes = b;
        }
    } else if (at + 4 + 32 + 18 <= n && memcmp(buf + at + 4 + 32, "VBRI", 4) == 0) {
        const unsigned char* v = buf + at + 4 + 32;
        unsigned int b = Be32(v + 10);
        frames = Be32(v + 14);
        if (b > 0 && b <= audioBytes) audioBytes = b;
        xing = true;
    }
    if (xing && !info && frames > 0) {
        unsigned long long ms = (unsigned long long)frames * (unsigned long long)h.spf * 1000ULL / (unsigned long long)h.rate;
        int k = AvgKbps(audioBytes, ms);
        if (k > 0) { aOut.kbps = k; aOut.vbr = true; }
        return true;
    }
    if (info) return true;
    // no header: CBR, unless the first frames disagree (then their average)
    unsigned long long sumKb = 0;
    int cnt = 0;
    bool differ = false;
    size_t pos = at;
    Mp3Hdr f;
    while (pos + 4 <= n && cnt < 64 && Mp3Parse(buf + pos, f)) {
        if (f.kbps != h.kbps) differ = true;
        sumKb += (unsigned long long)f.kbps;
        cnt++;
        pos += (size_t)f.len;
    }
    if (differ && cnt > 0) { aOut.kbps = SnapKbps((int)(sumKb / (unsigned long long)cnt)); aOut.vbr = true; }
    return true;
}

// ------------------------------------------------------------------ ADTS (.aac)
static bool ProbeAdtsBuf(const unsigned char* buf, size_t n, AudioSpec& aOut);

bool ProbeAdts(FlacInput* aIn, unsigned long long aStart, unsigned long long aFileSize, AudioSpec& aOut)
{
    static const size_t KBuf = 32768;
    unsigned char* buf = (unsigned char*)malloc(KBuf);
    if (!buf) return false;
    bool r = ProbeAdtsBuf(buf, ReadAt(aIn, aStart, buf, KBuf), aOut);
    free(buf);
    (void)aFileSize;
    return r;
}

static bool ProbeAdtsBuf(const unsigned char* buf, size_t n, AudioSpec& aOut)
{
    if (n < 16) return false;
    static const int KSr[13] = { 96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350 };
    size_t at = 0;
    while (at + 7 <= n && !(buf[at] == 0xFF && (buf[at + 1] & 0xF6) == 0xF0)) at++;
    if (at + 7 > n) return false;
    int rate = 0, ch = 0;
    unsigned long long bytes = 0, blocks = 0;
    size_t pos = at;
    while (pos + 7 <= n) {
        const unsigned char* p = buf + pos;
        if (p[0] != 0xFF || (p[1] & 0xF6) != 0xF0) break;
        int si = (p[2] >> 2) & 15;
        if (si > 12) break;
        int len = ((p[3] & 3) << 11) | (p[4] << 3) | (p[5] >> 5);
        if (len < 7) break;
        if (pos + (size_t)len > n) break;        // a frame cut by the buffer: stop at whole frames
        if (rate == 0) { rate = KSr[si]; ch = ((p[2] & 1) << 2) | (p[3] >> 6); }
        bytes += (unsigned long long)len;
        blocks += (unsigned long long)((p[6] & 3) + 1);
        pos += (size_t)len;
    }
    if (rate == 0) return false;
    aOut = AudioSpec();
    aOut.codec = CodecAac;
    aOut.rate = rate;
    aOut.channels = ch;
    if (blocks >= 8) aOut.kbps = AvgKbps(bytes, blocks * 1024ULL * 1000ULL / (unsigned long long)rate);
    return true;
}

// ------------------------------------------------------------------ MP4 / M4A
struct Mp4Probe {
    FlacInput* in;
    unsigned long long fileSize;
    unsigned long long mdatBytes;
    unsigned int timescale;
    unsigned long long duration;
    bool sound;                 // the trak being read is the sound track
    int codec, bits, rate, ch, esdsKbps, boxes;
    bool done;                  // a sound track was read
    Mp4Probe() : in(0), fileSize(0), mdatBytes(0), timescale(0), duration(0), sound(false), codec(0), bits(0),
                 rate(0), ch(0), esdsKbps(0), boxes(0), done(false) {}
};

static unsigned int DescLen(const unsigned char* p, size_t n, size_t& i)
{
    unsigned int len = 0;
    for (int k = 0; k < 4 && i < n; k++) {
        unsigned char b = p[i++];
        len = (len << 7) | (b & 0x7F);
        if (!(b & 0x80)) break;
    }
    return len;
}

static int EsdsAvgKbps(const unsigned char* p, size_t n)
{
    size_t i = 4;                                // version and flags
    if (i >= n || p[i++] != 0x03) return 0;
    DescLen(p, n, i);
    if (i + 3 > n) return 0;
    i += 2;                                      // ES_ID
    unsigned char fl = p[i++];
    if (fl & 0x80) i += 2;
    if ((fl & 0x40) && i < n) i += 1 + p[i];
    if (fl & 0x20) i += 2;
    if (i >= n || p[i++] != 0x04) return 0;
    DescLen(p, n, i);
    if (i + 13 > n) return 0;
    unsigned int avg = Be32(p + i + 9);
    if (avg == 0) return 0;
    return SnapKbps((int)((avg + 500) / 1000));
}

static void Mp4Walk(Mp4Probe& m, unsigned long long aFrom, unsigned long long aTo, int aDepth)
{
    unsigned long long pos = aFrom;
    unsigned char h[16];
    while (pos + 8 <= aTo && m.boxes < 400 && !m.done) {
        m.boxes++;
        if (ReadAt(m.in, pos, h, 16) < 8) return;
        unsigned long long sz = Be32(h);
        unsigned int hdr = 8;
        if (sz == 1) { sz = ((unsigned long long)Be32(h + 8) << 32) | Be32(h + 12); hdr = 16; }
        else if (sz == 0) sz = aTo - pos;
        if (sz < hdr) return;                         // broken
        if (pos + sz > aTo) sz = aTo - pos;
        const unsigned char* t = h + 4;
        unsigned long long body = pos + hdr, end = pos + sz;
        if (aDepth == 0 && memcmp(t, "mdat", 4) == 0) m.mdatBytes += end - body;
        else if (memcmp(t, "moov", 4) == 0 || memcmp(t, "mdia", 4) == 0 || memcmp(t, "minf", 4) == 0 ||
                 memcmp(t, "stbl", 4) == 0) {
            Mp4Walk(m, body, end, aDepth + 1);
        } else if (memcmp(t, "trak", 4) == 0) {
            m.sound = false;
            unsigned int ts = m.timescale;
            unsigned long long du = m.duration;
            Mp4Walk(m, body, end, aDepth + 1);
            if (m.sound && m.codec) m.done = true;
            else { m.timescale = ts; m.duration = du; m.codec = 0; }
        } else if (memcmp(t, "hdlr", 4) == 0) {
            unsigned char b[12];
            if (ReadAt(m.in, body, b, 12) == 12 && memcmp(b + 8, "soun", 4) == 0) m.sound = true;
        } else if (memcmp(t, "mdhd", 4) == 0) {
            unsigned char b[32];
            size_t got = ReadAt(m.in, body, b, 32);
            if (got >= 24 && b[0] == 0) { m.timescale = Be32(b + 12); m.duration = Be32(b + 16); }
            else if (got >= 32 && b[0] == 1) {
                m.timescale = Be32(b + 20);
                m.duration = ((unsigned long long)Be32(b + 24) << 32) | Be32(b + 28);
            }
        } else if (memcmp(t, "stsd", 4) == 0 && m.sound) {
            unsigned char b[512];
            size_t got = ReadAt(m.in, body, b, (size_t)((end - body) < sizeof(b) ? (end - body) : sizeof(b)));
            // version/flags 4, count 4, then the first sample entry
            if (got >= 8 + 36) {
                const unsigned char* e = b + 8;
                size_t elen = Be32(e);
                if (elen > got - 8) elen = got - 8;
                if (memcmp(e + 4, "mp4a", 4) == 0) m.codec = CodecAac;
                else if (memcmp(e + 4, "alac", 4) == 0) m.codec = CodecAlac;
                else m.codec = CodecUnknown;
                m.ch = (int)Be16(e + 24);
                m.bits = (int)Be16(e + 26);
                m.rate = (int)Be16(e + 32);       // 16.16: the whole part
                // inner boxes of the entry (after its 28 bytes of audio fields)
                size_t i = 36;
                while (i + 8 <= elen) {
                    size_t bl = Be32(e + i);
                    if (bl < 8 || i + bl > elen) break;
                    if (memcmp(e + i + 4, "esds", 4) == 0) m.esdsKbps = EsdsAvgKbps(e + i + 8, bl - 8);
                    else if (memcmp(e + i + 4, "alac", 4) == 0 && bl >= 8 + 4 + 24) {
                        const unsigned char* c = e + i + 12;         // the ALAC magic cookie
                        m.bits = c[5];
                        m.ch = c[9];
                        m.rate = (int)Be32(c + 20);
                    }
                    i += bl;
                }
            }
        }
        if (sz == 0) return;
        pos = end;
    }
}

bool ProbeMp4(FlacInput* aIn, unsigned long long aFileSize, AudioSpec& aOut)
{
    unsigned char h[8];
    if (ReadAt(aIn, 0, h, 8) < 8 || memcmp(h + 4, "ftyp", 4) != 0) return false;
    Mp4Probe m;
    m.in = aIn;
    m.fileSize = aFileSize;
    Mp4Walk(m, 0, aFileSize, 0);
    if (!m.done) return false;
    // the walk stops at the sound track: an mdat after the moov is found with a top-level pass
    if (m.mdatBytes == 0) {
        unsigned long long pos = 0;
        unsigned char b[16];
        for (int k = 0; k < 64 && pos + 8 <= aFileSize; k++) {
            if (ReadAt(aIn, pos, b, 16) < 8) break;
            unsigned long long sz = Be32(b);
            unsigned int hd = 8;
            if (sz == 1) { sz = ((unsigned long long)Be32(b + 8) << 32) | Be32(b + 12); hd = 16; }
            else if (sz == 0) sz = aFileSize - pos;
            if (sz < hd) break;
            if (memcmp(b + 4, "mdat", 4) == 0) m.mdatBytes += sz - hd;
            pos += sz;
        }
    }
    aOut = AudioSpec();
    aOut.codec = m.codec;
    aOut.channels = m.ch;
    if (m.codec == CodecAlac) aOut.bits = m.bits;
    // mdhd's timescale is the sample rate for sound (stsd keeps only 16 bits of it)
    if (m.codec == CodecAlac && m.rate > 0) aOut.rate = m.rate;
    else if (m.timescale >= 8000 && m.timescale <= 384000) aOut.rate = (int)m.timescale;
    else aOut.rate = m.rate;
    unsigned long long ms = m.timescale ? m.duration * 1000ULL / m.timescale : 0;
    if (m.esdsKbps > 0 && m.codec == CodecAac) aOut.kbps = m.esdsKbps;
    else aOut.kbps = AvgKbps(m.mdatBytes ? m.mdatBytes : aFileSize, ms);
    return true;
}

// ------------------------------------------------------------------ WAV
bool ProbeWav(FlacInput* aIn, AudioSpec& aOut)
{
    unsigned char b[12];
    if (ReadAt(aIn, 0, b, 12) < 12 || memcmp(b, "RIFF", 4) != 0 || memcmp(b + 8, "WAVE", 4) != 0) return false;
    unsigned long long pos = 12;
    for (int k = 0; k < 32; k++) {
        unsigned char c[8 + 16];
        size_t got = ReadAt(aIn, pos, c, sizeof(c));
        if (got < 8) return false;
        unsigned int len = Le32(c + 4);
        if (memcmp(c, "fmt ", 4) == 0) {
            if (got < 24) return false;
            aOut = AudioSpec();
            aOut.codec = CodecWav;
            aOut.channels = (int)Le16(c + 10);
            aOut.rate = (int)Le32(c + 12);
            aOut.kbps = (int)((Le32(c + 16) * 8 + 500) / 1000);
            aOut.bits = (int)Le16(c + 22);
            return aOut.rate > 0;
        }
        pos += 8ULL + len + (len & 1);
    }
    return false;
}

int VorbisNominalKbps(const unsigned char* aId, size_t aLen)
{
    if (aLen < 28 || memcmp(aId, "\x01vorbis", 7) != 0) return 0;
    int nom = (int)Le32(aId + 20);
    if (nom <= 0) {
        int mx = (int)Le32(aId + 16), mn = (int)Le32(aId + 24);
        if (mx > 0 && mn > 0) nom = (mx + mn) / 2;
    }
    if (nom <= 0) return 0;
    return SnapKbps((nom + 500) / 1000);
}

// ------------------------------------------------------------------ Ogg
// The last page's granule position (samples for Vorbis, 48 kHz samples for Opus), 0 when not found.
unsigned long long OggLastGranule(FlacInput* aIn, unsigned long long aFileSize)
{
    static const size_t KTail = 65536;
    size_t want = aFileSize < KTail ? (size_t)aFileSize : KTail;
    if (want < 27) return 0;
    unsigned char* b = (unsigned char*)malloc(want);
    if (!b) return 0;
    size_t n = ReadAt(aIn, aFileSize - want, b, want);
    unsigned long long g = 0;
    for (size_t i = n >= 27 ? n - 27 : 0; ; i--) {
        if (b[i] == 'O' && b[i + 1] == 'g' && b[i + 2] == 'g' && b[i + 3] == 'S' && b[i + 4] == 0) {
            unsigned long long v = 0;
            for (int k = 7; k >= 0; k--) v = (v << 8) | b[i + 6 + k];
            if (v != ~0ULL) { g = v; break; }
        }
        if (i == 0) break;
    }
    free(b);
    return g;
}

int OggAvgKbps(FlacInput* aIn, unsigned long long aFileSize, int aRate, unsigned long long aSkip)
{
    if (aRate <= 0) return 0;
    unsigned long long g = OggLastGranule(aIn, aFileSize);
    if (g <= aSkip) return 0;
    return AvgKbps(aFileSize, (g - aSkip) * 1000ULL / (unsigned long long)aRate);
}

} // namespace yt
