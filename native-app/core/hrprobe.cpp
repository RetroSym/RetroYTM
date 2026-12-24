// hrprobe.cpp: see hrprobe.h.
#include "hrprobe.h"
#include <math.h>
#include <stdio.h>

namespace yt {
namespace hr {

static unsigned Be24(const unsigned char* p) { return ((unsigned)p[0] << 16) | ((unsigned)p[1] << 8) | p[2]; }
static unsigned Le16(const unsigned char* p) { return (unsigned)p[0] | ((unsigned)p[1] << 8); }
static unsigned Le32(const unsigned char* p)
{
    return (unsigned)p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

static void SetDur(ProbeInfo& o)
{
    o.durMs = (o.rate && o.totalSamples) ? (unsigned)((o.totalSamples * 1000ULL) / o.rate) : 0;
}

static int ProbeFlacAt(const unsigned char* d, size_t n, size_t aStart, ProbeInfo& o, unsigned long long* aNeed)
{
    // aStart: offset of "fLaC"
    size_t pos = aStart + 4;
    bool first = true;
    const unsigned long long kMaxMeta = 16ULL * 1024 * 1024;   // a cover bigger than this is broken
    for (;;) {
        if (pos + 4 > n) { if (aNeed) *aNeed = pos + 4; return ProbeNeedMore; }
        bool last = (d[pos] & 0x80) != 0;
        unsigned type = d[pos] & 0x7F;
        unsigned size = Be24(d + pos + 1);
        if (first) {
            if (type != 0 || size < 34) return ProbeBad;
            if (pos + 4 + 34 > n) { if (aNeed) *aNeed = pos + 4 + 34; return ProbeNeedMore; }
            const unsigned char* s = d + pos + 4;
            o.codec = CodecFlac;
            o.maxFrameBytes = Be24(s + 7);
            o.rate = ((unsigned)s[10] << 12) | ((unsigned)s[11] << 4) | (s[12] >> 4);
            o.channels = ((s[12] >> 1) & 7) + 1;
            o.bits = (((s[12] & 1) << 4) | (s[13] >> 4)) + 1;
            o.totalSamples = ((unsigned long long)(s[13] & 0x0F) << 32) | ((unsigned long long)s[14] << 24) |
                             ((unsigned long long)s[15] << 16) | ((unsigned long long)s[16] << 8) | s[17];
            if (o.rate == 0 || o.rate > 655350) return ProbeBad;
            first = false;
        } else if (type == 3) {
            o.hasSeekTable = true;
        } else if (type == 127) {
            return ProbeBad;
        }
        pos += 4 + (size_t)size;
        if ((unsigned long long)(pos - aStart) > kMaxMeta) return ProbeBad;
        if (last) break;
    }
    o.audioOffset = pos;
    if (pos + 2 <= n) {
        // first frame: sync 0xFFF8 (fixed block size) or 0xFFF9 (variable)
        if (!(d[pos] == 0xFF && (d[pos + 1] & 0xFE) == 0xF8)) return ProbeBad;
    } else {
        if (aNeed) *aNeed = pos + 2;
        return ProbeNeedMore;
    }
    SetDur(o);
    return ProbeOk;
}

static const unsigned kMpegRates[4][3] = {
    { 11025, 12000, 8000 },   // MPEG 2.5
    { 0, 0, 0 },
    { 22050, 24000, 16000 },  // MPEG 2
    { 44100, 48000, 32000 },  // MPEG 1
};
static const unsigned kAdtsRates[16] = { 96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000,
                                         11025, 8000, 7350, 0, 0, 0 };
static const unsigned kMp3L3Kbps[2][16] = {
    { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 },   // MPEG 1
    { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 },        // MPEG 2 / 2.5
};

int ProbeHeader(const unsigned char* d, size_t n, ProbeInfo& o, unsigned long long* aNeed)
{
    o = ProbeInfo();
    if (aNeed) *aNeed = 0;
    if (n < 12) { if (aNeed) *aNeed = 12; return ProbeNeedMore; }
    size_t start = 0;
    if (d[0] == 'I' && d[1] == 'D' && d[2] == '3') {
        size_t tag = 10 + (((size_t)(d[6] & 0x7F) << 21) | ((size_t)(d[7] & 0x7F) << 14) |
                           ((size_t)(d[8] & 0x7F) << 7) | (size_t)(d[9] & 0x7F));
        if (d[5] & 0x10) tag += 10;   // footer
        if (tag + 4 > n) { if (aNeed) *aNeed = tag + 4; return ProbeNeedMore; }
        start = tag;
    }
    const unsigned char* p = d + start;
    size_t left = n - start;
    if (left >= 4 && p[0] == 'f' && p[1] == 'L' && p[2] == 'a' && p[3] == 'C')
        return ProbeFlacAt(d, n, start, o, aNeed);
    if (left >= 12 && p[0] == 'R' && p[1] == 'I' && p[2] == 'F' && p[3] == 'F' && p[8] == 'W' && p[9] == 'A' &&
        p[10] == 'V' && p[11] == 'E') {
        size_t pos = start + 12;
        while (pos + 8 <= n) {
            unsigned csize = Le32(d + pos + 4);
            if (d[pos] == 'f' && d[pos + 1] == 'm' && d[pos + 2] == 't' && d[pos + 3] == ' ') {
                if (pos + 8 + 16 > n) break;
                const unsigned char* f = d + pos + 8;
                unsigned fmt = Le16(f);
                if (fmt != 1 && fmt != 0xFFFE) return ProbeBad;   // PCM or WAVE_FORMAT_EXTENSIBLE
                o.codec = CodecWav;
                o.channels = Le16(f + 2);
                o.rate = Le32(f + 4);
                o.bits = Le16(f + 14);
                return ProbeOk;
            }
            pos += 8 + csize + (csize & 1);
        }
        if (aNeed) *aNeed = n + 4096;
        return ProbeNeedMore;
    }
    if (left >= 8 && p[4] == 'f' && p[5] == 't' && p[6] == 'y' && p[7] == 'p') {
        // MP4 / M4A: the sample entry tells ALAC from AAC (needs the moov box in the buffer)
        for (size_t i = start; i + 4 <= n; i++) {
            if (d[i] == 'a' && d[i + 1] == 'l' && d[i + 2] == 'a' && d[i + 3] == 'c') { o.codec = CodecAlac; return ProbeOk; }
            if (d[i] == 'm' && d[i + 1] == 'p' && d[i + 2] == '4' && d[i + 3] == 'a') { o.codec = CodecAac; return ProbeOk; }
        }
        if (aNeed) *aNeed = 0;
        return ProbeNeedMore;
    }
    if (left >= 4 && p[0] == 'O' && p[1] == 'g' && p[2] == 'g' && p[3] == 'S') {
        for (size_t i = start; i + 8 <= n && i < start + 256; i++) {
            if (d[i] == 'O' && d[i + 1] == 'p' && d[i + 2] == 'u' && d[i + 3] == 's' && d[i + 4] == 'H') { o.codec = CodecOpus; return ProbeOk; }
            if (d[i] == 'v' && d[i + 1] == 'o' && d[i + 2] == 'r' && d[i + 3] == 'b' && d[i + 4] == 'i' && d[i + 5] == 's') { o.codec = CodecVorbis; return ProbeOk; }
            if (d[i] == 0x7F && d[i + 1] == 'F' && d[i + 2] == 'L' && d[i + 3] == 'A' && d[i + 4] == 'C') { o.codec = CodecFlac; return ProbeOk; }
        }
        return ProbeNotAudio;
    }
    if (left >= 4 && p[0] == 0xFF && (p[1] & 0xE0) == 0xE0) {
        unsigned layer = (p[1] >> 1) & 3;
        if (layer == 0) {   // ADTS AAC
            o.codec = CodecAac;
            o.rate = kAdtsRates[(p[2] >> 2) & 0x0F];
            o.channels = ((p[2] & 1) << 2) | (p[3] >> 6);
            return ProbeOk;
        }
        unsigned ver = (p[1] >> 3) & 3;
        unsigned ri = (p[2] >> 2) & 3;
        unsigned bi = p[2] >> 4;
        if (ver == 1 || ri == 3) return ProbeNotAudio;
        o.codec = CodecMp3;
        o.rate = kMpegRates[ver][ri];
        o.channels = (p[3] >> 6) == 3 ? 1 : 2;
        if (layer == 1) o.bits = 0;
        (void)bi;
        return ProbeOk;
    }
    return ProbeNotAudio;
}

AudioFormat ProbeFormat(const ProbeInfo& aInfo, unsigned long long aFileBytes)
{
    AudioFormat f;
    f.codec = aInfo.codec;
    f.bits = CodecLossless(aInfo.codec) ? aInfo.bits : 0;
    f.rate = aInfo.rate;
    f.channels = aInfo.channels;
    f.verified = true;
    if (aFileBytes && aInfo.durMs)
        f.kbps = (unsigned)((aFileBytes * 8ULL) / (unsigned long long)aInfo.durMs);
    return f;
}

// ------------------------------------------------------------------ analyser
static const int kFftN = 4096;

void Fft(double* re, double* im, int n)
{
    // bit reversal
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            double t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        double ang = -2.0 * 3.14159265358979323846 / len;
        double wr = cos(ang), wi = sin(ang);
        for (int i = 0; i < n; i += len) {
            double cr = 1.0, ci = 0.0;
            for (int k = 0; k < len / 2; k++) {
                int a = i + k, b = i + k + len / 2;
                double xr = re[b] * cr - im[b] * ci;
                double xi = re[b] * ci + im[b] * cr;
                re[b] = re[a] - xr; im[b] = im[a] - xi;
                re[a] += xr; im[a] += xi;
                double ncr = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = ncr;
            }
        }
    }
}

Analyser::Analyser()
    : iBits(16), iRate(44100), iChannels(2), iOrBits(0), iFrames(0), iBuf(0), iFill(0), iBlocks(0), iLoudBlocks(0),
      iLow(0), iMid(0), iAir(0), iEdge(0), iHigh(0)
{
}

Analyser::~Analyser() { delete[] iBuf; }

void Analyser::Begin(unsigned aBits, unsigned aRate, unsigned aChannels)
{
    iBits = aBits ? aBits : 16;
    iRate = aRate ? aRate : 44100;
    iChannels = aChannels ? aChannels : 2;
    iOrBits = 0;
    iFrames = 0;
    iFill = 0;
    iBlocks = iLoudBlocks = 0;
    iLow = iMid = iAir = iEdge = iHigh = 0;
    if (!iBuf) iBuf = new double[kFftN * 2];
}

bool Analyser::Enough() const
{
    return iLoudBlocks >= 24 || iFrames >= (unsigned long long)iRate * 12ULL;
}

void Analyser::Feed(const int* aS, int aFrames)
{
    if (!iBuf || aFrames <= 0 || Enough()) return;
    double scale = 1.0 / (double)(1UL << (iBits - 1));
    for (int i = 0; i < aFrames; i++) {
        double m = 0;
        for (unsigned c = 0; c < iChannels; c++) {
            int v = aS[i * iChannels + c];
            iOrBits |= (unsigned long)(v < 0 ? -v : v);
            m += v;
        }
        // analyse every 4th block only (cheap on the phone), spread over the first seconds
        if ((iBlocks & 3) == 0) iBuf[iFill] = m * scale / iChannels;
        if (++iFill == kFftN) {
            if ((iBlocks & 3) == 0) Block();
            iBlocks++;
            iFill = 0;
        }
    }
    iFrames += (unsigned long long)aFrames;
}

void Analyser::Block()
{
    double* re = iBuf;
    double* im = iBuf + kFftN;
    for (int i = 0; i < kFftN; i++) {
        double w = 0.5 - 0.5 * cos(2.0 * 3.14159265358979323846 * i / (kFftN - 1));
        re[i] *= w;
        im[i] = 0;
    }
    Fft(re, im, kFftN);
    // band means of |X|^2, normalised so a full-scale sine reads about 0 dB in its bin
    double norm = 4.0 / ((double)kFftN * (double)kFftN * 0.25);
    double binHz = (double)iRate / kFftN;
    double low = 0, mid = 0, air = 0, edge = 0, high = 0;
    int nl = 0, nm = 0, na = 0, ne = 0, nh = 0;
    for (int k = 1; k < kFftN / 2; k++) {
        double f = k * binHz;
        double pw = (re[k] * re[k] + im[k] * im[k]) * norm;
        if (f >= 2000 && f < 8000) { low += pw; nl++; }
        else if (f >= 12000 && f < 16000) { mid += pw; nm++; }
        else if (f >= 19500 && f < 21500) { air += pw; na++; }
        else if (f >= 22600 && f < 23600) { edge += pw; ne++; }
        else if (f >= 25000 && f < iRate * 0.45) { high += pw; nh++; }
    }
    low = nl ? low / nl : 0;
    mid = nm ? mid / nm : 0;
    air = na ? air / na : 0;
    edge = ne ? edge / ne : 0;
    high = nh ? high / nh : 0;
    // a block counts when the music is there in the low and mid bands (not silence / a fade)
    if (low > 1e-9 && mid > 1e-12) {
        iLoudBlocks++;
        iLow += low; iMid += mid; iAir += air; iEdge += edge; iHigh += high;
    }
}

static double Db(double p) { return p > 1e-30 ? 10.0 * log10(p) : -300.0; }

void Analyser::Bands(double* aLow, double* aMid, double* aAir, double* aHigh) const
{
    double n = iLoudBlocks ? (double)iLoudBlocks : 1.0;
    if (aLow) *aLow = Db(iLow / n);
    if (aMid) *aMid = Db(iMid / n);
    if (aAir) *aAir = Db(iAir / n);
    if (aHigh) *aHigh = Db(iHigh / n);
}

int Analyser::Verdict(unsigned* aEffBits, unsigned* aEffRate) const
{
    unsigned effBits = iBits, effRate = iRate;
    if (iOrBits) {
        unsigned tz = 0;
        unsigned long v = iOrBits;
        while ((v & 1) == 0 && tz < iBits) { v >>= 1; tz++; }
        effBits = iBits - tz;
    }
    if (aEffBits) *aEffBits = effBits;
    if (aEffRate) *aEffRate = effRate;
    if (iFrames < (unsigned long long)iRate * 2ULL || iOrBits == 0) return VerdictUnsure;
    if (iBits > 16 && effBits <= 16) {
        if (aEffBits) *aEffBits = effBits;
        return VerdictPadded;
    }
    if (iLoudBlocks < 4) return VerdictUnsure;
    double n = (double)iLoudBlocks;
    double mid = Db(iMid / n), air = Db(iAir / n), edge = Db(iEdge / n), high = Db(iHigh / n);
    if (iRate >= 88200 && high - mid < -60.0 && high < -115.0) {
        // music between 22.6 and 23.6 kHz: the source was 48 kHz, else 44.1 kHz (a poor resampler's
        // slow roll-off can make a 44.1 kHz source read as 48 kHz; both are "not Hi-Res")
        if (aEffRate) *aEffRate = (edge - mid > -30.0) ? 48000 : 44100;
        return VerdictUpsampled;
    }
    if (iRate >= 44100 && air - mid < -60.0 && air < -120.0) return VerdictLossySource;
    return VerdictGenuine;
}

AudioFormat Analyser::Apply(const AudioFormat& aIn, int aVerdict, unsigned aEffBits, unsigned aEffRate, Str* aNote)
{
    AudioFormat f = aIn;
    if (aNote) aNote->clear();
    if (aVerdict == VerdictPadded && aEffBits && aEffBits < f.bits) {
        if (aNote) {
            char b[64];
            sprintf(b, "%u-bit file carrying %u-bit audio", f.bits, aEffBits <= 16 ? 16 : aEffBits);
            *aNote = b;
        }
        f.bits = aEffBits <= 16 ? 16 : aEffBits;
    } else if (aVerdict == VerdictUpsampled && aEffRate && aEffRate < f.rate) {
        if (aNote) { *aNote = "likely upsampled from "; *aNote += RateLabel(aEffRate); }
        f.rate = aEffRate;
        f.upsampled = true;
    } else if (aVerdict == VerdictLossySource) {
        if (aNote) *aNote = "looks made from a lossy file";
        f.lossyLook = true;
    }
    return f;
}

}  // namespace hr
}  // namespace yt
