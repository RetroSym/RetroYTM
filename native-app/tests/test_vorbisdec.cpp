// Host test for core/vorbisdec: encodes a synthetic stereo signal to Ogg Vorbis with ffmpeg,
// decodes it, compares with ffmpeg's own decode and checks seeking.
// Skipped (passes) when ffmpeg or its libvorbis encoder is missing.
#include "check.h"
#include <stdlib.h>
#include <vector>
#include "../core/vorbisdec.h"
using namespace yt;

static std::vector<unsigned char> Slurp(const char* p)
{
    std::vector<unsigned char> v; FILE* f = fopen(p, "rb"); if (!f) return v;
    unsigned char b[65536]; size_t n;
    while ((n = fread(b, 1, sizeof(b), f)) > 0) v.insert(v.end(), b, b + n);
    fclose(f); return v;
}

int main()
{
    const char* gen = "ffmpeg -v quiet -y -f lavfi -i \"sine=frequency=440:sample_rate=44100:duration=5\" "
                      "-f lavfi -i \"sine=frequency=1234:sample_rate=44100:duration=5\" "
                      "-filter_complex \"[0][1]amerge=inputs=2\" -c:a libvorbis -q:a 4 /tmp/yt_t.ogg </dev/null";
    if (system(gen) != 0) { printf("vorbisdec: skipped (no ffmpeg / libvorbis)\n"); return 0; }
    system("ffmpeg -v quiet -y -i /tmp/yt_t.ogg -f s16le -acodec pcm_s16le /tmp/yt_o.raw </dev/null");
    std::vector<unsigned char> ogg = Slurp("/tmp/yt_t.ogg"), raw = Slurp("/tmp/yt_o.raw");
    if (ogg.empty() || raw.empty()) { printf("vorbisdec: skipped\n"); return 0; }

    FlacMemoryInput in(&ogg[0], ogg.size());
    VorbisDecoder dec;
    CHECK(dec.Open(&in));
    const FlacInfo& inf = dec.Info();
    CHECK(inf.sampleRate == 44100);
    CHECK(inf.channels == 2);
    CHECK(inf.totalSamples > 5u * 44100 - 4000 && inf.totalSamples < 5u * 44100 + 4000);

    std::vector<short> ours; int ints[2048 * 2];
    for (;;) { int n = dec.DecodeFrame(ints); if (n <= 0) break; for (int i = 0; i < n * 2; i++) ours.push_back((short)ints[i]); }
    CHECK(ours.size() > 2u * 44100 * 4);
    CHECK(dec.DecodedFrames() == ours.size() / 2);

    const short* ref = (const short*)&raw[0]; size_t refN = raw.size() / 2;
    size_t n = ours.size() < refN ? ours.size() : refN;
    long long maxd = 0; double sumd = 0;
    for (size_t i = 0; i < n; i++) { long long d = ours[i] - ref[i]; if (d < 0) d = -d; if (d > maxd) maxd = d; sumd += (double)d; }
    printf("vorbisdec: %lu samples, max diff %lld, mean diff %.3f\n", (unsigned long)n, maxd, sumd / (double)n);
    CHECK(maxd <= 8);
    CHECK(sumd / (double)n < 1.0);

    // seek: lands exactly, and the samples after it equal the full decode
    const unsigned long long pos = 3 * 44100 + 123;
    CHECK(dec.SeekSample(pos));
    CHECK(dec.DecodedFrames() == pos);
    int k = dec.DecodeFrame(ints);
    CHECK(k > 0);
    long long sd = 0;
    for (int i = 0; i < k * 2 && pos * 2 + (size_t)i < ours.size(); i++) { long long d = ints[i] - ours[pos * 2 + (size_t)i]; if (d < 0) d = -d; if (d > sd) sd = d; }
    CHECK(sd <= 2);
    CHECK(dec.Rewind());
    CHECK(dec.DecodedFrames() == 0);
    CHECK(dec.DecodeFrame(ints) > 0);

    // tags: the encoder wrote none, so build a second file with metadata
    if (system("ffmpeg -v quiet -y -i /tmp/yt_t.ogg -c copy -metadata title=\"Song T\" -metadata artist=\"Art A\" "
               "-metadata album=\"Alb\" -metadata genre=Pop /tmp/yt_m.ogg </dev/null") == 0) {
        std::vector<unsigned char> mo = Slurp("/tmp/yt_m.ogg");
        FlacMemoryInput mi(&mo[0], mo.size());
        Tags tg; FlacInfo fi;
        CHECK(OggReadTags(&mi, tg, &fi));
        CHECK_EQ(tg.title, "Song T"); CHECK_EQ(tg.artist, "Art A"); CHECK_EQ(tg.album, "Alb"); CHECK_EQ(tg.genre, "Pop");
        CHECK(fi.sampleRate == 44100 && fi.channels == 2);
    }

    // not Vorbis
    unsigned char junk[200]; for (int i = 0; i < 200; i++) junk[i] = (unsigned char)(i * 7);
    FlacMemoryInput bad(junk, sizeof junk);
    VorbisDecoder d2;
    CHECK(!d2.Open(&bad));
    CHECK(d2.Error()[0] != 0);
    TEST_DONE("vorbisdec");
}
