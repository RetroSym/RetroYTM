#include "karaoke.h"
#include <math.h>

namespace yt {

void Biquad::Set(double aB0, double aB1, double aB2, double aA0, double aA1, double aA2)
{
    const double q = 268435456.0;         // 2^28
    b0 = (long long)(aB0 / aA0 * q); b1 = (long long)(aB1 / aA0 * q); b2 = (long long)(aB2 / aA0 * q);
    a1 = (long long)(aA1 / aA0 * q); a2 = (long long)(aA2 / aA0 * q);
    Reset();
}

// the state keeps 8 bits below the sample: a low cutoff (poles near 1) amplifies rounding a lot
int Biquad::Step(int aX)
{
    long long x = (long long)aX << 8;
    long long acc = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
    long long y = acc >> 28;
    x2 = x1; x1 = x;
    y2 = y1; y1 = y;
    return (int)(y >> 8);
}

// RBJ cookbook, Q = 0.7071 (Butterworth)
static void LowPass(Biquad& f, double aHz, int aRate)
{
    double w = 2.0 * 3.14159265358979 * aHz / aRate, c = cos(w), al = sin(w) / (2.0 * 0.70710678);
    f.Set((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
}
static void HighPass(Biquad& f, double aHz, int aRate)
{
    double w = 2.0 * 3.14159265358979 * aHz / aRate, c = cos(w), al = sin(w) / (2.0 * 0.70710678);
    f.Set((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
}

void VocalCut::Init(int aRate)
{
    iRate = aRate > 0 ? aRate : 44100;
    LowPass(iLow, 180.0, iRate);
    LowPass(iLow2, 180.0, iRate);
    HighPass(iHigh, iRate > 13000 ? 6000.0 : iRate * 0.4, iRate);
    HighPass(iHigh2, iRate > 13000 ? 6000.0 : iRate * 0.4, iRate);
    Reset();
}

void VocalCut::Reset()
{
    iLow.Reset(); iLow2.Reset();
    iHigh.Reset(); iHigh2.Reset();
    iSide = iMid = 0;
    iCount = 0;
    iMono = false;
}

void VocalCut::SetAmount(int aPct)
{
    if (aPct < 0) aPct = 0;
    if (aPct > 100) aPct = 100;
    iTarget = aPct;
}

void VocalCut::Process(short* aBuf, int aFrames)
{
    if (!iRate) Init(44100);
    int target = iMono ? 0 : iTarget * 32768 / 100;
    if (target == 0 && iAmt == 0) {
        // still watch the stereo, so the cut can start once the song turns out not to be mono
        for (int i = 0; i < aFrames; i++) {
            int l = aBuf[2 * i], r = aBuf[2 * i + 1];
            int s = (l - r) >> 1, m = (l + r) >> 1;
            iSide += (long long)s * s; iMid += (long long)m * m;
        }
    }
    for (int i = 0; i < aFrames && (target || iAmt); i++) {
        int l = aBuf[2 * i], r = aBuf[2 * i + 1];
        int m = (l + r) >> 1, s = (l - r) >> 1;
        iSide += (long long)s * s; iMid += (long long)m * m;
        int band = m - iLow2.Step(iLow.Step(m)) - iHigh2.Step(iHigh.Step(m));   // the voice's range of the mid
        if (iAmt < target) iAmt += 8; else if (iAmt > target) iAmt -= 8;    // ~90 ms ramp at 44.1 kHz
        if (iAmt < 0) iAmt = 0;
        if (iAmt > 32768) iAmt = 32768;
        int cut = (int)(((long long)band * iAmt) >> 15);
        int nl = l - cut, nr = r - cut;
        aBuf[2 * i] = (short)(nl > 32767 ? 32767 : nl < -32768 ? -32768 : nl);
        aBuf[2 * i + 1] = (short)(nr > 32767 ? 32767 : nr < -32768 ? -32768 : nr);
    }
    // every ~0.5 s: mono when the sides are under 1 % of the mid's energy (and there is sound)
    iCount += aFrames;
    if (iCount >= iRate / 2) {
        bool quiet = iMid < (long long)iCount * 100;    // near silence: no verdict
        if (!quiet) iMono = iSide * 100 < iMid;
        iSide = iMid = 0;
        iCount = 0;
    }
}

}
