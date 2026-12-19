#include "omtp.h"
#include <math.h>
namespace yt {

namespace {
const double kShelfHz = 150.0;     // low shelf corner
const double kShelfDb = 4.0;       // body added to the mono sum
const double kGainDb = 3.0;        // make-up gain
const int kKnee = 24576;           // soft limiter starts here (of 32768)

int SoftClip(int v)
{
    int s = v < 0 ? -1 : 1, a = v < 0 ? -v : v;
    if (a > kKnee) { int e = a - kKnee; a = kKnee + (int)(((long long)e * 8192) / (e + 8192)); }
    if (a > 32767) a = 32767;
    return s * a;
}
}

OmtpFix::OmtpFix() : iT(0), iRate(0) { Reset(); SetRate(44100); }

void OmtpFix::Reset()
{
    iT = 0;
    iL.x1 = iL.x2 = iL.y1 = iL.y2 = 0;
    iR = iL;
}

void OmtpFix::SetRate(int aHz)
{
    if (aHz < 8000) aHz = 8000;
    if (aHz == iRate) return;
    iRate = aHz;
    // RBJ low shelf, Q = 0.707, plus linear make-up gain
    double A = pow(10.0, kShelfDb / 40.0), g = pow(10.0, kGainDb / 20.0);
    double w0 = 2.0 * 3.14159265358979 * kShelfHz / (double)aHz;
    double cw = cos(w0), sw = sin(w0), alpha = sw / (2.0 * 0.7071), sq = 2.0 * sqrt(A) * alpha;
    double b0 = A * ((A + 1) - (A - 1) * cw + sq);
    double b1 = 2 * A * ((A - 1) - (A + 1) * cw);
    double b2 = A * ((A + 1) - (A - 1) * cw - sq);
    double a0 = (A + 1) + (A - 1) * cw + sq;
    double a1 = -2 * ((A - 1) + (A + 1) * cw);
    double a2 = (A + 1) + (A - 1) * cw - sq;
    iB0 = (int)floor(g * b0 / a0 * 8192.0 + 0.5);
    iB1 = (int)floor(g * b1 / a0 * 8192.0 + 0.5);
    iB2 = (int)floor(g * b2 / a0 * 8192.0 + 0.5);
    iA1 = (int)floor(a1 / a0 * 8192.0 + 0.5);
    iA2 = (int)floor(a2 / a0 * 8192.0 + 0.5);
}

int OmtpFix::Wet(Biq& s, int in) const
{
    long long acc = (long long)iB0 * in + (long long)iB1 * s.x1 + (long long)iB2 * s.x2
                  - (long long)iA1 * s.y1 - (long long)iA2 * s.y2;
    int y = (int)((acc + 4096) >> 13);
    s.x2 = s.x1; s.x1 = in;
    s.y2 = s.y1; s.y1 = y;                     // filter state keeps the unclipped value
    return SoftClip(y);
}

void OmtpFix::Process(short* aBuf, int aFrames, bool aEnable)
{
    if (!aBuf || aFrames <= 0) return;
    if (!aEnable && iT == 0) return;           // bit-exact bypass
    for (int i = 0; i < aFrames; i++) {
        if (aEnable) { if (iT < kRamp) iT++; }
        else if (iT > 0) iT--;
        short* p = aBuf + 2 * i;
        int l = p[0], r = p[1];
        int lw = Wet(iL, l);
        int rw = -Wet(iR, r);                   // R inverted: the series loop now sums L + R
        int lo = l + (int)(((long long)(lw - l) * iT) / kRamp);
        int ro = r + (int)(((long long)(rw - r) * iT) / kRamp);
        if (lo > 32767) lo = 32767;
        if (lo < -32768) lo = -32768;
        if (ro > 32767) ro = 32767;
        if (ro < -32768) ro = -32768;
        p[0] = (short)lo; p[1] = (short)ro;
    }
}

}
