// FLAC decoder: see flac.h.
// Frame syntax follows the FLAC format specification: metadata blocks,
// frame header (sync, block size, rate, channel assignment, UTF-8 frame/sample
// number, CRC-8), subframes (constant, verbatim, fixed 0-4, LPC 1-32, Rice /
// Rice2 residuals, wasted bits), channel decorrelation, padding, CRC-16.
#include "flac.h"
#include "level.h"
#include <string.h>

namespace yt {

static unsigned char Crc8(const unsigned char* aP, size_t aN)
{
    unsigned int crc = 0;
    for (size_t i = 0; i < aN; i++) {
        crc ^= aP[i];
        for (int b = 0; b < 8; b++) {
            if (crc & 0x80) crc = ((crc << 1) ^ 0x07) & 0xFF;
            else crc = (crc << 1) & 0xFF;
        }
    }
    return (unsigned char)crc;
}

static unsigned int Crc16(const unsigned char* aP, size_t aN)
{
    unsigned int crc = 0;
    for (size_t i = 0; i < aN; i++) {
        crc ^= ((unsigned int)aP[i]) << 8;
        for (int b = 0; b < 8; b++) {
            if (crc & 0x8000) crc = ((crc << 1) ^ 0x8005) & 0xFFFF;
            else crc = (crc << 1) & 0xFFFF;
        }
    }
    return crc;
}

struct FlacDecoder::Impl {
    FlacInput* in;
    FlacInfo info;
    Vec<FlacSeekPoint> seek;

    // buffered byte reader
    unsigned char rbuf[4096];
    int rpos, rlen;
    unsigned long long bitbuf;
    int bitcnt;
    bool tracking;
    Vec<unsigned char> frame;
    unsigned long long bytesRead;

    // per-channel decode buffers
    int* work;
    int cap;

    int lastBlock, lastBits, lastRate, lastChannels;
    unsigned long long decodedFrames;
    unsigned long long audioOffset;
    const char* error;

    Impl()
        : in(0), rpos(0), rlen(0), bitbuf(0), bitcnt(0), tracking(false),
          bytesRead(0), work(0), cap(0), lastBlock(0), lastBits(0), lastRate(0),
          lastChannels(0), decodedFrames(0), audioOffset(0), error(0) {}
    ~Impl() { delete[] work; }

    void SetError(const char* aMsg) { error = aMsg; }

    bool Refill()
    {
        if (rpos < rlen) return true;
        if (!in) return false;
        int n = (int)in->Read(rbuf, sizeof(rbuf));
        if (n <= 0) { rpos = rlen = 0; return false; }
        rpos = 0; rlen = n;
        return true;
    }

    bool FetchByte(unsigned char& b)
    {
        if (!Refill()) return false;
        b = rbuf[rpos++];
        bytesRead++;
        if (tracking) frame.push_back(b);
        return true;
    }

    bool Ensure(int n)
    {
        while (bitcnt < n) {
            unsigned char b;
            if (!FetchByte(b)) return false;
            bitbuf = (bitbuf << 8) | b;
            bitcnt += 8;
        }
        return true;
    }

    bool ReadBits(int n, unsigned int& v)
    {
        if (n < 0 || n > 32) return false;
        if (n == 0) { v = 0; return true; }
        if (!Ensure(n)) return false;
        int shift = bitcnt - n;
        unsigned long long mask = (n == 32) ? 0xFFFFFFFFULL : ((1ULL << n) - 1);
        v = (unsigned int)((bitbuf >> shift) & mask);
        bitcnt = shift;
        if (bitcnt == 0) bitbuf = 0;
        else bitbuf &= (1ULL << bitcnt) - 1;
        return true;
    }

    bool ReadSigned(int n, int& v)
    {
        if (n == 0) { v = 0; return true; }
        unsigned int u;
        if (!ReadBits(n, u)) return false;
        if (n == 32) v = (int)u;
        else if (u & (1U << (n - 1))) v = (int)(u | (~0U << n));
        else v = (int)u;
        return true;
    }

    bool ReadUnary(unsigned int& q)
    {
        q = 0;
        for (;;) {
            unsigned int b;
            if (!ReadBits(1, b)) return false;
            if (b) return true;
            if (++q > (1U << 24)) return false;
        }
    }

    bool ReadRawByte(unsigned char& b)
    {
        unsigned int u;
        if (!ReadBits(8, u)) return false;
        b = (unsigned char)u;
        return true;
    }

    bool SkipBytes(unsigned long long n)
    {
        if (bitcnt != 0) {
            while (n > 0) {
                unsigned int u;
                if (!ReadBits(8, u)) return false;
                n--;
            }
            return true;
        }
        while (n > 0) {
            if (rpos >= rlen) {
                if (!Refill()) return false;
            }
            unsigned long long avail = (unsigned long long)(rlen - rpos);
            unsigned long long take = n < avail ? n : avail;
            rpos += (int)take;
            bytesRead += take;
            n -= take;
        }
        return true;
    }

