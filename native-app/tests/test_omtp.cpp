#include "check.h"
#include <math.h>
#include <stdlib.h>
#include "../core/omtp.h"
using namespace yt;

static double Rms(const short* a, int n, int off) { double s = 0; for (int i = 0; i < n; i++) { double v = a[2*i + off]; s += v * v; } return sqrt(s / n); }

// RMS gain of the left output for a stereo sine of aHz at amplitude aAmp (same signal on both channels)
static double GainAt(int aHz, int aAmp, double* aSumErr)
{
    const int N = 44100;
    short* b = new short[2 * N];
    for (int i = 0; i < N; i++) { short v = (short)(aAmp * sin(2 * 3.14159265358979 * aHz * i / 44100.0)); b[2*i] = b[2*i+1] = v; }
    OmtpFix f; f.SetRate(44100); f.Process(b, N, true);
    const int S = 12000;                         // past the ramp and the filter start-up
    double in = aAmp / sqrt(2.0), out = Rms(b + 2 * S, N - S, 0);
    long e = 0; for (int i = S; i < N; i++) { long d = (long)b[2*i] + b[2*i+1]; if (d < 0) d = -d; if (d > e) e = d; }
    if (aSumErr) *aSumErr = (double)e;
    delete[] b;
    return 20 * log10(out / in);
}

int main()
{
    short a[2048], b[2048];
    for (int i = 0; i < 1024; i++) { a[2*i] = (short)(i * 31 - 15000); a[2*i+1] = (short)(12000 - i * 25); }
    for (int i = 0; i < 2048; i++) b[i] = a[i];

    OmtpFix f;
    f.Process(b, 1024, false);                  // OFF: untouched
    CHECK(memcmp(a, b, sizeof(a)) == 0);

    double err = 0;
    double g1k = GainAt(1000, 8000, &err);      // ON: about +3 dB make-up at 1 kHz
    CHECK(g1k > 2.0 && g1k < 4.0);
    CHECK(err <= 1);                            // equal channels: R out = -L out, so the series loop sees L + R
    double g60 = GainAt(60, 8000, 0);           // low shelf: more body than at 1 kHz
    CHECK(g60 - g1k > 2.5 && g60 - g1k < 5.0);
    double g8k = GainAt(8000, 8000, 0);
    CHECK(g8k > 2.0 && g8k < 4.0);

    short* loud = new short[2 * 8000];          // loud input never wraps: output stays inside 16 bits
    for (int i = 0; i < 8000; i++) { loud[2*i] = (short)(32767 * sin(i * 0.05)); loud[2*i+1] = (short)(-32768 * (i % 2 ? 1 : -1)); }
    OmtpFix h; h.Process(loud, 8000, true);
    int ok = 1; for (int i = 0; i < 16000; i++) if (loud[i] > 32767 || loud[i] < -32768) ok = 0;
    CHECK(ok);
    delete[] loud;

    short* k = new short[2 * 4096];             // no click when switching on or off
    for (int i = 0; i < 4096; i++) { k[2*i] = k[2*i+1] = (short)(6000 * sin(i * 0.04)); }
    OmtpFix g; g.Process(k, 2048, true); g.Process(k + 4096, 2048, false);
    int step = 0; for (int i = 1; i < 4096; i++) { int d = k[2*i] - k[2*i-2]; if (d < 0) d = -d; if (d > step) step = d; }
    CHECK(step < 1500);
    delete[] k;

    short off[2048]; for (int i = 0; i < 2048; i++) off[i] = a[i];
    for (int r = 0; r < 4; r++) f.Process(off, 1024, false);   // back OFF: ramps out, then untouched
    CHECK(f.Phase() == 0);

    printf("omtp: gain 1k %.2f dB, 60 Hz %.2f dB, 8k %.2f dB; %d checks, %d failed\n", g1k, g60, g8k, g_n, g_fail);
    return g_fail != 0;
}
