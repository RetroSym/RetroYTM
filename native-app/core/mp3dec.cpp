#include "mp3dec.h"
#include <string.h>
#include <stdlib.h>
#include "mp3/minimp3.h"

#ifdef YT_MP3_VFP
extern "C" {
void mp3dec_init_vfp(mp3dec_t* dec);
int mp3dec_decode_frame_vfp(mp3dec_t* dec, const uint8_t* mp3, int mp3_bytes, mp3d_sample_t* pcm, mp3dec_frame_info_t* info);
}
#endif

namespace yt {

namespace {
const int kCap = 20480;       // read buffer; minimp3 wants several frames of lookahead
const int kLow = 8192;        // refill below this
unsigned int BE32(const unsigned char* p)
{
    return ((unsigned int)p[0] << 24) | ((unsigned int)p[1] << 16) | ((unsigned int)p[2] << 8) | p[3];
}
}

struct Mp3Decoder::Impl {
    FlacInput* in;
    mp3dec_t dec;
    unsigned char* buf;
    int start, len;
    bool eof;
    FlacInfo info;
    unsigned long long audioStart, audioEnd, decoded, frames, bytes;
    int spf, pend, pendCh;                  // pend: samples of a frame already decoded into pcm (after a seek)
    bool haveToc;
    unsigned char toc[100];
    const char* err;
    short pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];
    bool hard;
    void Init() {
#ifdef YT_MP3_VFP
        if (hard) { mp3dec_init_vfp(&dec); return; }
#endif
        mp3dec_init(&dec);
    }
    int Decode(const unsigned char* a, int n, mp3dec_frame_info_t* fi) {
#ifdef YT_MP3_VFP
        if (hard) return mp3dec_decode_frame_vfp(&dec, a, n, pcm, fi);
#endif
        return mp3dec_decode_frame(&dec, a, n, pcm, fi);
    }
    Impl() : in(0), buf(0), start(0), len(0), eof(false), audioStart(0), audioEnd(0),
             decoded(0), frames(0), bytes(0), spf(1152), pend(0), pendCh(0), haveToc(false), err(""), hard(false) {
        memset(&dec, 0, sizeof(dec)); memset(toc, 0, sizeof(toc));
    }
    ~Impl() { delete[] buf; }

    void Fill() {
        if (start > 0 && len > 0) memmove(buf, buf + start, (size_t)len);
        start = 0;
        while (len < kCap && !eof) {
            size_t n = in->Read(buf + len, (size_t)(kCap - len));
            if (n == 0) { eof = true; break; }
            len += (int)n;
        }
    }
    bool GoTo(unsigned long long aPos) {
        if (!in->Seek(aPos)) return false;
        start = len = 0; eof = false;
        Init();
        Fill();
        return true;
    }
};

Mp3Decoder::Mp3Decoder() : iImpl(new Impl) {}
Mp3Decoder::~Mp3Decoder() { delete iImpl; }
void Mp3Decoder::SetHardFloat(bool aOn) { iImpl->hard = aOn; }
const FlacInfo& Mp3Decoder::Info() const { return iImpl->info; }
unsigned long long Mp3Decoder::DecodedFrames() const { return iImpl->decoded; }
const char* Mp3Decoder::Error() const { return iImpl->err; }

