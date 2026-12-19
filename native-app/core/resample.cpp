// Windowed-sinc resampler + TPDF dither: see resample.h.
#include "resample.h"
#include "ytstr.h"
#include <math.h>

namespace yt {

static const double kPi = 3.14159265358979323846;
static const int kTaps = 32;         // 16 before + 16 after the centre
static const int kHalf = 16;

static double Sinc(double x)
{
    if (x > -1e-9 && x < 1e-9) return 1.0;
    double px = kPi * x;
    return sin(px) / px;
}

static unsigned int Gcd(unsigned int a, unsigned int b)
{
    while (b) { unsigned int t = a % b; a = b; b = t; }
    return a;
}

struct Resampler::Impl {
    bool init;
    unsigned int inRate, outRate;
    int channels, inBits;
    unsigned int L, M;          // out/in = L/M
    bool bypass;
    double* coeff;              // L * kTaps
    double* buf;                // interleaved input, doubles in [-1,1)
    size_t bufCap;              // frames
    size_t bufHead;             // first live frame in buf
    size_t bufCount;            // live frames (absolute [bufStart, bufStart+bufCount))
    unsigned long long bufStart; // absolute input frame index of buf[bufHead]
    unsigned long long inTotal;  // input frames received
    unsigned long long outIndex; // next output frame number
    unsigned long long outTarget; // set at flush
    bool flushing;
    bool dither;
    unsigned int rng;

    Impl()
        : init(false), inRate(0), outRate(0), channels(0), inBits(0), L(1), M(1),
          bypass(true), coeff(0), buf(0), bufCap(0), bufHead(0), bufCount(0),
          bufStart(0), inTotal(0), outIndex(0), outTarget(0), flushing(false),
          dither(true), rng(0x9E3779B9U) {}
    ~Impl() { delete[] coeff; delete[] buf; }

    double NextUniform()
    {
        // xorshift32
        unsigned int x = rng;
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        rng = x ? x : 0x9E3779B9U;
        return (double)(rng >> 8) * (1.0 / 16777216.0);
    }

    short Quantize(double aSample)
    {
        double v = aSample * 32768.0;
        if (dither) {
            double d = (NextUniform() - 0.5) + (NextUniform() - 0.5);
            v += d + 0.5;
            double q = floor(v);
            if (q < -32768.0) q = -32768.0;
            if (q > 32767.0) q = 32767.0;
            return (short)q;
        }
        double q = floor(v + 0.5);
        if (q < -32768.0) q = -32768.0;
        if (q > 32767.0) q = 32767.0;
        return (short)q;
    }

    bool ReserveFrames(size_t aFrames)
    {
        if (aFrames <= bufCap) return true;
        size_t ncap = bufCap ? bufCap * 2 : 4096;
        while (ncap < aFrames) ncap *= 2;
        double* nb = new double[(size_t)channels * ncap];
        if (!nb) return false;
        if (buf && bufCount > 0) {
            for (size_t i = 0; i < bufCount * (size_t)channels; i++)
                nb[i] = buf[(bufHead * (size_t)channels) + i];
        }
        delete[] buf;
        buf = nb;
        bufHead = 0;
        bufCap = ncap;
        return true;
    }

    // absolute index -> sample; missing (before 0 / after received) = 0
    double Get(unsigned long long aAbs, int aCh) const
    {
        if (aAbs >= inTotal) return 0.0;
        if (aAbs < bufStart) return 0.0;
        size_t off = (size_t)(aAbs - bufStart) + bufHead;
        if (off >= bufCap) return 0.0;
        return buf[off * (size_t)channels + aCh];
    }

    void DropBefore(unsigned long long aMinAbs)
    {
        if (aMinAbs <= bufStart) return;
        size_t drop = (size_t)(aMinAbs - bufStart);
        if (drop > bufCount) drop = bufCount;
        bufStart += drop;
        bufHead += drop;
        bufCount -= drop;
        if (bufCount == 0) {
            bufHead = 0;
            bufStart = inTotal;
        } else if (bufHead > bufCap / 2) {
            // compact
            for (size_t i = 0; i < bufCount * (size_t)channels; i++)
                buf[i] = buf[(bufHead * (size_t)channels) + i];
            bufHead = 0;
        }
    }

