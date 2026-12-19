// Host test for core/mp3dec: encodes a few seconds of a library FLAC to MP3 with ffmpeg,
// decodes it, compares with ffmpeg's own decode (alignment search) and checks seeking.
// Skipped (passes) when ffmpeg or the source file is missing.
#include "check.h"
#include <stdlib.h>
#include <vector>
#include "../core/mp3dec.h"
using namespace yt;

static std::vector<unsigned char> Slurp(const char* p)
{
    std::vector<unsigned char> v; FILE* f = fopen(p, "rb"); if (!f) return v;
    unsigned char b[65536]; size_t n;
    while ((n = fread(b, 1, sizeof(b), f)) > 0) v.insert(v.end(), b, b + n);
    fclose(f); return v;
}

static void RunOne(const char* aName, const char* aEncArgs, int ch, int aTol)
{
    const char* src = "/home/manoja/Music/replay mix 2026/01 - Alone.flac";
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "ffmpeg -v quiet -y -t 6 -i \"%s\" -vn %s /tmp/yt_t.mp3 </dev/null", src, aEncArgs);
    if (system(cmd) != 0) { printf("mp3dec %s: skipped (no ffmpeg or source)\n", aName); return; }
    system("ffmpeg -v quiet -y -i /tmp/yt_t.mp3 -f s16le -acodec pcm_s16le /tmp/yt_t.raw </dev/null");
    std::vector<unsigned char> mp3 = Slurp("/tmp/yt_t.mp3"), raw = Slurp("/tmp/yt_t.raw");
    if (mp3.empty() || raw.empty()) { printf("mp3dec %s: skipped\n", aName); return; }

    FlacMemoryInput in(&mp3[0], mp3.size());
    Mp3Decoder dec;
    CHECK(dec.Open(&in));
    const FlacInfo& inf = dec.Info();
    CHECK(inf.sampleRate == 44100);
    CHECK((int)inf.channels == ch);
    CHECK(inf.totalSamples > 6u * 44100 - 4000 && inf.totalSamples < 6u * 44100 + 4000);

    std::vector<short> ours; int ints[1152 * 2];
    const size_t C = (size_t)ch;
    for (;;) { int n = dec.DecodeFrame(ints); if (n <= 0) break; for (int i = 0; i < n * ch; i++) ours.push_back((short)ints[i]); }
    CHECK(ours.size() > C * 44100 * 5);

    // alignment: ffmpeg may drop the encoder delay, we do not
    const short* ref = (const short*)&raw[0]; size_t refN = raw.size() / 2;
    int bestShift = -1; long bestErr = 1L << 60;
    for (int sh = 0; sh <= 2400; sh += 1) {
        long e = 0; int cnt = 0;
        for (size_t i = 100000; i < 100000 + 4000 && i + (size_t)sh * C < ours.size() && i < refN; i += 2, cnt++) {
            long d = (long)ours[i + (size_t)sh * C] - ref[i]; e += d < 0 ? -d : d;
        }
        if (cnt && e < bestErr) { bestErr = e; bestShift = sh; }
    }
    CHECK(bestShift >= 0);
    int maxd = 0;
    for (size_t i = 50000; i < 400000 && i + (size_t)bestShift * C < ours.size() && i < refN; i++) {
        int d = (int)ours[i + (size_t)bestShift * C] - ref[i]; if (d < 0) d = -d; if (d > maxd) maxd = d;
    }
    CHECK(maxd <= 48);

    // seek: decode from the middle and compare with the sequential decode
    unsigned long long target = 3ULL * 44100;
    CHECK(dec.SeekSample(target));
    unsigned long long at = dec.DecodedFrames();
    CHECK(at <= target + 1152 && at + 8 * 1152 >= target);
    int n = dec.DecodeFrame(ints);
    CHECK(n > 0);
    // the landing frame can be off by a frame or two (header sync); find it and check the audio matches
    int sd = 1 << 30, bestK = 99;
    for (int k = -4; k <= 4; k++) {
        long long b0 = (long long)at * (long long)C + (long long)k * 1152 * (long long)C;
        if (b0 < 0 || (size_t)b0 + (size_t)n * C > ours.size()) continue;
        int m = 0;
        for (int i = 0; i < n * ch; i++) { int d = (int)ints[i] - ours[(size_t)b0 + (size_t)i]; if (d < 0) d = -d; if (d > m) m = d; }
        if (m < sd) { sd = m; bestK = k; }
    }
    CHECK(sd <= 64); CHECK(bestK >= -aTol && bestK <= aTol);
    CHECK(dec.Rewind());
    CHECK(dec.DecodedFrames() == 0);
    CHECK(dec.DecodeFrame(ints) > 0);
    printf("mp3dec %s: delay %d maxdiff %d seek off %d frames, diff %d\n", aName, bestShift, maxd, bestK, sd);
}

int main()
{
    RunOne("cbr128", "-c:a libmp3lame -b:a 128k", 2, 0);
    RunOne("cbr320-noxing", "-c:a libmp3lame -b:a 320k -write_xing 0", 2, 0);
    RunOne("vbr", "-c:a libmp3lame -q:a 2", 2, 2);
    RunOne("mono", "-c:a libmp3lame -b:a 96k -ac 1", 1, 0);
    printf("mp3dec: %d checks, %d failed\n", g_n, g_fail);
    return g_fail != 0;
}