bool Mp3Decoder::Open(FlacInput* aIn)
{
    Impl& d = *iImpl;
    d.in = aIn;
    delete[] d.buf;
    d.buf = new unsigned char[kCap];
    if (!d.buf) { d.err = "no memory"; return false; }
    unsigned char h[10];
    if (!aIn->Seek(0) || aIn->Read(h, 10) != 10) { d.err = "read failed"; return false; }
    d.audioStart = 0;
    if (h[0] == 'I' && h[1] == 'D' && h[2] == '3') {
        unsigned long long sz = ((unsigned long long)(h[6] & 0x7F) << 21) | ((unsigned long long)(h[7] & 0x7F) << 14) |
                                ((unsigned long long)(h[8] & 0x7F) << 7) | (h[9] & 0x7F);
        d.audioStart = sz + 10 + ((h[5] & 0x10) ? 10 : 0);
    }
    d.audioEnd = aIn->SizeBytes();
    if (!d.GoTo(d.audioStart)) { d.err = "seek failed"; return false; }

    // first frame: may be junk to skip, or the Xing/Info/VBRI tag frame
    mp3dec_frame_info_t fi;
    memset(&fi, 0, sizeof(fi));
    int s = 0;
    for (int tries = 0; ; tries++) {
        if (d.len == 0 || tries > 4000) { d.err = "no mp3 frame"; return false; }
        s = d.Decode(d.buf + d.start, d.len, &fi);
        if (fi.frame_bytes == 0) {
            if (d.eof) { d.err = "no mp3 frame"; return false; }
            int before = d.len;
            d.Fill();
            if (d.len == before) { d.err = "no mp3 frame"; return false; }
            continue;
        }
        if (s > 0) break;
        d.start += fi.frame_bytes; d.len -= fi.frame_bytes;
        d.audioStart += (unsigned long long)fi.frame_bytes;
        if (d.len < kLow && !d.eof) d.Fill();
    }
    const unsigned char* fr = d.buf + d.start + fi.frame_offset;
    int frlen = fi.frame_bytes - fi.frame_offset;
    bool mpeg1 = ((fr[1] >> 3) & 3) == 3;
    d.spf = fi.layer == 1 ? 384 : (fi.layer == 2 ? 1152 : (mpeg1 ? 1152 : 576));

    d.info.sampleRate = (unsigned int)fi.hz;
    d.info.channels = (unsigned int)fi.channels;
    d.info.bitsPerSample = 16;
    d.info.minBlockSize = d.info.maxBlockSize = 1152;

    // Xing/Info (also written by LAME for CBR) or VBRI tag frame: not audio
    bool tag = false;
    for (int o = 4; o + 8 <= frlen && o <= 48 && !tag; o++) {
        bool xing = memcmp(fr + o, "Xing", 4) == 0;
        if (xing || memcmp(fr + o, "Info", 4) == 0) {
            tag = true;
            unsigned int flags = BE32(fr + o + 4);
            int p = o + 8;
            if ((flags & 1) && p + 4 <= frlen) { d.frames = BE32(fr + p); p += 4; }
            if ((flags & 2) && p + 4 <= frlen) { d.bytes = BE32(fr + p); p += 4; }
            if (xing && (flags & 4) && p + 100 <= frlen) { memcpy(d.toc, fr + p, 100); d.haveToc = true; }   // CBR: linear is exact
        }
    }
    if (!tag && frlen >= 36 + 18 && memcmp(fr + 36, "VBRI", 4) == 0) {
        tag = true;
        d.bytes = BE32(fr + 36 + 10);
        d.frames = BE32(fr + 36 + 14);
    }
    if (tag) {                                  // skip the tag frame
        d.start += fi.frame_bytes; d.len -= fi.frame_bytes;
        d.audioStart += (unsigned long long)fi.frame_bytes;
        d.Init();
    } else {
        d.GoTo(d.audioStart);                   // decode it again from the start
    }
    unsigned long long total = 0;
    if (d.frames > 0) total = d.frames * (unsigned long long)d.spf;
    else if (d.audioEnd > d.audioStart && fi.bitrate_kbps > 0)
        total = (d.audioEnd - d.audioStart) * 8ULL * (unsigned long long)fi.hz / ((unsigned long long)fi.bitrate_kbps * 1000ULL);
    d.info.totalSamples = total;
    if (d.bytes == 0 && d.audioEnd > d.audioStart) d.bytes = d.audioEnd - d.audioStart;
    d.decoded = 0; d.pend = 0;
    return true;
}