    int Emit(const int* aIn, int aInFrames, short* aOut, int aOutCap, bool aFlush)
    {
        if (aOutCap < 0) return -1;
        if (aInFrames > 0) {
            if (!ReserveFrames(bufHead + bufCount + (size_t)aInFrames)) return -1;
            // append after the live frames (ReserveFrames may have compacted)
            size_t at = bufHead + bufCount;
            double scale = 1.0 / (double)(1LL << (inBits - 1));
            for (int i = 0; i < aInFrames; i++) {
                for (int c = 0; c < channels; c++) {
                    int raw = aIn[(size_t)i * channels + c];
                    buf[(at + (size_t)i) * (size_t)channels + c] = (double)raw * scale;
                }
            }
            bufCount += (size_t)aInFrames;
            inTotal += (unsigned long long)aInFrames;
            if (bypass) {
                // keep bufStart aligned with inTotal when starting
                if (bufCount == (size_t)aInFrames && bufStart != inTotal - aInFrames) {
                    // handled by general start: bufStart should be previous inTotal
                }
            }
        }
        if (aFlush) {
            if (!flushing) {
                flushing = true;
                outTarget = ((unsigned long long)inTotal * L + M - 1) / M;
            }
        }

        int produced = 0;
        while (produced < aOutCap) {
            if (flushing && outIndex >= outTarget) break;
            unsigned int p = 0;
            unsigned long long base = 0;
            if (bypass) {
                base = outIndex;
                if (!flushing && base >= inTotal) break;
            } else {
                unsigned long long num = outIndex * (unsigned long long)M;
                base = num / L;
                p = (unsigned int)(num % L);
                if (!flushing) {
                    // need base + kHalf available (future taps)
                    if (base + (unsigned long long)kHalf >= inTotal) break;
                }
            }
            short* outFrame = aOut + (size_t)produced * channels;
            for (int c = 0; c < channels; c++) {
                if (bypass) {
                    outFrame[c] = Quantize(Get(base, c));
                } else {
                    const double* cf = coeff + (size_t)p * kTaps;
                    double sum = 0.0;
                    for (int k = 0; k < kTaps; k++) {
                        long long j = (long long)k - (kHalf - 1); // -(H-1) .. H
                        long long idx = (long long)base + j;
                        if (idx >= 0 && (unsigned long long)idx < inTotal)
                            sum += cf[k] * Get((unsigned long long)idx, c);
                    }
                    outFrame[c] = Quantize(sum);
                }
            }
            outIndex++;
            produced++;
        }

        // drop frames no longer needed by the next output
        unsigned long long minAbs;
        if (bypass) {
            minAbs = outIndex;
        } else {
            unsigned long long num = outIndex * (unsigned long long)M;
            unsigned long long base = num / L;
            if (base + 1 > (unsigned long long)(kHalf - 1))
                minAbs = base - (unsigned long long)(kHalf - 1);
            else
                minAbs = 0;
        }
        if (minAbs > bufStart && bufStart < inTotal) DropBefore(minAbs);
        return produced;
    }
};

Resampler::Resampler() : iImpl(new Impl()) {}
Resampler::~Resampler() { delete iImpl; }

bool Resampler::Init(unsigned int aInRate, unsigned int aOutRate, int aChannels, int aInBits)
{
    Impl& r = *iImpl;
    if (aInRate == 0 || aOutRate == 0 || aChannels < 1 || aChannels > 8 ||
        (aInBits != 16 && aInBits != 20 && aInBits != 24 && aInBits != 32))
        return false;
    delete[] r.coeff; r.coeff = 0;
    delete[] r.buf; r.buf = 0;
    r.bufCap = r.bufHead = r.bufCount = 0;
    r.bufStart = r.inTotal = r.outIndex = r.outTarget = 0;
    r.flushing = false;
    r.init = true;
    r.inRate = aInRate;
    r.outRate = aOutRate;
    r.channels = aChannels;
    r.inBits = aInBits;
    unsigned int g = Gcd(aInRate, aOutRate);
    r.L = aOutRate / g;
    r.M = aInRate / g;
    r.bypass = (r.L == 1 && r.M == 1);
    if (r.bypass) return true;

    if (r.L > 16384) return false;   // protect table size on odd rates
    r.coeff = new double[(size_t)r.L * kTaps];
    if (!r.coeff) return false;
    double ratio = (double)r.L / (double)r.M;      // out/in
    double fc = 0.5 * (ratio < 1.0 ? ratio : 1.0) * 0.94;
    for (unsigned int p = 0; p < r.L; p++) {
        double frac = (double)p / (double)r.L;
        double* cf = r.coeff + (size_t)p * kTaps;
        double sum = 0.0;
        for (int k = 0; k < kTaps; k++) {
            double j = (double)(k - (kHalf - 1));
            double t = frac - j;
            double w = 0.0;
            if (t > -kHalf && t < kHalf) {
                double x = kPi * t / (double)kHalf;
                w = 0.42 + 0.5 * cos(x) + 0.08 * cos(2.0 * x);
            }
            double v = 2.0 * fc * Sinc(2.0 * fc * t) * w;
            cf[k] = v;
            sum += v;
        }
        if (sum > 1e-12) {
            for (int k = 0; k < kTaps; k++) cf[k] /= sum;   // exact DC gain
        }
    }
    return true;
}

void Resampler::Reset()
{
    Impl& r = *iImpl;
    delete[] r.buf; r.buf = 0;
    r.bufCap = r.bufHead = r.bufCount = 0;
    r.bufStart = r.inTotal = r.outIndex = r.outTarget = 0;
    r.flushing = false;
}

void Resampler::SetDither(bool aOn) { iImpl->dither = aOn; }
void Resampler::SetSeed(unsigned int aSeed) { iImpl->rng = aSeed ? aSeed : 0x9E3779B9U; }
int Resampler::Channels() const { return iImpl->channels; }
unsigned int Resampler::InRate() const { return iImpl->inRate; }
unsigned int Resampler::OutRate() const { return iImpl->outRate; }

int Resampler::OutputFrames(int aInFrames, unsigned int aInRate, unsigned int aOutRate)
{
    if (aInFrames <= 0 || aInRate == 0 || aOutRate == 0) return 0;
    unsigned int g = Gcd(aInRate, aOutRate);
    unsigned int L = aOutRate / g;
    unsigned int M = aInRate / g;
    return (int)(((unsigned long long)aInFrames * L + M - 1) / M);
}

int Resampler::Process(const int* aIn, int aInFrames, short* aOut, int aOutCap, bool aFlush)
{
    Impl& r = *iImpl;
    if (!r.init || aInFrames < 0 || !aOut || aOutCap < 0) return -1;
    if (aInFrames > 0 && !aIn) return -1;
    return r.Emit(aIn, aInFrames, aOut, aOutCap, aFlush);
}

}  // namespace yt