    bool AlignCheckZero()
    {
        while (bitcnt > 0) {
            unsigned int b;
            if (!ReadBits(1, b)) return false;
            if (b) return false;
        }
        return true;
    }

    void ResetBitReader()
    {
        rpos = rlen = 0;
        bitbuf = 0;
        bitcnt = 0;
        tracking = false;
        frame.clear();
    }

    bool EnsureWork(int aBlockSize)
    {
        if (aBlockSize > cap) {
            int ncap = aBlockSize < 4096 ? 4096 : aBlockSize;
            int* nw = new int[(size_t)ncap * 8];
            if (!nw) return false;
            delete[] work;
            work = nw;
            cap = ncap;
        }
        return true;
    }

    bool DecodeUtf8Number(unsigned long long& out)
    {
        unsigned int b;
        if (!ReadBits(8, b)) return false;
        if ((b & 0x80) == 0) { out = b; return true; }
        int ones = 0;
        unsigned int m = 0x80;
        while (b & m) { ones++; m >>= 1; }
        if (ones < 2 || ones > 7) return false;
        int dataBits = 7 - ones;
        out = dataBits > 0 ? (unsigned long long)(b & ((1U << dataBits) - 1)) : 0;
        for (int i = 0; i < ones - 1; i++) {
            unsigned int c;
            if (!ReadBits(8, c)) return false;
            if ((c & 0xC0) != 0x80) return false;
            out = (out << 6) | (unsigned long long)(c & 0x3F);
        }
        return true;
    }

    bool DecodeResidual(int* dst, int blockSize, int order)
    {
        unsigned int method;
        if (!ReadBits(2, method)) return false;
        if (method > 1) return false;
        int paramBits = method == 0 ? 4 : 5;
        unsigned int porder;
        if (!ReadBits(4, porder)) return false;
        int parts = 1 << (int)porder;
        int expected = blockSize - order;
        if (expected < 0) return false;
        int idx = 0;
        int partSize = blockSize >> (int)porder;
        for (int p = 0; p < parts; p++) {
            int count = p == 0 ? partSize - order : partSize;
            if (count < 0) return false;
            unsigned int param;
            if (!ReadBits(paramBits, param)) return false;
            int escape = (1 << paramBits) - 1;
            if ((int)param == escape) {
                unsigned int raw;
                if (!ReadBits(5, raw)) return false;
                int rb = (int)raw;
                for (int i = 0; i < count; i++) {
                    int v;
                    if (!ReadSigned(rb, v)) return false;
                    if (idx >= expected) return false;
                    dst[idx++] = v;
                }
            } else {
                for (int i = 0; i < count; i++) {
                    unsigned int q;
                    if (!ReadUnary(q)) return false;
                    unsigned int rem = 0;
                    if (param > 0 && !ReadBits((int)param, rem)) return false;
                    unsigned long long u = ((unsigned long long)q << param) | rem;
                    if (u > 0xFFFFFFFFULL) return false;
                    int v = (u & 1) ? -((int)(u >> 1)) - 1 : (int)(u >> 1);
                    if (idx >= expected) return false;
                    dst[idx++] = v;
                }
            }
        }
        return idx == expected;
    }

