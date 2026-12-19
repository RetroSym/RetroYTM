// Host tests for core/resample.cpp: rational rates, 24->16 dither, chunking.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>

#include "check.h"
#include "../core/resample.h"

using namespace yt;

#define CHECK_EQ_INT(a, b) do { g_n++; if ((a) != (b)) { g_fail++; \
    std::fprintf(stderr, "FAIL %s:%d: %s (%d) != %s (%d)\n", __FILE__, __LINE__, #a, (int)(a), #b, (int)(b)); } } while (0)
#define CHECK_MSG_INT(a, b) do { g_n++; if ((a) != (b)) { g_fail++; \
    std::fprintf(stderr, "FAIL %s:%d: %s = %d, want %s = %d\n", __FILE__, __LINE__, #a, (int)(a), #b, (int)(b)); } } while (0)
#define CHECK_MSG_DBL(cond, fmt, ...) do { g_n++; if (!(cond)) { g_fail++; \
    std::fprintf(stderr, "FAIL %s:%d: %s: " fmt "\n", __FILE__, __LINE__, #cond, __VA_ARGS__); } } while (0)

static bool CmpSq(double a, double b)
{
    if (b <= 1e-9) return std::fabs(a) < 1.0;
    return std::fabs(a - b) <= b * 0.02;
}

static const double kPi = 3.14159265358979323846;

static int32_t SinSample(double aAmp, double aHz, int aN, int aRate, int aBits)
{
    double v = aAmp * std::sin(2.0 * kPi * aHz * (double)aN / (double)aRate);
    double full = (double)(1LL << (aBits - 1));
    double x = v * full;
    if (x > full - 1) x = full - 1;
    if (x < -full) x = -full;
    return (int32_t)x;
}

// One-shot resample of a mono buffer with dither optional; returns frames.
static int ResampleMono(Resampler& r, const int32_t* in, int inFrames,
                        short* out, int outCap, bool flush)
{
    return r.Process(in, inFrames, out, outCap, flush);
}

static void CheckSine(const char* tag, unsigned inRate, unsigned outRate, int bits, double hz)
{
    int inFrames = (int)(inRate / 10);         // 0.1 s
    int32_t* in = new int32_t[inFrames];
    for (int i = 0; i < inFrames; i++) in[i] = SinSample(0.5, hz, i, (int)inRate, bits);
    int expect = Resampler::OutputFrames(inFrames, inRate, outRate);
    int cap = expect + 16;
    short* out = new short[cap];
    Resampler r;
    CHECK(r.Init(inRate, outRate, 1, bits));
    r.SetDither(false);
    int n = ResampleMono(r, in, inFrames, out, cap, true);
    CHECK_MSG_INT(n, expect);
    if (n > 0) {
        // steady state after the initial filter transient
        double sumSq = 0.0, sumIdealSq = 0.0, maxErr = 0.0;
        int start = 64;
        int end = n - 32;   // skip the flush tail (zero-padded future samples)
        int cnt = 0;
        double amp = 0.5 * 32768.0;
        for (int i = start; i < end; i++) {
            double ideal = amp * std::sin(2.0 * kPi * hz * (double)i / (double)outRate);
            double e = (double)out[i] - ideal;
            if (std::fabs(e) > maxErr) maxErr = std::fabs(e);
            sumSq += (double)out[i] * (double)out[i];
            sumIdealSq += ideal * ideal;
            cnt++;
        }
        double rms = std::sqrt(sumSq / (cnt > 0 ? cnt : 1));
        double idealRms = std::sqrt(sumIdealSq / (cnt > 0 ? cnt : 1));
        CHECK_MSG_INT(CmpSq(rms, idealRms) ? 1 : 0, 1);
        if (!CmpSq(rms, idealRms))
            std::fprintf(stderr, "  %s: RMS %f vs ideal %f, maxErr %f\n", tag, rms, idealRms, maxErr);
        CHECK_MSG_DBL(maxErr < 40.0, "maxErr %f", maxErr);
    }
    delete[] in;
    delete[] out;
}

int main()
{
    // same-rate bypass: 16-bit identity, dither off
    {
        Resampler r;
        CHECK(r.Init(48000, 48000, 1, 16));
        r.SetDither(false);
        int32_t in[8] = { -32768, -12345, -1, 0, 1, 1000, 32766, 32767 };
        short out[8];
        int n = r.Process(in, 8, out, 8, true);
        CHECK(n == 8);
        for (int i = 0; i < n; i++) CHECK_EQ_INT(out[i], in[i]);
    }

    // same-rate 24->16 bypass: exact rounding without dither
    {
        Resampler r;
        CHECK(r.Init(44100, 44100, 2, 24));
        r.SetDither(false);
        // 24-bit values / 256 -> 16-bit
        int32_t in[8] = { -8388608, -8388608, 0, 0, 256 * 1234, 256 * -1234, 8388607, 8388607 };
        short out[8];
        int n = r.Process(in, 4, out, 4, true);
        CHECK(n == 4);
        CHECK(out[0] == -32768 && out[1] == -32768);
        CHECK(out[2] == 0 && out[3] == 0);
        CHECK(out[4] == 1234 && out[5] == -1234);
        CHECK(out[6] == 32767 && out[7] == 32767);
    }

    // 24-bit -> 16-bit TPDF dither: mean, range, determinism, zero-signal variance
    {
        Resampler r;
        CHECK(r.Init(48000, 48000, 1, 24));
        r.SetDither(true);
        r.SetSeed(12345);
        const int N = 20000;
        int32_t* in = new int32_t[N];
        short* out = new short[N];
        int32_t raw = 0x123456;          // 4660.3359375 in 16-bit LSBs
        double target = (double)raw / 256.0;
        for (int i = 0; i < N; i++) in[i] = raw;
        int n = r.Process(in, N, out, N, true);
        CHECK(n == N);
        double sum = 0.0;
        int minv = 99999, maxv = -99999;
        for (int i = 0; i < n; i++) {
            sum += out[i];
            if (out[i] < minv) minv = out[i];
            if (out[i] > maxv) maxv = out[i];
        }
        double mean = sum / n;
        CHECK_MSG_DBL(std::fabs(mean - target) < 0.05, "mean %f target %f", mean, target);
        CHECK(minv >= 4659 && maxv <= 4661);

        // deterministic with the same seed
        Resampler r2;
        CHECK(r2.Init(48000, 48000, 1, 24));
        r2.SetSeed(12345);
        short* out2 = new short[N];
        n = r2.Process(in, N, out2, N, true);
        CHECK(n == N);
        int diff = 0;
        for (int i = 0; i < N; i++) if (out[i] != out2[i]) diff++;
        CHECK(diff == 0);
        delete[] out2;

        // zero input: dither noise should be -1/0/+1 with variance ~0.25
        for (int i = 0; i < N; i++) in[i] = 0;
        Resampler r3;
        CHECK(r3.Init(48000, 48000, 1, 24));
        r3.SetSeed(777);
        n = r3.Process(in, N, out, N, true);
        CHECK(n == N);
        double s2 = 0.0;
        int nz = 0;
        for (int i = 0; i < N; i++) {
            s2 += (double)out[i] * (double)out[i];
            if (out[i] != 0) nz++;
            CHECK(out[i] >= -1 && out[i] <= 1);
        }
        double var = s2 / n;
        CHECK_MSG_DBL(std::fabs(var - 0.25) < 0.04, "var %f", var);
        CHECK(nz > 0);
        delete[] in;
        delete[] out;
    }

    // 96k -> 48k, 192k -> 48k, 44.1k -> 48k sine fidelity
    CheckSine("96->48", 96000, 48000, 24, 1000.0);
    CheckSine("192->48", 192000, 48000, 24, 1000.0);
    CheckSine("44.1->48", 44100, 48000, 16, 1000.0);
    CheckSine("88.2->44.1", 88200, 44100, 24, 1000.0);

    // anti-alias: 30 kHz tone at 96k must be removed when downsampling to 48k
    {
        const int inFrames = 9600;
        int32_t* in = new int32_t[inFrames];
        for (int i = 0; i < inFrames; i++) in[i] = SinSample(0.5, 30000.0, i, 96000, 24);
        int expect = Resampler::OutputFrames(inFrames, 96000, 48000);
        short* out = new short[expect + 16];
        Resampler r;
        CHECK(r.Init(96000, 48000, 1, 24));
        r.SetDither(false);
        int n = r.Process(in, inFrames, out, expect + 16, true);
        CHECK(n == expect);
        double s2 = 0.0;
        int cnt = 0;
        for (int i = 64; i < n - 32; i++) { s2 += (double)out[i] * (double)out[i]; cnt++; }
        double rms = std::sqrt(s2 / (cnt > 0 ? cnt : 1));
        CHECK_MSG_DBL(rms < 25.0, "alias RMS %f", rms);
        delete[] in;
        delete[] out;
    }

    // chunked feed with small output capacity matches one-shot output exactly
    {
        const int inFrames = 9600;
        const int ch = 2;
        int32_t* in = new int32_t[inFrames * ch];
        for (int i = 0; i < inFrames; i++) {
            in[i * 2] = SinSample(0.4, 330.0, i, 96000, 24);
            in[i * 2 + 1] = SinSample(0.3, 1234.0, i, 96000, 24);
        }
        int oneShots = Resampler::OutputFrames(inFrames, 96000, 48000);
        short* a = new short[(oneShots + 16) * ch];
        Resampler r1;
        CHECK(r1.Init(96000, 48000, ch, 24));
        r1.SetSeed(999);
        int na = r1.Process(in, inFrames, a, oneShots + 16, true);
        CHECK(na == oneShots);

        short* b = new short[(oneShots + 16) * ch];
        int nb = 0;
        Resampler r2;
        CHECK(r2.Init(96000, 48000, ch, 24));
        r2.SetSeed(999);
        int pos = 0;
        while (pos < inFrames) {
            int inChunk = inFrames - pos;
            if (inChunk > 97) inChunk = 97;
            short tmp[77 * 2];
            int got;
            int pending = inChunk;
            do {
                got = r2.Process(in + pos * ch, pending, tmp, 77, false);
                pending = 0;   // input is consumed on the first call
                if (got < 0) { CHECK(false); break; }
                for (int i = 0; i < got * ch && nb < oneShots + 16; i++) b[nb * ch + i] = tmp[i];
                nb += got;
            } while (got == 77);
            pos += inChunk;
        }
        // flush
        for (;;) {
            short tmp[77 * 2];
            int got = r2.Process(0, 0, tmp, 77, true);
            if (got < 0) { CHECK(false); break; }
            if (got == 0) break;
            for (int i = 0; i < got * ch && nb < oneShots + 16; i++) b[nb * ch + i] = tmp[i];
            nb += got;
        }
        CHECK_EQ_INT(nb, na);
        int diff = 0;
        for (int i = 0; i < na * ch; i++) if (a[i] != b[i]) diff++;
        CHECK_MSG_INT(diff, 0);
        delete[] in;
        delete[] a;
        delete[] b;
    }

    // OutputFrames ceil checks
    CHECK_EQ_INT(Resampler::OutputFrames(2, 96000, 48000), 1);
    CHECK_EQ_INT(Resampler::OutputFrames(3, 96000, 48000), 2);
    CHECK_EQ_INT(Resampler::OutputFrames(44100, 44100, 48000), 48000);
    CHECK_EQ_INT(Resampler::OutputFrames(19200, 192000, 48000), 4800);

    TEST_DONE("resample");
}
