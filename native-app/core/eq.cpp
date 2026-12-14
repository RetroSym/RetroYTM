// eq: see eq.h
#include "eq.h"
#include <math.h>

namespace yt {

const int kEqHz[kEqBands] = { 60, 125, 250, 500, 1000, 2000, 4000, 12000 };

struct EqPreset { const char* name; signed char db[kEqBands]; };

// dB per band; the last row is Custom (its levels live in EqConfig::custom)
static const EqPreset kPresets[] = {
    { "Flat",         {  0,  0,  0,  0,  0,  0,  0,  0 } },
    { "Bass booster", {  8,  6,  4,  1,  0,  0,  0,  0 } },
    { "Rock",         {  5,  4,  2, -1, -2,  1,  4,  5 } },
    { "Pop",          { -1,  1,  3,  4,  3,  1, -1, -1 } },
    { "Jazz",         {  3,  2,  1,  2, -1, -1,  1,  3 } },
    { "Classical",    {  4,  3,  2,  0,  0,  0,  2,  4 } },
    { "Vocal",        { -2, -1,  0,  3,  4,  3,  1,  0 } },
    { "Treble",       {  0,  0,  0,  0,  1,  3,  5,  7 } },
    { "Custom",       {  0,  0,  0,  0,  0,  0,  0,  0 } },
};
static const int kPresetCount = (int)(sizeof(kPresets) / sizeof(kPresets[0]));

int EqPresetCount() { return kPresetCount; }
int EqCustomPreset() { return kPresetCount - 1; }
const char* EqPresetName(int aPreset)
{
    return (aPreset >= 0 && aPreset < kPresetCount) ? kPresets[aPreset].name : "";
}

void EqDefaults(EqConfig& aCfg)
{
    aCfg.on = false;
    aCfg.preset = 0;
    for (int i = 0; i < kEqBands; i++) aCfg.custom[i] = 0;
    aCfg.bass = false;
    aCfg.wide = 0;
    aCfg.loud = false;
}

int EqClamp(int aMb, int aMinMb, int aMaxMb)
{
    // round to the nearest step (towards zero on exact halves is fine)
    int s = kEqStepMb;
    int r = aMb >= 0 ? (aMb + s / 2) / s * s : -((-aMb + s / 2) / s * s);
    if (aMinMb < aMaxMb) {
        if (r < aMinMb) r = aMinMb;
        if (r > aMaxMb) r = aMaxMb;
    }
    return r;
}

void EqLevels(const EqConfig& aCfg, int aOut[kEqBands])
{
    int p = aCfg.preset;
    if (p < 0 || p >= kPresetCount) p = 0;
    for (int i = 0; i < kEqBands; i++)
        aOut[i] = p == EqCustomPreset() ? aCfg.custom[i] : kPresets[p].db[i] * 100;
}

void EqSetBand(EqConfig& aCfg, int aBand, int aMb, int aMinMb, int aMaxMb)
{
    if (aBand < 0 || aBand >= kEqBands) return;
    if (aCfg.preset != EqCustomPreset()) {
        int cur[kEqBands];
        EqLevels(aCfg, cur);
        for (int i = 0; i < kEqBands; i++) aCfg.custom[i] = cur[i];
        aCfg.preset = EqCustomPreset();
    }
    aCfg.custom[aBand] = EqClamp(aMb, aMinMb, aMaxMb);
}

void EqMap(const int aLevels[kEqBands], int aPhoneBands, const int* aHz,
           int aMinMb, int aMaxMb, int* aOut)
{
    double lx[kEqBands];
    for (int i = 0; i < kEqBands; i++) lx[i] = log((double)kEqHz[i]);
    for (int b = 0; b < aPhoneBands; b++) {
        double f = aHz[b] > 0 ? (double)aHz[b] : 1.0;
        double x = log(f);
        double v;
        if (x <= lx[0]) v = aLevels[0];
        else if (x >= lx[kEqBands - 1]) v = aLevels[kEqBands - 1];
        else {
            int k = 0;
            while (k < kEqBands - 2 && x > lx[k + 1]) k++;
            double t = (x - lx[k]) / (lx[k + 1] - lx[k]);
            v = aLevels[k] + (aLevels[k + 1] - aLevels[k]) * t;
        }
        int mb = v >= 0 ? (int)(v + 0.5) : -(int)(-v + 0.5);
        if (aMinMb < aMaxMb) {
            if (mb < aMinMb) mb = aMinMb;
            if (mb > aMaxMb) mb = aMaxMb;
        }
        aOut[b] = mb;
    }
}

// append ",<v>" (or "<v>" when first) to aBuf; returns the new length, stops at aCap - 1
static int PutInt(char* aBuf, int n, int aCap, int aV, bool aComma)
{
    char t[16];
    int k = 0;
    unsigned int u = aV < 0 ? (unsigned int)(-(long)aV) : (unsigned int)aV;
    do { t[k++] = (char)('0' + u % 10); u /= 10; } while (u && k < 12);
    if (aV < 0) t[k++] = '-';
    if (aComma && n < aCap - 1) aBuf[n++] = ',';
    while (k > 0 && n < aCap - 1) aBuf[n++] = t[--k];
    aBuf[n] = 0;
    return n;
}

int EqFormat(const EqConfig& aCfg, char* aBuf, int aCap)
{
    if (!aBuf || aCap <= 0) return 0;
    aBuf[0] = 0;
    int n = 0;
    n = PutInt(aBuf, n, aCap, aCfg.on ? 1 : 0, false);
    n = PutInt(aBuf, n, aCap, aCfg.preset, true);
    n = PutInt(aBuf, n, aCap, aCfg.bass ? 1 : 0, true);
    n = PutInt(aBuf, n, aCap, aCfg.wide, true);
    n = PutInt(aBuf, n, aCap, aCfg.loud ? 1 : 0, true);
    for (int i = 0; i < kEqBands; i++) n = PutInt(aBuf, n, aCap, aCfg.custom[i], true);
    return n;
}

// next integer field; false at the end or on junk
static bool NextInt(const char*& p, const char* e, int& aOut)
{
    if (p >= e) return false;
    bool neg = false;
    if (*p == '-') { neg = true; p++; }
    if (p >= e || *p < '0' || *p > '9') return false;
    long v = 0;
    while (p < e && *p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); if (v > 100000) v = 100000; p++; }
    if (p < e) { if (*p != ',') return false; p++; }
    aOut = (int)(neg ? -v : v);
    return true;
}

bool EqParse(const char* aText, int aLen, EqConfig& aCfg)
{
    EqDefaults(aCfg);
    if (!aText || aLen <= 0) return false;
    const char* p = aText;
    const char* e = aText + aLen;
    int v[5 + kEqBands];
    int n = 0;
    while (n < 5 + kEqBands && NextInt(p, e, v[n])) n++;
    if (n < 5) return false;
    aCfg.on = v[0] != 0;
    aCfg.preset = (v[1] >= 0 && v[1] < kPresetCount) ? v[1] : 0;
    aCfg.bass = v[2] != 0;
    aCfg.wide = v[3] < 0 ? 0 : (v[3] > 100 ? 100 : v[3]);
    aCfg.loud = v[4] != 0;
    for (int i = 0; i < kEqBands && 5 + i < n; i++) aCfg.custom[i] = EqClamp(v[5 + i], -2400, 2400);
    return true;
}

} // namespace yt
