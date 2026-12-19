// omtp.h: phase fix for a CTIA headset in an OMTP jack (portable C++98).
// The swapped return puts both drivers in series, so the ears hear one signal: the
// difference of the two outputs. Inverting R makes that signal L + R (mono).
// Because the sum is linear, the same filter on both channels filters the sum, so
// ON also applies a low shelf (body: the mono sum sounds thin) and make-up gain
// (the sum of a wide mix is quieter) with a soft limiter. OFF is a true bypass
// (buffer untouched). Switching ramps over ~11 ms at 48 kHz. Integer maths only.
#ifndef YT_OMTP_H
#define YT_OMTP_H
namespace yt {

class OmtpFix {
public:
    enum { kRamp = 512 };                       // frames from normal to fixed
    OmtpFix();
    void SetRate(int aHz);                      // output sample rate (builds the shelf)
    void Reset();
    int Phase() const { return iT; }            // 0 = normal, kRamp = fully on
    // aBuf: interleaved 16-bit stereo. Mono or aFrames <= 0: untouched.
    void Process(short* aBuf, int aFrames, bool aEnable);
private:
    struct Biq { int x1, x2, y1, y2; };
    int Wet(Biq& aS, int aIn) const;
    int iT, iRate;
    int iB0, iB1, iB2, iA1, iA2;                // Q13 coefficients incl. make-up gain
    Biq iL, iR;
};

}
#endif
