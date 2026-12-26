// gpu_math: small helpers of the GPU screens
#ifndef GPU_MATH_H
#define GPU_MATH_H
#include <e32std.h>
inline TReal32 Mix(TReal32 a, TReal32 b, TReal32 t) { return a + (b - a) * t; }
inline TReal32 Clamp01(TReal32 v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
inline TReal32 Lim(TReal32 v, TReal32 a, TReal32 b) { return v < a ? a : (v > b ? b : v); }
void GpuTime(TInt aMs, TDes& aOut);         // appends "3:05"
// microseconds, good for one frame to the next (the DLL keeps no statics, so no wrap counting:
// NTickCount is 1 ms and 49 days long)
inline TInt64 NowUs() { return (TInt64)User::NTickCount() * 1000; }

inline TBool Ease(TReal32& aX, TReal32 aTo, TReal32 aRate, TReal32 aDt)
    {
    if (aX == aTo) return EFalse;
    aX += (aTo - aX) * Min((TReal32)1, aDt * aRate);
    if (Abs(aX - aTo) < 0.01f) aX = aTo;
    return ETrue;
    }
#endif
