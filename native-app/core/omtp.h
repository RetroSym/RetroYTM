// omtp.h: phase fix for a CTIA headset in an OMTP jack (portable C++98).
// The swapped return puts both drivers in series, so the ears hear L - R and the
// centre (vocals, bass) cancels. Inverting R makes that loop L + R (mono).
// OFF is a true bypass (buffer untouched). Switching ramps over ~11 ms at 48 kHz.
#ifndef YT_OMTP_H
#define YT_OMTP_H
namespace yt {

class OmtpFix {
public:
    enum { kRamp = 512 };                       // frames from normal to inverted
    OmtpFix() : iT(0) {}
    void Reset() { iT = 0; }
    int Phase() const { return iT; }            // 0 = normal, kRamp = fully inverted
    // aBuf: interleaved 16-bit stereo. Mono or aFrames <= 0: untouched.
    void Process(short* aBuf, int aFrames, bool aEnable);
private:
    int iT;
};

}
#endif
