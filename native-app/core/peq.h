// peq: the app's own parametric equaliser for the songs it decodes itself (FLAC, Ogg Vorbis,
// Opus, MP3 and hi-res files). Portable C++98, fixed point, no Symbian headers.
//
// - Filters: peaking, low shelf, high shelf (RBJ audio EQ cookbook), up to kPeqMax, plus a
//   preamp. Coefficients are worked out in double once; the sound runs through 64-bit
//   accumulators with 24-bit internal samples, and the 16-bit output gets TPDF dither.
// - Sources of filters: the 8 sliders of the app's equaliser (peaking, about one octave wide)
//   and an IEM / headphone profile in the Equalizer APO "ParametricEQ.txt" format that AutoEq
//   and squig.link export:
//       Preamp: -6.2 dB
//       Filter 1: ON LSC Fc 105 Hz Gain 5.5 dB Q 0.70
//       Filter 2: ON PK Fc 2400 Hz Gain -3.1 dB Q 2.00
//   (PK / PEQ, LS / LSC, HS / HSC; Fc, Gain and Q in any order; OFF filters are skipped).
// - The preamp defaults to minus the largest boost so the sound never clips.
#ifndef YT_PEQ_H
#define YT_PEQ_H

namespace yt {

enum { kPeqMax = 20 };
enum TPeqType { PeqPeak = 0, PeqLowShelf = 1, PeqHighShelf = 2 };

struct PeqFilter
{
    int type;      // TPeqType
    int hz;        // centre / corner frequency
    int gainCb;    // gain, 1/100 dB
    int q1000;     // Q x 1000 (shelves: 707 = the usual slope)
};

struct PeqSet
{
    int n;
    PeqFilter f[kPeqMax];
    bool hasPreamp;   // a preamp was given (else AutoPreamp)
    int preampCb;
    PeqSet() : n(0), hasPreamp(false), preampCb(0) {}
    bool Add(int aType, int aHz, int aGainCb, int aQ1000);   // false when full or pointless (0 dB)
};

// Equalizer APO / AutoEq text -> filters. false when no filter was found.
bool PeqParseApo(const char* aText, int aLen, PeqSet& aOut);

// the app's 8 slider levels (mB, at kEqHz) added as peaking filters
void PeqAddGraphic(const int aLevelsMb[8], PeqSet& aOut);

// the gain of the whole set at aHz (dB x 100), at sample rate aRate. For the curve on screen
// and to map a profile onto the phone's own equaliser for streamed songs.
int PeqResponseCb(const PeqSet& aSet, int aRate, int aHz);

// the preamp used: the given one, else minus the largest boost of the curve (never above 0)
int PeqPreampCb(const PeqSet& aSet, int aRate);

// the filters running on interleaved 16-bit PCM
class PeqProcessor
{
public:
    PeqProcessor();
    // aRate: the output rate; aChannels 1 or 2. An empty set = bypass.
    void Init(const PeqSet& aSet, int aRate, int aChannels);
    bool Active() const { return iN > 0 || iPre != (1 << 28); }
    void Reset();                                   // clears the filter memory (after a seek)
    void Process(short* aBuf, int aFrames);         // in place
private:
    int iN, iCh;
    long long iPre;                                 // preamp, Q28
    int iB0[kPeqMax], iB1[kPeqMax], iB2[kPeqMax], iA1[kPeqMax], iA2[kPeqMax];   // Q28
    int iX1[kPeqMax][2], iX2[kPeqMax][2], iY1[kPeqMax][2], iY2[kPeqMax][2];   // 24-bit samples
    unsigned int iRnd;
};

}
#endif
