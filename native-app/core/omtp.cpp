#include "omtp.h"
namespace yt {

void OmtpFix::Process(short* aBuf, int aFrames, bool aEnable)
{
    if (!aBuf || aFrames <= 0) return;
    if (!aEnable && iT == 0) return;            // bit-exact bypass
    for (int i = 0; i < aFrames; i++) {
        if (aEnable) { if (iT < kRamp) iT++; }
        else if (iT > 0) iT--;
        short* r = aBuf + 2 * i + 1;
        // gain goes 1 -> -1 linearly (crossing 0 at half ramp, so no step)
        int v = (*r * (kRamp - 2 * iT)) / kRamp;
        if (v > 32767) v = 32767;
        if (v < -32768) v = -32768;
        *r = (short)v;
    }
}

}
