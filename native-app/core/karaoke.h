// karaoke.h: turns the singer's voice down (portable C++98, 16-bit interleaved stereo).
// The usual centre cancel, gentler: what is the same in both channels (the "mid", where a lead
// voice almost always sits) between about 180 Hz and 6 kHz is taken out of both, and the rest
// stays: the bass and kick (below), the cymbals and air (above), and everything panned to a side.
// Limits, as with every centre cancel: other centred sounds in that band (snare, a centred
// guitar or piano) drop too, reverb on the voice stays, and a mono song has no sides to keep,
// so the cut is not applied to it (Mono() tells). Amount 0..100 %, changes ramp smoothly.
#ifndef YT_KARAOKE_H
#define YT_KARAOKE_H

namespace yt {

struct Biquad {                      // Q28 coefficients, state in 64-bit
    long long b0, b1, b2, a1, a2;
    long long x1, x2, y1, y2;
    void Set(double b0, double b1, double b2, double a0, double a1, double a2);
    void Reset() { x1 = x2 = y1 = y2 = 0; }
    int Step(int x);
};

class VocalCut {
public:
    VocalCut() : iRate(0), iAmt(0), iTarget(0), iMono(false), iSide(0), iMid(0), iCount(0) {}
    void Init(int aRate);                 // the output rate; filters reset
    void Reset();                         // after a seek
    void SetAmount(int aPct);             // 0..100
    int Amount() const { return iTarget; }
    bool Active() const { return iTarget > 0 || iAmt > 0; }   // asked, or still fading out
    bool Mono() const { return iMono; }   // the song has (next to) no stereo: nothing is cut
    void Process(short* aBuf, int aFrames);
private:
    int iRate;
    int iAmt, iTarget;                    // 0..32768 now / asked
    bool iMono;
    long long iSide, iMid;                // energy over the last ~0.5 s
    int iCount;
    Biquad iLow, iLow2, iHigh, iHigh2;    // on the mid: below 180 Hz, above 6 kHz (4th order)
};

}
#endif
