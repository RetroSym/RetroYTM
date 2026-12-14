// host tests for core/eq
#include "check.h"
#include "../core/eq.h"
using namespace yt;

int main()
{
    EqConfig c;
    EqDefaults(c);
    CHECK(!c.on);
    CHECK(EqPresetCount() >= 3);
    CHECK_EQ(EqPresetName(0), "Flat");
    CHECK_EQ(EqPresetName(EqCustomPreset()), "Custom");
    CHECK_EQ(EqPresetName(99), "");

    // levels of a preset
    int lv[kEqBands];
    c.preset = 1;                       // Bass booster
    EqLevels(c, lv);
    CHECK(lv[0] == 800 && lv[7] == 0);

    // editing a band switches to Custom and keeps the rest as it sounded
    EqSetBand(c, 7, 333, -1200, 1200);
    CHECK(c.preset == EqCustomPreset());
    EqLevels(c, lv);
    CHECK(lv[0] == 800);
    CHECK(lv[7] == 350);                // rounded to 50 mB
    EqSetBand(c, 0, 5000, -1200, 1200);
    CHECK(c.custom[0] == 1200);         // clamped
    EqSetBand(c, 9, 100, -1200, 1200);  // out of range: ignored
    CHECK(c.custom[0] == 1200);
    CHECK(EqClamp(-74, -1200, 1200) == -50);
    CHECK(EqClamp(-76, -1200, 1200) == -100);
    CHECK(EqClamp(300, 0, 0) == 300);   // no limits known

    // mapping: same frequencies = same levels
    int flat[kEqBands] = { 100, 200, 300, 400, 500, 600, 700, 800 };
    int out[kEqMaxPhoneBands];
    EqMap(flat, kEqBands, kEqHz, -1200, 1200, out);
    for (int i = 0; i < kEqBands; i++) CHECK(out[i] == flat[i]);
    // a 5-band phone (S60 style centres)
    int hz5[5] = { 63, 250, 1000, 4000, 16000 };
    EqMap(flat, 5, hz5, -1200, 1200, out);
    CHECK(out[1] == 300 && out[2] == 500 && out[3] == 700);
    CHECK(out[0] > 100 && out[0] < 200);   // between 60 and 125 Hz
    CHECK(out[4] == 800);                  // above 12k: last band
    // below the first band and clamping
    int big[kEqBands] = { 2000, 0, 0, 0, 0, 0, 0, -2000 };
    int hz2[2] = { 20, 20000 };
    EqMap(big, 2, hz2, -1000, 1000, out);
    CHECK(out[0] == 1000 && out[1] == -1000);

    // settings text round trip
    EqConfig a;
    EqDefaults(a);
    a.on = true; a.preset = EqCustomPreset(); a.bass = true; a.wide = 40; a.loud = true;
    for (int i = 0; i < kEqBands; i++) a.custom[i] = (i - 3) * 150;
    char buf[128];
    int n = EqFormat(a, buf, sizeof(buf));
    CHECK_EQ(buf, "1,8,1,40,1,-450,-300,-150,0,150,300,450,600");
    EqConfig b;
    CHECK(EqParse(buf, n, b));
    CHECK(b.on && b.preset == a.preset && b.bass && b.wide == 40 && b.loud);
    for (int i = 0; i < kEqBands; i++) CHECK(b.custom[i] == a.custom[i]);
    // short / bad text
    CHECK(EqParse("1,3,0,250,0", 11, b));
    CHECK(b.on && b.preset == 3 && b.wide == 100 && b.custom[0] == 0);
    CHECK(!EqParse("x", 1, b));
    CHECK(!b.on);
    CHECK(!EqParse("1,2", 3, b));
    CHECK(EqParse("0,77,0,0,0", 10, b));
    CHECK(b.preset == 0);
    // small buffer never overflows
    char tiny[6];
    EqFormat(a, tiny, sizeof(tiny));
    CHECK(tiny[5] == 0);
    TEST_DONE("eq");
}