    bool DecodeSubframe(int* out, int n, int bits)
    {
        unsigned int zero;
        if (!ReadBits(1, zero) || zero != 0) return false;
        unsigned int type;
        if (!ReadBits(6, type)) return false;
        unsigned int wflag;
        if (!ReadBits(1, wflag)) return false;
        int wasted = 0;
        if (wflag) {
            unsigned int w;
            if (!ReadUnary(w)) return false;
            wasted = (int)w + 1;
        }
        if (wasted >= bits) return false;
        int effBits = bits - wasted;
        if (bits <= 0 || bits > 32) return false;

        bool ok = true;
        if ((int)type == 0) {
            int s;
            if (!ReadSigned(effBits, s)) return false;
            for (int i = 0; i < n; i++) out[i] = s;
        } else if ((int)type == 1) {
            for (int i = 0; i < n; i++) {
                int s;
                if (!ReadSigned(effBits, s)) return false;
                out[i] = s;
            }
        } else if (type >= 8 && type <= 12) {
            int order = (int)type - 8;
            if (n < order) return false;
            for (int i = 0; i < order; i++) {
                int s;
                if (!ReadSigned(effBits, s)) return false;
                out[i] = s;
            }
            if (!DecodeResidual(out + order, n, order)) return false;
            for (int i = order; i < n; i++) {
                long long pred = 0;
                switch (order) {
                case 0: pred = 0; break;
                case 1: pred = out[i - 1]; break;
                case 2: pred = 2LL * out[i - 1] - out[i - 2]; break;
                case 3: pred = 3LL * out[i - 1] - 3LL * out[i - 2] + out[i - 3]; break;
                case 4: pred = 4LL * out[i - 1] - 6LL * out[i - 2] + 4LL * out[i - 3] - out[i - 4]; break;
                }
                out[i] = (int)((long long)out[i] + pred);
            }
        } else if (type >= 32 && type <= 63) {
            int order = (int)(type & 31) + 1;
            if (n < order || order > 32) return false;
            for (int i = 0; i < order; i++) {
                int s;
                if (!ReadSigned(effBits, s)) return false;
                out[i] = s;
            }
            unsigned int praw;
            if (!ReadBits(4, praw)) return false;
            if (praw == 15) return false;
            int precision = (int)praw + 1;
            int shift;
            if (!ReadSigned(5, shift)) return false;
            int coef[32];
            for (int i = 0; i < order; i++) {
                if (!ReadSigned(precision, coef[i])) return false;
            }
            if (!DecodeResidual(out + order, n, order)) return false;
            for (int i = order; i < n; i++) {
                long long sum = 0;
                for (int j = 0; j < order; j++)
                    sum += (long long)coef[j] * (long long)out[i - 1 - j];
                long long pred;
                if (shift >= 0) pred = sum >> shift;
                else pred = sum << (-shift);
                out[i] = (int)((long long)out[i] + pred);
            }
        } else {
            ok = false;
        }
        if (!ok) return false;
        if (wasted > 0) {
            long long mul = 1LL << wasted;
            for (int i = 0; i < n; i++)
                out[i] = (int)((long long)out[i] * mul);
        }
        return true;
    }
};

FlacDecoder::FlacDecoder() : iImpl(new Impl()) {}
FlacDecoder::~FlacDecoder() { delete iImpl; }

const FlacInfo& FlacDecoder::Info() const { return iImpl->info; }
const FlacSeekPoint* FlacDecoder::SeekPoints() const
{
    return iImpl->seek.empty() ? 0 : &iImpl->seek[0];
}
int FlacDecoder::SeekPointCount() const { return (int)iImpl->seek.size(); }
int FlacDecoder::LastBlockSize() const { return iImpl->lastBlock; }
int FlacDecoder::LastBitsPerSample() const { return iImpl->lastBits; }
int FlacDecoder::LastSampleRate() const { return iImpl->lastRate; }
unsigned long long FlacDecoder::DecodedFrames() const { return iImpl->decodedFrames; }
unsigned long long FlacDecoder::AudioOffset() const { return iImpl->audioOffset; }
const char* FlacDecoder::Error() const { return iImpl->error ? iImpl->error : ""; }

bool FlacDecoder::Rewind()
{
    Impl& d = *iImpl;
    if (!d.in || d.audioOffset == 0) return false;
    if (!d.in->Seek(d.audioOffset)) return false;
    d.ResetBitReader();
    d.decodedFrames = 0;
    d.lastBlock = d.lastBits = d.lastRate = 0;
    d.error = 0;
    return true;
}

// Finds the first valid frame header at or after aOff (header CRC-8 checked). Returns its
// byte offset and first sample. Used to seek in files without a SEEKTABLE.
static bool ProbeFrame(FlacInput* aIn, unsigned long long aOff, unsigned long long aEnd,
                       unsigned int aInfoBlock, unsigned long long& aFoundOff, unsigned long long& aSample)
{
    unsigned char buf[4096 + 32];
    unsigned long long scanned = 0;
    while (scanned < 262144ULL && aOff + scanned < aEnd) {
        if (!aIn->Seek(aOff + scanned)) return false;
        size_t n = aIn->Read(buf, sizeof(buf));
        if (n < 20) return false;
        for (size_t i = 0; i + 20 <= n && i < 4096; i++) {
            if (buf[i] != 0xFF || (buf[i + 1] & 0xFE) != 0xF8) continue;
            unsigned bs = buf[i + 2] >> 4, sr = buf[i + 2] & 15;
            if (bs == 0 || sr == 15 || (buf[i + 3] & 1) || ((buf[i + 3] >> 4) > 10)) continue;
            size_t p = i + 4;
            unsigned char lead = buf[p];
            int extra = lead < 0x80 ? 0 : lead < 0xC0 ? -1 : lead < 0xE0 ? 1 : lead < 0xF0 ? 2 :
                        lead < 0xF8 ? 3 : lead < 0xFC ? 4 : lead < 0xFE ? 5 : 6;
            if (extra < 0) continue;
            unsigned long long num = extra == 0 ? lead : (unsigned long long)(lead & (0x3F >> extra));
            p++;
            bool ok = true;
            for (int k = 0; k < extra; k++, p++) {
                if ((buf[p] & 0xC0) != 0x80) { ok = false; break; }
                num = (num << 6) | (buf[p] & 0x3F);
            }
            if (!ok) continue;
            unsigned blk = 0;
            if (bs == 1) blk = 192;
            else if (bs <= 5) blk = 576u << (bs - 2);
            else if (bs == 6) { blk = buf[p] + 1u; p++; }
            else if (bs == 7) { blk = ((buf[p] << 8) | buf[p + 1]) + 1u; p += 2; }
            else blk = 256u << (bs - 8);
            if (sr == 12) p++; else if (sr == 13 || sr == 14) p += 2;
            if (Crc8(buf + i, p - i) != buf[p]) continue;
            aFoundOff = aOff + scanned + i;
            aSample = (buf[i + 1] & 1) ? num : num * (aInfoBlock ? aInfoBlock : blk);
            return true;
        }
        scanned += 4096;
    }
    return false;
}

bool FlacDecoder::SeekSample(unsigned long long aSample)
{
    Impl& d = *iImpl;
    if (!d.in || d.audioOffset == 0) return false;
    unsigned long long size = d.in->SizeBytes();
    unsigned long long total = d.info.totalSamples;
    if (d.seek.size() == 0 && aSample > 0 && size > d.audioOffset && total > 0) {
        // no seek table: bisect-ish on the byte offset using frame header sample numbers
        unsigned long long span = size - d.audioOffset;
        unsigned long long rate = d.info.sampleRate ? d.info.sampleRate : 44100;
        unsigned long long lead = rate / 2;               // land about 0.5 s early
        unsigned long long tgt = aSample > lead ? aSample - lead : 0;
        unsigned int fixedBlk = d.info.minBlockSize == d.info.maxBlockSize ? d.info.maxBlockSize : 0;
        unsigned long long off = d.audioOffset + (unsigned long long)((double)span * (double)tgt / (double)total);
        for (int it = 0; it < 12; it++) {
            unsigned long long fo, fs;
            if (!ProbeFrame(d.in, off, size, fixedBlk, fo, fs)) break;
            if (fs <= aSample && aSample - fs <= rate * 2) {
                if (!d.in->Seek(fo)) return false;
                d.ResetBitReader();
                d.decodedFrames = fs;
                d.lastBlock = d.lastBits = d.lastRate = 0;
                d.error = 0;
                return true;
            }
            double bps = (double)(fo - d.audioOffset + 1) / (double)(fs + 1);   // bytes per sample so far
            if (fs > aSample) off = fo > (unsigned long long)((fs - tgt) * bps) ? fo - (unsigned long long)((fs - tgt) * bps) : d.audioOffset;
            else off = fo + (unsigned long long)((tgt - fs) * bps);
            if (off < d.audioOffset) off = d.audioOffset;
        }
    }
    unsigned long long pos = 0;
    unsigned long long off = d.audioOffset;
    for (size_t i = 0; i < d.seek.size(); i++) {
        const FlacSeekPoint& pt = d.seek[i];
        if (pt.sample <= aSample && pt.sample >= pos) {
            pos = pt.sample;
            off = d.audioOffset + pt.streamOffset;
        }
    }
    if (!d.in->Seek(off)) return false;
    d.ResetBitReader();
    d.decodedFrames = pos;
    d.lastBlock = d.lastBits = d.lastRate = 0;
    d.error = 0;
    return true;
}

static bool ReadExact(FlacInput* aIn, unsigned char* aDst, size_t aLen)
{
    size_t done = 0;
    while (done < aLen) {
        size_t n = aIn->Read(aDst + done, aLen - done);
        if (n == 0) return false;
        done += n;
    }
    return true;
}

static bool SkipExact(FlacInput* aIn, unsigned long long aLen)
{
    unsigned char tmp[1024];
    while (aLen > 0) {
        size_t take = aLen < sizeof(tmp) ? (size_t)aLen : sizeof(tmp);
        if (!ReadExact(aIn, tmp, take)) return false;
        aLen -= take;
    }
    return true;
}

static unsigned int Be32(const unsigned char* aP)
{
    return ((unsigned int)aP[0] << 24) | ((unsigned int)aP[1] << 16) |
           ((unsigned int)aP[2] << 8) | (unsigned int)aP[3];
}

static unsigned int Le32(const unsigned char* aP)
{
    return (unsigned int)aP[0] | ((unsigned int)aP[1] << 8) |
           ((unsigned int)aP[2] << 16) | ((unsigned int)aP[3] << 24);
}

static bool KeyEq(const unsigned char* aP, size_t aLen, const char* aKey)
{
    size_t i = 0;
    for (; i < aLen && aKey[i]; i++) {
        unsigned char c = aP[i];
        if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 'a' + 'A');
        if (c != (unsigned char)aKey[i]) return false;
    }
    return i == aLen && aKey[i] == 0;
}

