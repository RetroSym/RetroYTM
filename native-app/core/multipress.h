// multipress.h: single, double and triple presses of a headset's one button (play/pause).
// Portable, header only, no Symbian types, so the host tests can drive it.
//
// Each press opens (or extends) a short window; when it closes with no more presses the count is
// the answer: 1 = play/pause, 2 = next song, 3 or more = previous song. A press that comes within
// kDupMs of the one before is the same press sent twice (some earbuds do) and is not counted.
// With it off every press is play/pause at once, as before.
#ifndef YT_MULTIPRESS_H
#define YT_MULTIPRESS_H

namespace yt {

class MultiPress
{
public:
    enum { kWindowMs = 450, kDupMs = 120 };
    enum TOut { OutNone = 0, OutToggle = 1, OutNext = 2, OutPrev = 3 };

    MultiPress() : iCount(0), iLast(0), iDeadline(0), iArmed(false), iOn(true) {}

    void SetOn(bool aOn) { iOn = aOn; iArmed = false; iCount = 0; }
    bool On() const { return iOn; }
    bool Armed() const { return iArmed; }

    // a press at aNowMs. Off: OutToggle at once. On: OutNone, then Due() tells when it is over.
    int Press(long aNowMs)
    {
        if (!iOn) return OutToggle;
        if (iArmed && aNowMs - iLast < kDupMs) return OutNone;     // the same press, sent twice
        if (!iArmed) iCount = 0;
        iCount++;
        iArmed = true;
        iLast = aNowMs;
        iDeadline = aNowMs + kWindowMs;
        return OutNone;
    }
    // ms until the window closes (0: it has), -1 when nothing waits
    long WaitMs(long aNowMs) const
    {
        if (!iArmed) return -1;
        return iDeadline > aNowMs ? iDeadline - aNowMs : 0;
    }
    // when the window has closed: what the presses meant (once), else OutNone
    int Due(long aNowMs)
    {
        if (!iArmed || aNowMs < iDeadline) return OutNone;
        iArmed = false;
        int n = iCount;
        iCount = 0;
        return n >= 3 ? OutPrev : n == 2 ? OutNext : OutToggle;
    }
private:
    int iCount;
    long iLast, iDeadline;
    bool iArmed, iOn;
};

}
#endif