int Mp3Decoder::DecodeFrame(int* aOut)
{
    Impl& d = *iImpl;
    if (d.pend > 0) {                           // the frame SeekSample already decoded
        int s = d.pend; d.pend = 0;
        for (int i = 0; i < s * d.pendCh; i++) aOut[i] = d.pcm[i];
        d.decoded += (unsigned long long)s;
        return s;
    }
    for (;;) {
        if (d.len < kLow && !d.eof) d.Fill();
        if (d.len <= 0) return 0;
        mp3dec_frame_info_t fi;
        memset(&fi, 0, sizeof(fi));
        int s = d.Decode(d.buf + d.start, d.len, &fi);
        if (fi.frame_bytes == 0) {
            if (d.eof) return 0;                // trailing bytes that are no frame
            int before = d.len;
            d.Fill();
            if (d.len == before) return 0;
            continue;
        }
        d.start += fi.frame_bytes; d.len -= fi.frame_bytes;
        if (s <= 0) continue;                   // skipped junk (ID3v1, a tag in the middle)
        int n = s * fi.channels;
        for (int i = 0; i < n; i++) aOut[i] = d.pcm[i];
        d.decoded += (unsigned long long)s;
        return s;
    }
}

bool Mp3Decoder::Rewind()
{
    Impl& d = *iImpl;
    if (!d.GoTo(d.audioStart)) return false;
    d.decoded = 0; d.pend = 0;
    return true;
}

bool Mp3Decoder::SeekSample(unsigned long long aSample)
{
    Impl& d = *iImpl;
    unsigned long long idx = aSample / (unsigned long long)d.spf;
    if (idx < 4) return Rewind();
    unsigned long long total = d.info.totalSamples / (unsigned long long)d.spf;   // frames
    if (total == 0 || d.bytes == 0) return Rewind();                               // unknown length: from the start
    unsigned long long f = idx - 3;                                                // warm-up: land a few frames early
    if (f >= total) f = total - 1;
    unsigned long long off;
    if (d.haveToc) {
        unsigned long long pct = f * 100ULL / total;
        if (pct > 99) pct = 99;
        off = (unsigned long long)d.toc[pct] * d.bytes / 256ULL;
        f = pct * total / 100ULL;
    } else {
        off = f * d.bytes / total;
    }
    if (!d.GoTo(d.audioStart + off)) return false;
    // Decode on until the bit reservoir and overlap are valid: frames minimp3 withholds
    // (reservoir missing) and the first good frame are dropped, the next one is kept.
    unsigned long long pos = f;
    unsigned long long abs = d.audioStart + off;   // stream offset of d.buf[d.start]
    bool dropped = false;
    d.pend = 0;
    for (int tries = 0; tries < 64; tries++) {
        if (d.len < kLow && !d.eof) d.Fill();
        if (d.len <= 0) return false;
        mp3dec_frame_info_t fi;
        memset(&fi, 0, sizeof(fi));
        int s = d.Decode(d.buf + d.start, d.len, &fi);
        if (fi.frame_bytes == 0) {
            if (d.eof) return false;
            int before = d.len;
            d.Fill();
            if (d.len == before) return false;
            continue;
        }
        unsigned long long frameAt = abs + (unsigned long long)fi.frame_offset;
        abs += (unsigned long long)fi.frame_bytes;
        d.start += fi.frame_bytes; d.len -= fi.frame_bytes;
        if (fi.hz == 0) continue;               // junk, not a frame
        if (!d.haveToc && frameAt >= d.audioStart)   // CBR: the frame number follows from its byte offset
            pos = ((frameAt - d.audioStart) * total * 2ULL + d.bytes) / (2ULL * d.bytes);
        if (s > 0 && dropped) {
            d.pend = s; d.pendCh = fi.channels;
            d.decoded = pos * (unsigned long long)d.spf;
            return true;
        }
        if (s > 0) dropped = true;
        pos++;
    }
    return false;
}

}