void ParseVorbisComment(const unsigned char* aB, size_t aN, Tags& aTags)
{
    if (aN < 8) return;
    size_t pos = 0;
    unsigned int vlen = Le32(aB + pos);
    pos += 4;
    if (vlen > aN - pos) return;
    pos += vlen;
    if (pos + 4 > aN) return;
    unsigned int count = Le32(aB + pos);
    pos += 4;
    for (unsigned int i = 0; i < count && pos + 4 <= aN; i++) {
        unsigned int clen = Le32(aB + pos);
        pos += 4;
        if (clen > aN - pos) break;
        const unsigned char* c = aB + pos;
        pos += clen;
        size_t eq = 0;
        while (eq < clen && c[eq] != '=') eq++;
        if (eq == clen) continue;
        const char* val = (const char*)(c + eq + 1);
        size_t vlen2 = clen - eq - 1;
        if (KeyEq(c, eq, "TITLE")) { if (aTags.title.empty()) aTags.title = Str(val, vlen2); }
        else if (KeyEq(c, eq, "ARTIST")) { if (aTags.artist.empty()) aTags.artist = Str(val, vlen2); }
        else if (KeyEq(c, eq, "ALBUM")) { if (aTags.album.empty()) aTags.album = Str(val, vlen2); }
        else if (KeyEq(c, eq, "GENRE")) { if (aTags.genre.empty()) aTags.genre = Str(val, vlen2); }
        else if (KeyEq(c, eq, "LANGUAGE")) { if (aTags.lang.empty()) aTags.lang = Str(val, vlen2); }
        else if (KeyEq(c, eq, "REPLAYGAIN_TRACK_GAIN")) {
            int cb = 0;
            if ((!aTags.hasGain || aTags.gainR128) && ParseGainDb(val, vlen2, cb)) {
                aTags.hasGain = true; aTags.gainR128 = false; aTags.gainCb = cb;
            }
        }
        else if (KeyEq(c, eq, "R128_TRACK_GAIN")) {
            int cb = 0;
            if (!aTags.hasGain && ParseR128Gain(val, vlen2, cb)) {
                aTags.hasGain = true; aTags.gainR128 = true; aTags.gainCb = cb;
            }
        }
    }
}

