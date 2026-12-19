#include "check.h"
#include "../core/omtp.h"
using namespace yt;

int main()
{
    short a[2048], b[2048];
    for (int i = 0; i < 1024; i++) { a[2*i] = (short)(i * 31 - 15000); a[2*i+1] = (short)(12000 - i * 25); }
    for (int i = 0; i < 2048; i++) b[i] = a[i];

    OmtpFix f;
    f.Process(b, 1024, false);                  // OFF: untouched
    CHECK(memcmp(a, b, sizeof(a)) == 0);

    short c[2048]; for (int i = 0; i < 2048; i++) c[i] = a[i];
    f.Process(c, 1024, true);                   // ON: ramp then R inverted, L untouched
    int lok = 1, steady = 1;
    for (int i = 0; i < 1024; i++) {
        if (c[2*i] != a[2*i]) lok = 0;
        if (i > OmtpFix::kRamp && c[2*i+1] != -a[2*i+1]) steady = 0;
    }
    CHECK(lok);
    CHECK(steady);
    CHECK(f.Phase() == OmtpFix::kRamp);

    int maxstep = 0;                            // no click: R change per frame is bounded by the input
    short k[2048]; for (int i = 0; i < 1024; i++) { k[2*i] = 0; k[2*i+1] = 10000; }
    OmtpFix g; g.Process(k, 1024, true);
    for (int i = 1; i < 1024; i++) { int d = k[2*i+1] - k[2*i-1]; if (d < 0) d = -d; if (d > maxstep) maxstep = d; }
    CHECK(maxstep <= 2 * 10000 / OmtpFix::kRamp + 2);

    short m[8]; for (int i = 0; i < 8; i++) m[i] = -32768;
    OmtpFix h; for (int i = 0; i < 4; i++) h.Process(m, 1, true);
    h.Process(m, 0, true);
    short e[4] = { 0, -32768, 0, -32768 };      // full inversion of -32768 must clamp, not wrap
    OmtpFix z; z.Process(e, 0, true);
    for (int i = 0; i < OmtpFix::kRamp; i++) { short t[2] = { 0, -32768 }; z.Process(t, 1, true); }
    short last[2] = { 0, -32768 }; z.Process(last, 1, true);
    CHECK(last[1] == 32767);

    short off[2048]; for (int i = 0; i < 2048; i++) off[i] = a[i];
    f.Process(off, 1024, false);                // back OFF: returns to exactly normal
    CHECK(f.Phase() == 0);
    CHECK(off[2046] == a[2046] && off[2047] == a[2047]);

    printf("omtp: %d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
