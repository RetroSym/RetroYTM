#include "check.h"
#include "../core/karaoke.h"
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
using namespace yt;

static short buf[2 * 44100];

// centre: a tone in both channels; side: another tone, opposite in the channels
static void Make(double aCentreHz, double aCentreAmp, double aSideHz, double aSideAmp, int aStart)
{
    for (int i = 0; i < 44100; i++) {
        double t = (double)(i + aStart) / 44100.0;
        double c = aCentreAmp * sin(2 * 3.14159265 * aCentreHz * t);
        double s = aSideAmp * sin(2 * 3.14159265 * aSideHz * t);
        buf[2 * i] = (short)(c + s);
        buf[2 * i + 1] = (short)(c - s);
    }
}

// energy of the mid / side of the last half second
static double Mid() { double e = 0; for (int i = 22050; i < 44100; i++) { double m = (buf[2*i] + buf[2*i+1]) / 2.0; e += m * m; } return e; }
static double Side() { double e = 0; for (int i = 22050; i < 44100; i++) { double s = (buf[2*i] - buf[2*i+1]) / 2.0; e += s * s; } return e; }

int main()
{
    VocalCut v;
    v.Init(44100);
    v.SetAmount(100);
    // a "voice" at 1 kHz in the centre, a "guitar" at 700 Hz on the sides
    Make(1000, 8000, 700, 3000, 0);
    double mid0 = Mid(), side0 = Side();
    v.Process(buf, 44100);
    CHECK(!v.Mono());
    double mid1 = Mid(), side1 = Side();
    CHECK(mid1 < mid0 / 100);                  // the centred 1 kHz: down by more than 20 dB
    CHECK(fabs(side1 - side0) < side0 * 0.01); // the sides: as they were

    // bass in the centre stays (60 Hz), and the highs (9 kHz)
    VocalCut b; b.Init(44100); b.SetAmount(100);
    Make(60, 8000, 700, 3000, 0);
    double m60 = Mid();
    b.Process(buf, 44100);
    CHECK(Mid() > m60 * 0.7);
    VocalCut h; h.Init(44100); h.SetAmount(100);
    Make(9000, 8000, 700, 3000, 0);
    double m9k = Mid();
    h.Process(buf, 44100);
    CHECK(Mid() > m9k * 0.6);

    // half the amount: about half the voice's amplitude (a quarter of its energy)
    VocalCut q; q.Init(44100); q.SetAmount(50);
    Make(1000, 8000, 700, 3000, 0);
    q.Process(buf, 44100);
    double mh = Mid();
    CHECK(mh > mid0 * 0.15 && mh < mid0 * 0.4);

    // a mono song: untouched after the first half second
    VocalCut mo; mo.Init(44100); mo.SetAmount(100);
    Make(1000, 8000, 700, 0, 0);
    mo.Process(buf, 44100);                    // learns it is mono
    CHECK(mo.Mono());
    Make(1000, 8000, 700, 0, 44100);
    mo.Process(buf, 8000);                     // (the cut fades out over ~0.1 s)
    Make(1000, 8000, 700, 0, 88200);
    short copy[2 * 1000];
    memcpy(copy, buf, sizeof copy);
    mo.Process(buf, 1000);
    bool same = true;
    for (int i = 0; i < 2000; i++) if (abs(copy[i] - buf[i]) > 0) same = false;
    CHECK(same);

    // off: untouched
    VocalCut off; off.Init(44100);
    Make(1000, 8000, 700, 3000, 0);
    memcpy(copy, buf, sizeof copy);
    off.Process(buf, 1000);
    same = true;
    for (int i = 0; i < 2000; i++) if (copy[i] != buf[i]) same = false;
    CHECK(same);

    // loud input does not wrap
    VocalCut cl; cl.Init(44100); cl.SetAmount(100);
    Make(1000, 20000, 700, 12000, 0);
    cl.Process(buf, 44100);
    bool ok = true;
    for (int i = 1; i < 88200; i++) if (abs(buf[i] - buf[i - 2 < 0 ? 0 : i - 2]) > 30000) ok = false;
    CHECK(ok);
    TEST_DONE("karaoke");
}