static bool ParsePicture(const unsigned char* aB, size_t aN, Vec<unsigned char>& aOut)
{
    if (aN < 32) return false;
    size_t pos = 0;
    unsigned int picType = Be32(aB + pos);
    pos += 4;
    if (pos + 4 > aN) return false;
    unsigned int mimeLen = Be32(aB + pos);
    pos += 4;
    if (mimeLen > aN - pos) return false;
    pos += mimeLen;
    if (pos + 4 > aN) return false;
    unsigned int descLen = Be32(aB + pos);
    pos += 4;
    if (descLen > aN - pos) return false;
    pos += descLen;
    if (pos + 16 + 4 > aN) return false;
    pos += 16;   // width, height, depth, colors
    unsigned int dataLen = Be32(aB + pos);
    pos += 4;
    if (dataLen > aN - pos) return false;
    if (dataLen < 8) return false;
    aOut.clear();
    aOut.reserve(dataLen);
    for (unsigned int i = 0; i < dataLen; i++) aOut.push_back(aB[pos + i]);
    return picType == 3;   // front cover
}

bool FlacReadTags(FlacInput* aIn, Tags& aTags, Vec<unsigned char>* aPictureOut, FlacInfo* aInfoOut)
{
    if (!aIn) return false;
    if (aPictureOut) aPictureOut->clear();
    unsigned char hdr[4];
    if (!ReadExact(aIn, hdr, 4)) return false;
    if (hdr[0] == 'I' && hdr[1] == 'D' && hdr[2] == '3') {
        unsigned char id3[6];
        if (!ReadExact(aIn, id3, 6)) return false;
        unsigned long long sz = ((unsigned long long)(id3[2] & 0x7F) << 21) |
                                ((unsigned long long)(id3[3] & 0x7F) << 14) |
                                ((unsigned long long)(id3[4] & 0x7F) << 7) |
                                (unsigned long long)(id3[5] & 0x7F);
        if ((id3[1] & 0x10) != 0) sz += 10;
        if (!SkipExact(aIn, sz)) return false;
        if (!ReadExact(aIn, hdr, 4)) return false;
    }
    if (!(hdr[0] == 'f' && hdr[1] == 'L' && hdr[2] == 'a' && hdr[3] == 'C')) return false;
    bool any = false;
    bool havePicture = false;
    for (;;) {
        unsigned char mh[4];
        if (!ReadExact(aIn, mh, 4)) return any;
        bool last = (mh[0] & 0x80) != 0;
        int type = mh[0] & 0x7F;
        unsigned long long len = ((unsigned long long)mh[1] << 16) |
                                 ((unsigned long long)mh[2] << 8) | mh[3];
        if (type == 0 && aInfoOut && len >= 34) {
            unsigned char b[34];
            if (!ReadExact(aIn, b, 34)) return any;
            aInfoOut->sampleRate = ((unsigned int)b[10] << 12) | ((unsigned int)b[11] << 4) | (b[12] >> 4);
            aInfoOut->channels = ((b[12] >> 1) & 7) + 1;
            aInfoOut->bitsPerSample = ((((unsigned int)(b[12] & 1)) << 4) | (b[13] >> 4)) + 1;
            aInfoOut->totalSamples = ((unsigned long long)(b[13] & 0x0F) << 32) |
                                     ((unsigned long long)b[14] << 24) |
                                     ((unsigned long long)b[15] << 16) |
                                     ((unsigned long long)b[16] << 8) | b[17];
            if (len > 34 && !SkipExact(aIn, len - 34)) return any;
        } else if (type == 4 && len <= 4 * 1024 * 1024) {
            Vec<unsigned char> body;
            body.reserve((size_t)len);
            bool ok = true;
            unsigned char tmp[256];
            unsigned long long rem = len;
            while (rem > 0 && ok) {
                size_t take = rem < sizeof(tmp) ? (size_t)rem : sizeof(tmp);
                if (!ReadExact(aIn, tmp, take)) { ok = false; break; }
                for (size_t i = 0; i < take; i++) body.push_back(tmp[i]);
                rem -= take;
            }
            if (!ok) return any;
            Tags before = aTags;
            ParseVorbisComment(body.empty() ? 0 : &body[0], body.size(), aTags);
            if (!(aTags.title == before.title && aTags.artist == before.artist && aTags.album == before.album)) any = true;
        } else if (type == 6 && aPictureOut && !havePicture && len <= 8 * 1024 * 1024) {
            Vec<unsigned char> body;
            body.reserve((size_t)len);
            bool ok = true;
            unsigned char tmp[256];
            unsigned long long rem = len;
            while (rem > 0 && ok) {
                size_t take = rem < sizeof(tmp) ? (size_t)rem : sizeof(tmp);
                if (!ReadExact(aIn, tmp, take)) { ok = false; break; }
                for (size_t i = 0; i < take; i++) body.push_back(tmp[i]);
                rem -= take;
            }
            if (!ok) return any;
            if (ParsePicture(body.empty() ? 0 : &body[0], body.size(), *aPictureOut)) {
                havePicture = true;
                any = true;
            } else if (aPictureOut->empty()) {
                // keep looking for the front cover
            } else {
                any = true;   // a non-front picture is still usable until a front one appears
            }
        } else {
            if (!SkipExact(aIn, len)) return any;
        }
        if (last) break;
    }
    return any;
}

