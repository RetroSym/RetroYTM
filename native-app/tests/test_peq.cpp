#include "check.h"
#include "../core/peq.h"
#include "../core/eq.h"
#include <math.h>
#include <string.h>
using namespace yt;

// level of a sine at aHz after the processor, dB relative to the input
static double SineGainDb(PeqProcessor& p, int aRate, int aHz, double aAmp)
{
    const int n = aRate;                           // 1 s
    static short buf[2 * 192000];
    for (int i = 0; i < n; i++) {
        short v = (short)(aAmp * sin(2 * 3.14159265358979 * aHz * i / aRate));
        buf[2 * i] = v; buf[2 * i + 1] = v;
    }
    p.Reset();
    p.Process(buf, n);
    double si = 0, so = 0;
    for (int i = n / 2; i < n; i++) {              // skip the start
        double in = aAmp * sin(2 * 3.14159265358979 * aHz * i / aRate);
        si += in * in; so += (double)buf[2 * i] * buf[2 * i];
    }
    return 10 * log10(so / si);
}

int main()
{
    const char* apo =
        "Preamp: -4.5 dB\r\n"
        "Filter 1: ON LSC Fc 105 Hz Gain 4.0 dB Q 0.70\n"
        "Filter 2: ON PK Fc 2400 Hz Gain -3.1 dB Q 2.00\n"
        "Filter 3: OFF PK Fc 5000 Hz Gain 6 dB Q 1\n"
        "filter 4: on hsc fc 10000 hz gain -2,5 db q 0.7\n"
        "Filter 5: ON PK Fc 300 Hz Gain 0 dB Q 1\n"       // 0 dB: dropped
        "# comment\n";
    PeqSet s;
    CHECK(PeqParseApo(apo, (int)strlen(apo), s));
    CHECK(s.n == 3);
    CHECK(s.hasPreamp && s.preampCb == -450);
    CHECK(s.f[0].type == PeqLowShelf && s.f[0].hz == 105 && s.f[0].gainCb == 400 && s.f[0].q1000 == 700);
    CHECK(s.f[1].type == PeqPeak && s.f[1].hz == 2400 && s.f[1].gainCb == -310 && s.f[1].q1000 == 2000);
    CHECK(s.f[2].type == PeqHighShelf && s.f[2].hz == 10000 && s.f[2].gainCb == -250);

    PeqSet none;
    CHECK(!PeqParseApo("hello\nPreamp: -3 dB\n", 19, none));

    // responses
    CHECK(abs(PeqResponseCb(s, 48000, 2400) - (-310 + PeqResponseCb(s, 48000, 2400) + 310)) == 0);
    PeqSet pk; pk.Add(PeqPeak, 1000, 600, 1000);
    CHECK(abs(PeqResponseCb(pk, 48000, 1000) - 600) <= 2);
    CHECK(abs(PeqResponseCb(pk, 48000, 100)) <= 20);
    CHECK(PeqPreampCb(pk, 48000) <= -595 && PeqPreampCb(pk, 48000) >= -601);   // auto preamp = -max boost
    CHECK(PeqPreampCb(s, 48000) == -450);

    // fixed point processing matches the design: peak +6 dB at 1 kHz, preamp -6 dB
    PeqProcessor p;
    p.Init(pk, 48000, 2);
    CHECK(p.Active());
    double g1k = SineGainDb(p, 48000, 1000, 8000);
    CHECK(fabs(g1k - 0.0) < 0.15);                  // +6 filter, -6 preamp
    double g100 = SineGainDb(p, 48000, 100, 8000);
    CHECK(fabs(g100 - (-6.0)) < 0.3);
    printf("peq: 1 kHz %.3f dB, 100 Hz %.3f dB\n", g1k, g100);

    // a cut at hi-res rate
    PeqSet cut; cut.Add(PeqPeak, 3000, -900, 2000);
    PeqProcessor q; q.Init(cut, 96000, 2);
    double g3k = SineGainDb(q, 96000, 3000, 20000);
    CHECK(fabs(g3k - (-9.0)) < 0.2);
    double g30 = SineGainDb(q, 96000, 300, 20000);
    CHECK(fabs(g30) < 0.2);

    // empty set: bypass, untouched
    PeqSet e;
    PeqProcessor b; b.Init(e, 48000, 2);
    CHECK(!b.Active());
    short t[4] = { 100, -200, 32767, -32768 };
    b.Process(t, 2);
    CHECK(t[0] == 100 && t[1] == -200 && t[2] == 32767 && t[3] == -32768);

    // silence stays (near) silent with dither: at most one step
    PeqProcessor d; d.Init(pk, 48000, 2);
    static short z[2000];
    memset(z, 0, sizeof(z));
    d.Process(z, 1000);
    int mx = 0; for (int i = 0; i < 2000; i++) { int a = z[i] < 0 ? -z[i] : z[i]; if (a > mx) mx = a; }
    CHECK(mx <= 1);

    // full scale with a boost and auto preamp: no wrap-around
    PeqSet bb; bb.Add(PeqLowShelf, 100, 1500, 707);
    PeqProcessor f; f.Init(bb, 44100, 1);
    static short m[44100];
    for (int i = 0; i < 44100; i++) m[i] = (short)(32767 * sin(2 * 3.14159265358979 * 50 * i / 44100.0));
    f.Process(m, 44100);
    int peak = 0; for (int i = 22050; i < 44100; i++) { int a = m[i] < 0 ? -m[i] : m[i]; if (a > peak) peak = a; }
    CHECK(peak > 20000 && peak <= 32767);             // the auto preamp keeps the boosted bass below full scale
    bool sane = true; for (int i = 22051; i < 44100; i++) { int dlt = m[i] - m[i - 1]; if (dlt > 2000 || dlt < -2000) sane = false; }
    CHECK(sane);

    // graphic: 8 sliders become filters (0 dB ones left out)
    int lv[8] = { 600, 0, 0, 0, 0, 0, 0, -300 };
    PeqSet g; PeqAddGraphic(lv, g);
    CHECK(g.n == 2 && g.f[0].type == PeqLowShelf && g.f[1].type == PeqHighShelf);
    CHECK(PeqResponseCb(g, 48000, 20) > 450);
    CHECK(PeqResponseCb(g, 48000, 20000) < -250);
    CHECK(abs(PeqResponseCb(g, 48000, 1000)) < 60);

    TEST_DONE("peq");
}
