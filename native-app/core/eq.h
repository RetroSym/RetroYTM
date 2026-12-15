// eq: the equaliser's settings, presets and band mapping (portable C++98, no Symbian headers).
// The app shows 8 bands at fixed frequencies (kEqHz). The phone's own equaliser
// (CAudioEqualizer) has its own band count and centre frequencies, so EqMap spreads the 8
// levels over the phone's bands (linear in octaves, clamped to the phone's limits).
// Levels are in millibels (mB, 100 mB = 1 dB), the unit the Symbian effects API uses.
#ifndef YT_EQ_H
#define YT_EQ_H

namespace yt {

enum { kEqBands = 8, kEqMaxPhoneBands = 32, kEqStepMb = 50 };
extern const int kEqHz[kEqBands];             // 60 125 250 500 1k 2k 4k 12k

// presets: 0 Flat ... kEqPresetCount - 1 = the user's own ("Custom")
int EqPresetCount();
const char* EqPresetName(int aPreset);        // UTF-8, never NULL ("" out of range)
int EqCustomPreset();                         // index of "Custom"

struct EqConfig
{
    bool on;              // master switch: equaliser and every effect
    int preset;           // 0 .. EqPresetCount() - 1
    int custom[kEqBands]; // the Custom levels, mB
    bool bass;            // bass boost (the phone's effect is on/off)
    int wide;             // stereo widening 0..100, 0 = off
    bool loud;            // loudness (fuller sound at low volume)
};

void EqDefaults(EqConfig& aCfg);
// the 8 levels the config plays (the preset's or Custom), mB
void EqLevels(const EqConfig& aCfg, int aOut[kEqBands]);
// set one band: switches to Custom, keeping the other bands as they sound now
void EqSetBand(EqConfig& aCfg, int aBand, int aMb, int aMinMb, int aMaxMb);
// spread 8 levels over the phone's bands (aHz[i] = centre of phone band i, ascending)
void EqMap(const int aLevels[kEqBands], int aPhoneBands, const int* aHz,
           int aMinMb, int aMaxMb, int* aOut);
// settings text "on,preset,bass,wide,loud,c0,..,c7" (all integers); aCap >= 96 is enough
int EqFormat(const EqConfig& aCfg, char* aBuf, int aCap);
// parse it; fields that are missing or bad keep their default. false = nothing usable
bool EqParse(const char* aText, int aLen, EqConfig& aCfg);
int EqClamp(int aMb, int aMinMb, int aMaxMb);  // also rounds to kEqStepMb

} // namespace yt
#endif