bool FlacDecoder::Open(FlacInput* aIn)
{
    Impl& d = *iImpl;
    d.in = aIn;
    d.ResetBitReader();
    d.seek.clear();
    d.bytesRead = 0;
    d.decodedFrames = 0;
    d.audioOffset = 0;
    d.error = 0;
    d.lastBlock = d.lastBits = d.lastRate = 0;
    d.lastChannels = 0;
    if (!aIn) { d.SetError("no input"); return false; }

    unsigned char b[34];
    unsigned char hdr[4];
    for (int i = 0; i < 4; i++) if (!d.ReadRawByte(hdr[i])) { d.SetError("short file"); return false; }
    // Some files carry an ID3v2 tag in front of the FLAC marker.
    if (hdr[0] == 'I' && hdr[1] == 'D' && hdr[2] == '3') {
        unsigned char id3[6];
        for (int i = 0; i < 6; i++) if (!d.ReadRawByte(id3[i])) { d.SetError("short ID3 header"); return false; }
        unsigned long long sz = ((unsigned long long)(id3[2] & 0x7F) << 21) |
                                ((unsigned long long)(id3[3] & 0x7F) << 14) |
                                ((unsigned long long)(id3[4] & 0x7F) << 7) |
                                (unsigned long long)(id3[5] & 0x7F);
        if ((id3[1] & 0x10) != 0) sz += 10;
        if (!d.SkipBytes(sz)) { d.SetError("short ID3 tag"); return false; }
        for (int i = 0; i < 4; i++) if (!d.ReadRawByte(hdr[i])) { d.SetError("short file"); return false; }
    }
    if (!(hdr[0] == 'f' && hdr[1] == 'L' && hdr[2] == 'a' && hdr[3] == 'C')) {
        d.SetError("not a FLAC file");
        return false;
    }

    bool haveStreamInfo = false;
    for (;;) {
        unsigned char mh[4];
        for (int i = 0; i < 4; i++) if (!d.ReadRawByte(mh[i])) { d.SetError("short metadata"); return false; }
        bool last = (mh[0] & 0x80) != 0;
        int type = mh[0] & 0x7F;
        unsigned long long len = ((unsigned long long)mh[1] << 16) |
                                 ((unsigned long long)mh[2] << 8) | mh[3];
        if (type == 0) {
            if (len < 34) { d.SetError("bad STREAMINFO"); return false; }
            for (int i = 0; i < 34; i++) if (!d.ReadRawByte(b[i])) { d.SetError("short STREAMINFO"); return false; }
            d.info.minBlockSize = ((unsigned int)b[0] << 8) | b[1];
            d.info.maxBlockSize = ((unsigned int)b[2] << 8) | b[3];
            d.info.minFrameSize = ((unsigned int)b[4] << 16) | ((unsigned int)b[5] << 8) | b[6];
            d.info.maxFrameSize = ((unsigned int)b[7] << 16) | ((unsigned int)b[8] << 8) | b[9];
            d.info.sampleRate = ((unsigned int)b[10] << 12) | ((unsigned int)b[11] << 4) | (b[12] >> 4);
            d.info.channels = ((b[12] >> 1) & 7) + 1;
            d.info.bitsPerSample = ((((unsigned int)(b[12] & 1)) << 4) | (b[13] >> 4)) + 1;
            d.info.totalSamples = ((unsigned long long)(b[13] & 0x0F) << 32) |
                                  ((unsigned long long)b[14] << 24) |
                                  ((unsigned long long)b[15] << 16) |
                                  ((unsigned long long)b[16] << 8) | b[17];
            for (int i = 0; i < 16; i++) d.info.md5[i] = b[18 + i];
            haveStreamInfo = true;
            len -= 34;
            if (!d.SkipBytes(len)) { d.SetError("short metadata"); return false; }
        } else if (type == 3) {
            unsigned long long n = len / 18;
            for (unsigned long long e = 0; e < n; e++) {
                unsigned char sp[18];
                for (int i = 0; i < 18; i++) if (!d.ReadRawByte(sp[i])) { d.SetError("short seektable"); return false; }
                FlacSeekPoint pt;
                for (int i = 0; i < 8; i++) pt.sample = (pt.sample << 8) | sp[i];
                for (int i = 0; i < 8; i++) pt.streamOffset = (pt.streamOffset << 8) | sp[8 + i];
                pt.frameSamples = ((unsigned int)sp[16] << 8) | sp[17];
                if (pt.sample != 0xFFFFFFFFFFFFFFFFULL) d.seek.push_back(pt);
            }
            len -= n * 18;
            if (!d.SkipBytes(len)) { d.SetError("short metadata"); return false; }
        } else {
            if (!d.SkipBytes(len)) { d.SetError("short metadata"); return false; }
        }
        if (last) break;
    }
    if (!haveStreamInfo) { d.SetError("no STREAMINFO"); return false; }
    if (d.info.sampleRate == 0 || d.info.channels == 0 || d.info.channels > 8 ||
        d.info.bitsPerSample == 0 || d.info.bitsPerSample > 32) {
        d.SetError("bad STREAMINFO");
        return false;
    }
    d.audioOffset = d.bytesRead;
    return true;
}

