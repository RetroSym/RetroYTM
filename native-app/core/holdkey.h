// holdkey.h: short press vs long press of a volume button (the 808's side rocker, or the
// volume buttons of a wired headset remote when the phone passes them on). Portable, header
// only, no Symbian types, so the host tests can drive it.
//
// RemCon (Symbian's remote control framework) reports a button as one of
//   Click            a short tap
//   Press ... Release  the button held (some phones send Press/Release for every tap too)
// With hold-to-skip on:
//   Click                          -> one volume step
//   Press, Release before the timer -> one volume step (at the release)
//   Press, timer fires (still held) -> skip: up = next song, down = previous song;
//                                      the Release after it does nothing
//   a Press repeated while held is ignored (some remotes repeat it)
// With hold-to-skip off every Press or Click is a volume step, as before.
#ifndef YT_HOLDKEY_H
#define YT_HOLDKEY_H

namespace yt {

class HoldKey
{
public:
    enum { kHoldMs = 500 };                       // how long "held" is
    enum TAct { ActPress = 0, ActRelease = 1, ActClick = 2 };
    enum TOut { OutNone = 0, OutStep = 1, OutStartTimer = 2, OutCancelTimer = 4 };

    HoldKey() : iDir(0), iFired(false), iOn(true) {}

    void SetOn(bool aOn) { iOn = aOn; Reset(); }
    bool On() const { return iOn; }
    bool Holding() const { return iDir != 0; }

    // a button event; aDir +1 volume up, -1 volume down. Returns a mask of TOut; OutStep means
    // "one volume step in aDir".
    int Key(int aDir, int aAct)
    {
        if (!iOn) return aAct == ActRelease ? OutNone : OutStep;
        int out = OutNone;
        switch (aAct) {
        case ActClick:
            if (iDir) out |= OutCancelTimer;
            Reset();
            out |= OutStep;
            break;
        case ActPress:
            if (iDir == aDir) break;              // repeated while held
            if (iDir) out |= OutCancelTimer;      // the other button: start over with this one
            iDir = aDir;
            iFired = false;
            out |= OutStartTimer;
            break;
        case ActRelease:
            if (iDir != aDir) break;              // a stray release (or of the other button)
            out |= OutCancelTimer;
            if (!iFired) out |= OutStep;
            Reset();
            break;
        default:
            break;
        }
        return out;
    }

    // the hold timer fired: +1 skip to the next song, -1 previous, 0 nothing (already fired / no hold)
    int Timer()
    {
        if (!iDir || iFired) return 0;
        iFired = true;                            // keep iDir: the coming Release is swallowed
        return iDir;
    }

    // forget a hold in progress (the key target was re-registered, the app went away, ...)
    void Reset() { iDir = 0; iFired = false; }

private:
    int iDir;
    bool iFired;
    bool iOn;
};

}
#endif
