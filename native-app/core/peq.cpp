// peq: see peq.h
#include "peq.h"
#include "eq.h"
#include <math.h>

namespace yt {

static const double kPi = 3.14159265358979323846;

bool PeqSet::Add(int aType, int aHz, int aGainCb, int aQ1000)
{
    if (n >= kPeqMax || aHz <= 0 || aGainCb == 0) return false;
    if (aQ1000 < 50) aQ1000 = 50;
    if (aQ1000 > 20000) aQ1000 = 20000;
    if (aGainCb > 1500) aGainCb = 1500;            // +-15 dB: keeps every coefficient inside Q28
    if (aGainCb < -1500) aGainCb = -1500;
    f[n].type = aType; f[n].hz = aHz; f[n].gainCb = aGainCb; f[n].q1000 = aQ1000;
    n++;
    return true;
}

// ------------------------------------------------------------------ text
static bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r'; }
static char Up(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c; }

// word equal (case-insensitive) at p..p+n
static bool WordIs(const char* p, int n, const char* w)
{
    int i = 0;
    for (; i < n && w[i]; i++) if (Up(p[i]) != w[i]) return false;
    return i == n && w[i] == 0;
}

// a number at p (sign, digits, '.' digits) -> x1000; advances i
static bool Num1000(const char* p, int n, int& i, long& out)
{
    while (i < n && IsSpace(p[i])) i++;
    bool neg = false;
    if (i < n && (p[i] == '-' || p[i] == '+')) { neg = p[i] == '-'; i++; }
    long whole = 0, frac = 0; int fd = 0, digits = 0;
    while (i < n && p[i] >= '0' && p[i] <= '9') { if (whole < 10000000) whole = whole * 10 + (p[i] - '0'); i++; digits++; }
    if (i < n && (p[i] == '.' || p[i] == ',')) {
        i++;
        while (i < n && p[i] >= '0' && p[i] <= '9') { if (fd < 3) { frac = frac * 10 + (p[i] - '0'); fd++; } i++; digits++; }
    }
    if (!digits) return false;
    while (fd < 3) { frac *= 10; fd++; }
    out = whole * 1000 + frac;
    if (neg) out = -out;
    return true;
}

static void ParseLine(const char* p, int n, PeqSet& aOut, bool& aAny)
{
    int i = 0;
    while (i < n && IsSpace(p[i])) i++;
    int ws = i;
    while (i < n && p[i] != ':' && !IsSpace(p[i])) i++;
    if (WordIs(p + ws, i - ws, "PREAMP")) {
        if (i < n && p[i] == ':') i++;
        long v;
        if (Num1000(p, n, i, v)) { aOut.hasPreamp = true; aOut.preampCb = (int)(v / 10); }
        return;
    }
    if (!WordIs(p + ws, i - ws, "FILTER")) return;
    while (i < n && p[i] != ':') i++;                 // "Filter 3:"
    if (i >= n) return;
    i++;
    bool on = true;
    int type = -1;
    long fc = -1, gain = 0, q = 707;
    bool hasQ = false;
    while (i < n) {
        while (i < n && IsSpace(p[i])) i++;
        int s = i;
        while (i < n && !IsSpace(p[i])) i++;
        int len = i - s;
        if (len == 0) break;
        const char* w = p + s;
        if (WordIs(w, len, "ON")) on = true;
        else if (WordIs(w, len, "OFF")) on = false;
        else if (WordIs(w, len, "PK") || WordIs(w, len, "PEQ") || WordIs(w, len, "MODAL")) type = PeqPeak;
        else if (WordIs(w, len, "LS") || WordIs(w, len, "LSC") || WordIs(w, len, "LSQ")) type = PeqLowShelf;
        else if (WordIs(w, len, "HS") || WordIs(w, len, "HSC") || WordIs(w, len, "HSQ")) type = PeqHighShelf;
        else if (WordIs(w, len, "FC")) { long v; if (Num1000(p, n, i, v)) fc = v / 1000; }
        else if (WordIs(w, len, "GAIN")) { long v; if (Num1000(p, n, i, v)) gain = v; }
        else if (WordIs(w, len, "Q")) { long v; if (Num1000(p, n, i, v)) { q = v; hasQ = true; } }
    }
    if (!on || type < 0 || fc <= 0) return;
    if (!hasQ && type != PeqPeak) q = 707;
    if (aOut.Add(type, (int)fc, (int)(gain / 10), (int)q)) aAny = true;
}

bool PeqParseApo(const char* aText, int aLen, PeqSet& aOut)
{
    bool any = false;
    int s = 0;
    for (int i = 0; i <= aLen; i++) {
        if (i == aLen || aText[i] == '\n') {
            if (i > s) ParseLine(aText + s, i - s, aOut, any);
            s = i + 1;
        }
    }
    return any;
}

void PeqAddGraphic(const int aLevelsMb[8], PeqSet& aOut)
{
    for (int b = 0; b < kEqBands; b++) {
        int cb = aLevelsMb[b];                        // mB are 1/100 dB already
        int type = b == 0 ? PeqLowShelf : (b == kEqBands - 1 ? PeqHighShelf : PeqPeak);
        aOut.Add(type, kEqHz[b], cb, type == PeqPeak ? 1400 : 707);   // Q 1.4: about one octave
    }
}

// ------------------------------------------------------------------ design (RBJ cookbook)
struct Coef { double b0, b1, b2, a1, a2; };

static Coef Design(const PeqFilter& aF, int aRate)
{
    Coef c;
    double fs = aRate > 0 ? aRate : 48000;
    double hz = aF.hz;
    if (hz > fs * 0.49) hz = fs * 0.49;
    double A = pow(10.0, aF.gainCb / 4000.0);        // sqrt of the linear gain
    double w0 = 2 * kPi * hz / fs;
    double cw = cos(w0), sw = sin(w0);
    double q = aF.q1000 / 1000.0;
    double alpha = sw / (2 * q);
    double b0, b1, b2, a0, a1, a2;
    if (aF.type == PeqLowShelf || aF.type == PeqHighShelf) {
        double sa = 2 * sqrt(A) * alpha;
        if (aF.type == PeqLowShelf) {
            b0 = A * ((A + 1) - (A - 1) * cw + sa);
            b1 = 2 * A * ((A - 1) - (A + 1) * cw);
            b2 = A * ((A + 1) - (A - 1) * cw - sa);
            a0 = (A + 1) + (A - 1) * cw + sa;
            a1 = -2 * ((A - 1) + (A + 1) * cw);
            a2 = (A + 1) + (A - 1) * cw - sa;
        } else {
            b0 = A * ((A + 1) + (A - 1) * cw + sa);
            b1 = -2 * A * ((A - 1) + (A + 1) * cw);
            b2 = A * ((A + 1) + (A - 1) * cw - sa);
            a0 = (A + 1) - (A - 1) * cw + sa;
            a1 = 2 * ((A - 1) - (A + 1) * cw);
            a2 = (A + 1) - (A - 1) * cw - sa;
        }
    } else {
        b0 = 1 + alpha * A; b1 = -2 * cw; b2 = 1 - alpha * A;
        a0 = 1 + alpha / A; a1 = -2 * cw; a2 = 1 - alpha / A;
    }
    c.b0 = b0 / a0; c.b1 = b1 / a0; c.b2 = b2 / a0; c.a1 = a1 / a0; c.a2 = a2 / a0;
    return c;
}

static double MagDb(const Coef& c, double w)
{
    // |H(e^jw)| for b0 + b1 z^-1 + b2 z^-2 over 1 + a1 z^-1 + a2 z^-2
    double cr = cos(w), ci = -sin(w), c2r = cos(2 * w), c2i = -sin(2 * w);
    double nr = c.b0 + c.b1 * cr + c.b2 * c2r, ni = c.b1 * ci + c.b2 * c2i;
    double dr = 1 + c.a1 * cr + c.a2 * c2r, di = c.a1 * ci + c.a2 * c2i;
    double num = nr * nr + ni * ni, den = dr * dr + di * di;
    if (den <= 0 || num <= 0) return 0;
    return 10 * log10(num / den);
}

int PeqResponseCb(const PeqSet& aSet, int aRate, int aHz)
{
    double fs = aRate > 0 ? aRate : 48000;
    double hz = aHz;
    if (hz > fs * 0.49) hz = fs * 0.49;
    double w = 2 * kPi * hz / fs;
    double db = 0;
    for (int i = 0; i < aSet.n; i++) db += MagDb(Design(aSet.f[i], aRate), w);
    return (int)(db * 100 + (db >= 0 ? 0.5 : -0.5));
}

int PeqPreampCb(const PeqSet& aSet, int aRate)
{
    if (aSet.hasPreamp) return aSet.preampCb > 0 ? 0 : aSet.preampCb;
    int mx = 0;
    for (int hz = 20; hz <= 20000; hz = hz * 106 / 100 + 1) {   // about 1/10 octave steps
        int r = PeqResponseCb(aSet, aRate, hz);
        if (r > mx) mx = r;
    }
    return -mx;
}

// ------------------------------------------------------------------ processing
static int Q28(double v)
{
    double s = v * (double)(1 << 28);
    if (s > 2147483647.0) s = 2147483647.0;
    if (s < -2147483648.0) s = -2147483648.0;
    return (int)(s + (s >= 0 ? 0.5 : -0.5));
}

PeqProcessor::PeqProcessor() : iN(0), iCh(2), iPre(1 << 28), iRnd(0x12345678u) { Reset(); }

void PeqProcessor::Init(const PeqSet& aSet, int aRate, int aChannels)
{
    iCh = aChannels == 1 ? 1 : 2;
    iN = 0;
    iPre = 1 << 28;
    if (aSet.n <= 0) { Reset(); return; }
    int pre = PeqPreampCb(aSet, aRate);
    iPre = Q28(pow(10.0, pre / 2000.0));
    for (int i = 0; i < aSet.n && iN < kPeqMax; i++) {
        Coef c = Design(aSet.f[i], aRate);
        iB0[iN] = Q28(c.b0); iB1[iN] = Q28(c.b1); iB2[iN] = Q28(c.b2);
        iA1[iN] = Q28(c.a1); iA2[iN] = Q28(c.a2);
        iN++;
    }
    Reset();
}

void PeqProcessor::Reset()
{
    for (int i = 0; i < kPeqMax; i++)
        for (int c = 0; c < 2; c++) { iX1[i][c] = iX2[i][c] = iY1[i][c] = iY2[i][c] = 0; }
}

void PeqProcessor::Process(short* aBuf, int aFrames)
{
    if (!Active() || aFrames <= 0) return;
    const int rnd = 1 << 27;
    for (int fr = 0; fr < aFrames; fr++) {
        for (int c = 0; c < iCh; c++) {
            short* p = aBuf + fr * iCh + c;
            // 16-bit in -> 24-bit internal (x256), preamp first so the filters have headroom
            long long x = ((long long)((int)*p << 8) * iPre + rnd) >> 28;
            int v = (int)x;
            for (int i = 0; i < iN; i++) {
                long long acc = (long long)iB0[i] * v + (long long)iB1[i] * iX1[i][c] + (long long)iB2[i] * iX2[i][c]
                              - (long long)iA1[i] * iY1[i][c] - (long long)iA2[i] * iY2[i][c];
                int y = (int)((acc + rnd) >> 28);
                iX2[i][c] = iX1[i][c]; iX1[i][c] = v;
                iY2[i][c] = iY1[i][c]; iY1[i][c] = y;
                v = y;
            }
            // TPDF dither (two uniform values of one 16-bit step), back to 16 bits
            iRnd = iRnd * 1664525u + 1013904223u;
            int d1 = (int)((iRnd >> 24) & 0xff);
            iRnd = iRnd * 1664525u + 1013904223u;
            int d2 = (int)((iRnd >> 24) & 0xff);
            int o = (v + d1 - d2 + 128) >> 8;
            if (o > 32767) o = 32767;
            if (o < -32768) o = -32768;
            *p = (short)o;
        }
    }
}

}
