// Host test for core/flac.cpp.
// 1) Generates synthetic 16-bit and 24-bit stereo PCM, encodes with ffmpeg to
//    FLAC, decodes with yt::FlacDecoder, checks bit-exact lossless output AND
//    that sample<<(32-bits) equals ffmpeg -f s32le output.
// 2) If the user's real FLAC library is present, decodes the first 2 s of a
//    16-bit, a 24-bit 44.1 kHz and a 24-bit 96 kHz file and compares against
//    ffmpeg -f s32le.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <unistd.h>

#include "../core/flac.h"

static int g_run = 0, g_fail = 0;
#define CHECK(c) do { g_run++; if (!(c)) { g_fail++; \
    std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_MSG(c, fmt, ...) do { g_run++; if (!(c)) { g_fail++; \
    std::fprintf(stderr, "FAIL %s:%d: %s: " fmt "\n", __FILE__, __LINE__, #c, __VA_ARGS__); } } while (0)

static bool HasFfmpeg()
{
    return std::system("ffmpeg -version >/dev/null 2>&1") == 0;
}

static bool WriteAll(const char* aPath, const unsigned char* aData, size_t aLen)
{
    FILE* f = std::fopen(aPath, "wb");
    if (!f) return false;
    bool ok = std::fwrite(aData, 1, aLen, f) == aLen;
    std::fclose(f);
    return ok;
}

static unsigned char* ReadAll(const char* aPath, size_t& aLen)
{
    aLen = 0;
    FILE* f = std::fopen(aPath, "rb");
    if (!f) return 0;
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (sz <= 0) { std::fclose(f); return 0; }
    unsigned char* p = new unsigned char[(size_t)sz];
    if (!p) { std::fclose(f); return 0; }
    aLen = std::fread(p, 1, (size_t)sz, f);
    std::fclose(f);
    return p;
}

// Deterministic pseudo-random sequence (xorshift32).
static unsigned int NextRnd(unsigned int& s)
{
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    return s;
}

static void FillTestPcm(int* aOut, int aFrames, int aRate, int aBits)
{
    unsigned int rng = 0x12345678u;
    double amp = aBits == 16 ? 32767.0 : 8388607.0;
    for (int i = 0; i < aFrames; i++) {
        double t = (double)i / (double)aRate;
        // mix of tones and noise, with low-level detail to exercise LPC/fixed/rice
        double s0 = 0.55 * std::sin(2.0 * 3.14159265358979323846 * 440.0 * t)
                  + 0.20 * std::sin(2.0 * 3.14159265358979323846 * 3170.0 * t)
                  + 0.10 * std::sin(2.0 * 3.14159265358979323846 * 12345.0 * t);
        double s1 = 0.45 * std::sin(2.0 * 3.14159265358979323846 * 554.0 * t + 0.7)
                  + 0.25 * std::sin(2.0 * 3.14159265358979323846 * 2100.0 * t);
        double n0 = ((double)(NextRnd(rng) & 0xFFFF) / 32768.0 - 1.0) * 0.08;
        double n1 = ((double)(NextRnd(rng) & 0xFFFF) / 32768.0 - 1.0) * 0.08;
        int v0 = (int)((s0 + n0) * amp);
        int v1 = (int)((s1 + n1) * amp);
        int lim = aBits == 16 ? 32767 : 8388607;
        if (v0 > lim) v0 = lim;
        if (v0 < -lim - 1) v0 = -lim - 1;
        if (v1 > lim) v1 = lim;
        if (v1 < -lim - 1) v1 = -lim - 1;
        aOut[i * 2] = v0;
        aOut[i * 2 + 1] = v1;
    }
}

static void WriteRawPcm(const char* aPath, const int* aSamples, int aFrames, int aBits)
{
    int ch = 2;
    int n = aFrames * ch;
    if (aBits == 16) {
        unsigned char* b = new unsigned char[(size_t)n * 2];
        for (int i = 0; i < n; i++) {
            unsigned int u = (unsigned int)aSamples[i];
            b[i * 2] = (unsigned char)(u & 0xFF);
            b[i * 2 + 1] = (unsigned char)((u >> 8) & 0xFF);
        }
        WriteAll(aPath, b, (size_t)n * 2);
        delete[] b;
    } else {
        unsigned char* b = new unsigned char[(size_t)n * 3];
        for (int i = 0; i < n; i++) {
            unsigned int u = (unsigned int)aSamples[i];
            b[i * 3] = (unsigned char)(u & 0xFF);
            b[i * 3 + 1] = (unsigned char)((u >> 8) & 0xFF);
            b[i * 3 + 2] = (unsigned char)((u >> 16) & 0xFF);
        }
        WriteAll(aPath, b, (size_t)n * 3);
        delete[] b;
    }
}

// Decodes the whole file, checks against expected samples (if aExpected != 0)
// and against `ffmpeg -f s32le` output.
static bool DecodeAndCompare(const char* aPath, int aBits, int aRate, int aFrames,
                             const int* aExpected, const char* aTag)
{
    size_t len = 0;
    unsigned char* data = ReadAll(aPath, len);
    if (!data) { std::fprintf(stderr, "%s: cannot read %s\n", aTag, aPath); return false; }
    yt::FlacMemoryInput mem(data, len);
    yt::FlacDecoder dec;
    if (!dec.Open(&mem)) {
        std::fprintf(stderr, "%s: Open failed: %s\n", aTag, dec.Error());
        delete[] data;
        return false;
    }
    const yt::FlacInfo& info = dec.Info();
    if (aRate > 0) CHECK_MSG(info.sampleRate == (unsigned int)aRate, "%u", info.sampleRate);
    CHECK_MSG(info.channels == 2, "%u", info.channels);
    CHECK_MSG(info.bitsPerSample == (unsigned int)aBits, "%u", info.bitsPerSample);

    int cRateMin = (int)info.sampleRate;
    int maxFrames = 65536;
    int* decoded = new int[(size_t)maxFrames * 2];
    int maxStore = aFrames > 0 ? aFrames : (int)(info.sampleRate * 2);
    if (maxStore < 1) maxStore = 1;
    int* all = new int[(size_t)maxStore * 2];
    for (int i = 0; i < maxStore * 2; i++) all[i] = 0;
    int total = 0;
    for (;;) {
        int n = dec.DecodeFrame(decoded);
        if (n < 0) {
            std::fprintf(stderr, "%s: decode failed at %d: %s\n", aTag, total, dec.Error());
            delete[] decoded; delete[] all; delete[] data;
            return false;
        }
        if (n == 0) break;
        for (int i = 0; i < n * 2 && total * 2 + i < maxStore * 2; i++)
            all[total * 2 + i] = decoded[i];
        total += n;
        if (aFrames == 0 && total >= maxStore) break;
    }
    delete[] decoded;
    delete[] data;
    if (aFrames > 0) {
        CHECK_MSG(total == aFrames, "%s total %d want %d", aTag, total, aFrames);
    }
    if (aExpected) {
        int bad = 0;
        int lim = total < aFrames ? total : aFrames;
        for (int i = 0; i < lim * 2; i++)
            if (all[i] != aExpected[i]) {
                if (bad < 3) std::fprintf(stderr, "%s: sample mismatch %d: got %d want %d\n",
                                          aTag, i, all[i], aExpected[i]);
                bad++;
            }
        CHECK_MSG(bad == 0, "%s: %d sample mismatches", aTag, bad);
    }

    // compare against ffmpeg -f s32le
    char cmd[1024];
    if (aFrames > 0 && aRate > 0)
        std::snprintf(cmd, sizeof(cmd), "ffmpeg -v error -i \"%s\" -f s32le - 2>/dev/null", aPath);
    else
        std::snprintf(cmd, sizeof(cmd), "ffmpeg -v error -i \"%s\" -t 2 -f s32le - 2>/dev/null", aPath);
    FILE* p = popen(cmd, "r");
    if (!p) { std::fprintf(stderr, "%s: popen ffmpeg failed\n", aTag); delete[] all; return false; }
    unsigned int shift = (unsigned int)(32 - aBits);
    int ffSamples = 0;
    int bad = 0;
    int cmpFramesWant = aFrames > 0 ? aFrames : (total < maxStore ? total : maxStore);
        int cmpLimit = cmpFramesWant * 2;
    for (;;) {
        unsigned char b[4];
        size_t got = std::fread(b, 1, 4, p);
        if (got != 4) break;
        if (ffSamples >= cmpLimit) break;
        unsigned int u = (unsigned int)b[0] | ((unsigned int)b[1] << 8) |
                         ((unsigned int)b[2] << 16) | ((unsigned int)b[3] << 24);
        int ffv = (int)u;
        unsigned int expU = (unsigned int)all[ffSamples] << shift;
        int expv = (int)expU;
        if (ffv != expv) {
            if (bad < 3) std::fprintf(stderr, "%s: ffmpeg mismatch %d: ff %d ours-shifted %d raw %d\n",
                                      aTag, ffSamples, ffv, expv, all[ffSamples]);
            bad++;
        }
        ffSamples++;
    }
    pclose(p);
    int cmpFrames = ffSamples / 2;
    CHECK_MSG(cmpFrames > 0, "%s: no ffmpeg output", aTag);
    CHECK_MSG(bad == 0, "%s: %d ffmpeg s32 mismatches", aTag, bad);
    if (aFrames == 0)
        CHECK_MSG(cmpFrames >= cRateMin, "%s: only %d frames compared", aTag, cmpFrames);
    delete[] all;
    return bad == 0;
}

static void SynthTest(int aBits, int aRate, int aLevel, const char* aTag)
{
    int frames = 8192;
    int* expected = new int[(size_t)frames * 2];
    FillTestPcm(expected, frames, aRate, aBits);
    char rawPath[512], flacPath[512];
    std::snprintf(rawPath, sizeof(rawPath), "/tmp/yt_flac_%s.raw", aTag);
    std::snprintf(flacPath, sizeof(flacPath), "/tmp/yt_flac_%s.flac", aTag);
    WriteRawPcm(rawPath, expected, frames, aBits);
    char cmd[2048];
    std::snprintf(cmd, sizeof(cmd),
        "ffmpeg -y -v error -f %s -ar %d -ac 2 -i \"%s\" -c:a flac -compression_level %d \"%s\" 2>/dev/null",
        aBits == 16 ? "s16le" : "s24le", aRate, rawPath, aLevel, flacPath);
    int rc = std::system(cmd);
    CHECK_MSG(rc == 0, "%s: ffmpeg encode failed", aTag);
    char label[128];
    std::snprintf(label, sizeof(label), "%s(enc%d)", aTag, aLevel);
    DecodeAndCompare(flacPath, aBits, aRate, frames, expected, label);
    std::remove(rawPath);
    std::remove(flacPath);
    delete[] expected;
}

// Vorbis comment parsing + seek-to-sample check on real files.
static void TagAndSeekTest(const char* aPath)
{
    if (access(aPath, R_OK) != 0) return;
    size_t len = 0;
    unsigned char* data = ReadAll(aPath, len);
    if (!data) return;
    yt::FlacMemoryInput mem(data, len);
    yt::Tags tags;
    yt::Vec<unsigned char> pic;
    bool ok = yt::FlacReadTags(&mem, tags, &pic);
    CHECK_MSG(ok, "%s: FlacReadTags failed", aPath);
    CHECK_MSG(!tags.title.empty() || !tags.artist.empty(), "%s: no vorbis tags found", aPath);
    CHECK_MSG(pic.size() >= 8, "%s: no picture bytes", aPath);
    if (pic.size() >= 4) {
        bool jpg = pic[0] == 0xFF && pic[1] == 0xD8, png = pic[0] == 0x89 && pic[1] == 'P';
        bool riff = pic[0] == 'R' && pic[1] == 'I' && pic[2] == 'F' && pic[3] == 'F';
        CHECK_MSG(jpg || png || riff, "%s: picture has unknown signature", aPath);
    }

    yt::FlacMemoryInput mem2(data, len);
    yt::FlacDecoder dec;
    if (!dec.Open(&mem2)) { delete[] data; return; }
    int ch = (int)dec.Info().channels;
    int block = (int)dec.Info().maxBlockSize ? (int)dec.Info().maxBlockSize : 4096;
    int* buf = new int[(size_t)block * ch];
    int* sk = new int[(size_t)4096 * 2];
    unsigned long long total = dec.Info().totalSamples;
    unsigned long long target = total / 2;
    if (target < 20000) target = 20000;
    // seek points: prefer a position mid-file; DecodeFrame from SeekSample
    if (!dec.SeekSample(target)) { CHECK_MSG(false, "%s: SeekSample failed", aPath); }
    int n1 = dec.DecodeFrame(buf);
    CHECK_MSG(n1 > 0, "%s: decode after seek failed", aPath);
    if (n1 > 0) {
        unsigned long long gotAt = dec.DecodedFrames() - (unsigned long long)n1;
        for (int i = 0; i < n1 * ch && i < 4096 * 2; i++) sk[i] = buf[i];
        // sequential decode from the start up to the same sample
        yt::FlacMemoryInput mem3(data, len);
        yt::FlacDecoder dec2;
        if (dec2.Open(&mem3)) {
            int n2 = 0, bad = 0;
            for (;;) {
                unsigned long long before = dec2.DecodedFrames();
                if (before == gotAt) { n2 = dec2.DecodeFrame(buf); break; }
                if (before > gotAt) { bad = 1; break; }
                int n = dec2.DecodeFrame(buf);
                if (n <= 0) { bad = 1; break; }
            }
            if (n2 != n1 || n2 <= 0) bad = 1;
            else {
                int cnt = n1 * ch;
                if (cnt > 4096 * 2) cnt = 4096 * 2;
                for (int i = 0; i < cnt; i++) if (sk[i] != buf[i]) bad++;
            }
            CHECK_MSG(bad == 0, "%s: seek sample mismatch (%d)", aPath, bad);
        }
    }
    delete[] buf;
    delete[] sk;
    delete[] data;
}

static void RealTest(const char* aPath, int aBits, const char* aTag)
{
    if (access(aPath, R_OK) != 0) {
        std::printf("test_flac: %s: %s missing, skipped\n", aTag, aPath);
        return;
    }
    std::printf("test_flac: %s: %s\n", aTag, aPath);
    DecodeAndCompare(aPath, aBits, 0, 0, 0, aTag);
}

int main()
{
    if (!HasFfmpeg()) {
        std::fprintf(stderr, "test_flac: ffmpeg not found (required for reference comparison)\n");
        return 1;
    }
    // synthetic lossless 16/24-bit, fixed and LPC encoders
    SynthTest(16, 44100, 5, "s16_44");
    SynthTest(24, 48000, 8, "s24_48");
    SynthTest(24, 48000, 0, "s24_48low");

    // optional real-library samples (16-bit and 24-bit, 44.1 and 96 kHz)
    RealTest("/home/manoja/Music/replay mix 2026/01 - Alone.flac", 16, "real16_44");
    RealTest("/home/manoja/Music/replay mix 2026/01 - Somewhere Only We Know.flac", 24, "real24_44");
    RealTest("/home/manoja/Music/replay mix 2026/01 - Pal Pal (Official Music Video) Prod. @AliSoomroMusic.flac",
             24, "real24_96");
    TagAndSeekTest("/home/manoja/Music/replay mix 2026/01 - Somewhere Only We Know.flac");

    std::printf("test_flac: %d checks, %d failed\n", g_run, g_fail);
    return g_fail ? 1 : 0;
}