int FlacDecoder::DecodeFrame(int* aOut)
{
    Impl& d = *iImpl;
    d.error = 0;
    if (!d.in || !aOut) { d.SetError("not open"); return -1; }
    d.frame.clear();
    d.tracking = true;

    unsigned int sync;
    if (!d.ReadBits(14, sync)) {
        d.tracking = false;
        return 0;   // clean end of stream
    }
    if (sync != 0x3FFE) { d.tracking = false; d.SetError("bad frame sync"); return -1; }
    unsigned int bit;
    if (!d.ReadBits(1, bit) || bit != 0) { d.tracking = false; d.SetError("bad frame header"); return -1; }
    unsigned int blocking;
    if (!d.ReadBits(1, blocking)) { d.tracking = false; d.SetError("short frame header"); return -1; }
    unsigned int bsCode, srCode, chAssign, ssCode;
    if (!d.ReadBits(4, bsCode) || !d.ReadBits(4, srCode) ||
        !d.ReadBits(4, chAssign) || !d.ReadBits(3, ssCode)) {
        d.tracking = false; d.SetError("short frame header"); return -1;
    }
    if (!d.ReadBits(1, bit) || bit != 0) { d.tracking = false; d.SetError("bad frame header"); return -1; }

    unsigned long long number = 0;
    if (!d.DecodeUtf8Number(number)) { d.tracking = false; d.SetError("bad frame number"); return -1; }

    int blockSize = 0;
    if (bsCode == 1) blockSize = 192;
    else if (bsCode >= 2 && bsCode <= 5) blockSize = 576 << ((int)bsCode - 2);
    else if (bsCode == 6) {
        unsigned int v;
        if (!d.ReadBits(8, v)) { d.tracking = false; d.SetError("short frame header"); return -1; }
        blockSize = (int)v + 1;
    } else if (bsCode == 7) {
        unsigned int v;
        if (!d.ReadBits(16, v)) { d.tracking = false; d.SetError("short frame header"); return -1; }
        blockSize = (int)v + 1;
    } else if (bsCode >= 8 && bsCode <= 15) blockSize = 256 << ((int)bsCode - 8);
    else { d.tracking = false; d.SetError("bad block size"); return -1; }

    int rate = (int)d.info.sampleRate;
    if (srCode == 1) rate = 88200;
    else if (srCode == 2) rate = 176400;
    else if (srCode == 3) rate = 192000;
    else if (srCode == 4) rate = 8000;
    else if (srCode == 5) rate = 16000;
    else if (srCode == 6) rate = 22050;
    else if (srCode == 7) rate = 24000;
    else if (srCode == 8) rate = 32000;
    else if (srCode == 9) rate = 44100;
    else if (srCode == 10) rate = 48000;
    else if (srCode == 11) rate = 96000;
    else if (srCode == 12) {
        unsigned int v;
        if (!d.ReadBits(8, v)) { d.tracking = false; d.SetError("short frame header"); return -1; }
        rate = (int)v * 1000;
    } else if (srCode == 13) {
        unsigned int v;
        if (!d.ReadBits(16, v)) { d.tracking = false; d.SetError("short frame header"); return -1; }
        rate = (int)v;
    } else if (srCode == 14) {
        unsigned int v;
        if (!d.ReadBits(16, v)) { d.tracking = false; d.SetError("short frame header"); return -1; }
        rate = (int)v * 10;
    } else if (srCode == 15) { d.tracking = false; d.SetError("bad sample rate"); return -1; }

    int channels;
    if (chAssign <= 7) channels = (int)chAssign + 1;
    else if (chAssign <= 10) channels = 2;
    else { d.tracking = false; d.SetError("bad channel assignment"); return -1; }
    if (channels != (int)d.info.channels) {
        d.tracking = false; d.SetError("channel count changed"); return -1;
    }

    int bits;
    if (ssCode == 0) bits = (int)d.info.bitsPerSample;
    else if (ssCode == 1) bits = 8;
    else if (ssCode == 2) bits = 12;
    else if (ssCode == 4) bits = 16;
    else if (ssCode == 5) bits = 20;
    else if (ssCode == 6) bits = 24;
    else if (ssCode == 7) bits = 32;
    else { d.tracking = false; d.SetError("bad sample size"); return -1; }

    // header CRC-8 over all header bytes before the CRC byte
    unsigned char hcrc = Crc8(d.frame.empty() ? 0 : &d.frame[0], d.frame.size());
    unsigned int hcrcRead;
    if (!d.ReadBits(8, hcrcRead)) { d.tracking = false; d.SetError("short frame header"); return -1; }
    if ((unsigned int)hcrc != hcrcRead) {
        d.tracking = false; d.SetError("frame header CRC mismatch");
        return -1;
    }

    if (blockSize <= 0 || blockSize > 65536) { d.tracking = false; d.SetError("bad block size"); return -1; }
    if (!d.EnsureWork(blockSize)) { d.tracking = false; d.SetError("out of memory"); return -1; }

    for (int c = 0; c < channels; c++) {
        int chBits = bits;
        if ((chAssign == 8 && c == 1) || (chAssign == 9 && c == 0) || (chAssign == 10 && c == 1))
            chBits++;
        if (chBits > 32) { d.tracking = false; d.SetError("unsupported bit depth"); return -1; }
        int* out = d.work + (size_t)c * d.cap;
        if (!d.DecodeSubframe(out, blockSize, chBits)) {
            d.tracking = false;
            d.SetError("bad subframe");
            return -1;
        }
    }

    if (!d.AlignCheckZero()) { d.tracking = false; d.SetError("bad frame padding"); return -1; }
    d.tracking = false;
    unsigned int fcrc;
    if (!d.ReadBits(16, fcrc)) { d.SetError("short frame"); return -1; }
    if (Crc16(d.frame.empty() ? 0 : &d.frame[0], d.frame.size()) != fcrc) {
        d.SetError("frame CRC mismatch");
        return -1;
    }

    // undo stereo decorrelation in place
    if (chAssign == 8) {
        int* l = d.work;
        int* s = d.work + d.cap;
        for (int i = 0; i < blockSize; i++) s[i] = l[i] - s[i];
    } else if (chAssign == 9) {
        int* s = d.work;
        int* r = d.work + d.cap;
        for (int i = 0; i < blockSize; i++) s[i] = s[i] + r[i];
    } else if (chAssign == 10) {
        int* midp = d.work;
        int* sidep = d.work + d.cap;
        for (int i = 0; i < blockSize; i++) {
            int side = sidep[i];
            int mid = (midp[i] << 1) | (side & 1);
            midp[i] = (mid + side) >> 1;
            sidep[i] = (mid - side) >> 1;
        }
    }

    for (int i = 0; i < blockSize; i++) {
        for (int c = 0; c < channels; c++)
            aOut[(size_t)i * channels + c] = d.work[(size_t)c * d.cap + i];
    }
    d.lastBlock = blockSize;
    d.lastBits = bits;
    d.lastRate = rate;
    d.lastChannels = channels;
    d.decodedFrames += (unsigned long long)blockSize;
    return blockSize;
}

}  // namespace yt
