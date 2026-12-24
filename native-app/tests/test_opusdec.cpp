// Host test for core/opusdec: encodes a synthetic stereo signal to Ogg Opus with ffmpeg (libopus),
// decodes it, compares with ffmpeg's own decode and checks length, seeking, gain, tags, rejection.
// Skipped (passes) when ffmpeg or its libopus encoder is missing.
#include "check.h"
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include <vector>
#include "../core/opusdec.h"
#include "../core/vorbisdec.h"
using namespace yt;

static std::vector<unsigned char> Slurp(const char* p)
{
    std::vector<unsigned char> v; FILE* f = fopen(p, "rb"); if (!f) return v;
    unsigned char b[65536]; size_t n;
    while ((n = fread(b, 1, sizeof(b), f)) > 0) v.insert(v.end(), b, b + n);
    fclose(f); return v;
}

static std::vector<short> DecodeAll(OpusDecoder& d, int ch)
{
    std::vector<short> v; static int ints[5760 * 2];
    for (;;) { int n = d.DecodeFrame(ints); if (n <= 0) break; for (int i = 0; i < n * ch; i++) v.push_back((short)ints[i]); }
    return v;
}

int main()
{
    const char* gen = "ffmpeg -v quiet -y -f lavfi -i \"sine=frequency=440:sample_rate=48000:duration=5\" "
                      "-f lavfi -i \"anoisesrc=color=pink:sample_rate=48000:duration=5:amplitude=0.3\" "
                      "-filter_complex \"[0][1]amerge=inputs=2\" -c:a libopus -b:a 128k /tmp/yt_op.opus </dev/null";
    if (system(gen) != 0) { printf("opusdec: skipped (no ffmpeg / libopus)\n"); return 0; }
    // reference: ffmpeg's libopus (float) decoder, else its native one
    if (system("ffmpeg -v quiet -y -c:a libopus -i /tmp/yt_op.opus -f s16le -acodec pcm_s16le /tmp/yt_op.raw </dev/null") != 0)
        system("ffmpeg -v quiet -y -i /tmp/yt_op.opus -f s16le -acodec pcm_s16le /tmp/yt_op.raw </dev/null");
    std::vector<unsigned char> op = Slurp("/tmp/yt_op.opus"), raw = Slurp("/tmp/yt_op.raw");
    if (op.empty() || raw.empty()) { printf("opusdec: skipped\n"); return 0; }

    FlacMemoryInput in(&op[0], op.size());
    CHECK(OggIsOpus(&in));
    OpusDecoder dec;
    CHECK(dec.Open(&in));
    const FlacInfo& inf = dec.Info();
    CHECK(inf.sampleRate == 48000);
    CHECK(inf.channels == 2);
    CHECK(inf.bitsPerSample == 16 && inf.maxBlockSize == 5760);
    size_t refN = raw.size() / 2;
    printf("opusdec: total %lu, ffmpeg %lu frames\n", (unsigned long)inf.totalSamples, (unsigned long)(refN / 2));
    CHECK(inf.totalSamples == 5u * 48000);
    CHECK(inf.totalSamples == refN / 2);

    clock_t c0 = clock();
    std::vector<short> ours = DecodeAll(dec, 2);
    double secs = (double)(clock() - c0) / CLOCKS_PER_SEC;
    printf("opusdec: decode of 5 s stereo 128k took %.1f ms on the PC (%.2f ms per audio second)\n", secs * 1000, secs * 200);
    CHECK(ours.size() == 2u * inf.totalSamples);
    CHECK(dec.DecodedFrames() == inf.totalSamples);

    const short* ref = (const short*)&raw[0];
    size_t n = ours.size() < refN ? ours.size() : refN;
    long long maxd = 0; double sumd = 0;
    for (size_t i = 0; i < n; i++) { long long d = ours[i] - ref[i]; if (d < 0) d = -d; if (d > maxd) maxd = d; sumd += (double)d; }
    printf("opusdec: %lu samples vs ffmpeg, max diff %lld, mean diff %.3f\n", (unsigned long)n, maxd, sumd / (double)n);
    CHECK(maxd <= 64);
    CHECK(sumd / (double)n < 2.0);

    // seek: lands exactly, the samples after it match the full decode (after the 80 ms pre-roll)
    static int ints[5760 * 2];
    const unsigned long long poss[3] = { 3 * 48000 + 123, 100, 4 * 48000 + 4321 };
    for (int s = 0; s < 3; s++) {
        unsigned long long pos = poss[s];
        CHECK(dec.SeekSample(pos));
        CHECK(dec.DecodedFrames() == pos);
        int k = dec.DecodeFrame(ints);
        CHECK(k > 0);
        CHECK(dec.DecodedFrames() == pos + (unsigned long long)k);
        long long sd = 0;
        for (int i = 0; i < k * 2 && pos * 2 + (size_t)i < ours.size(); i++) { long long d = ints[i] - ours[pos * 2 + (size_t)i]; if (d < 0) d = -d; if (d > sd) sd = d; }
        printf("opusdec: seek to %lu: max diff %lld vs the full decode\n", (unsigned long)pos, sd);
        // from the start it is bit-exact; after a reset + 80 ms pre-roll CELT has not fully converged
        // yet (measured ~320 LSB right after the seek point, decaying to 0 within ~1 s)
        CHECK(sd <= (pos < 3840 ? 0 : 1024));
    }
    CHECK(dec.SeekSample(inf.totalSamples));
    CHECK(dec.DecodeFrame(ints) == 0);
    CHECK(!dec.SeekSample(inf.totalSamples + 48000));
    CHECK(dec.Rewind());
    CHECK(dec.DecodedFrames() == 0);
    std::vector<short> again = DecodeAll(dec, 2);
    CHECK(again == ours);

    // output gain (Q7.8 dB in OpusHead, bytes 16-17 of the first page body): +6.02 dB doubles the level
    {
        std::vector<unsigned char> g = op;
        size_t body = 27 + g[26];
        g[body + 16] = 0x06; g[body + 17] = 0x06;                 // 0x0606 = 6.02 dB
        FlacMemoryInput gi(&g[0], g.size());
        OpusDecoder gd;
        CHECK(gd.Open(&gi));
        std::vector<short> gv = DecodeAll(gd, 2);
        double a = 0, b = 0;
        for (size_t i = 48000; i < 96000 && i < gv.size(); i += 2) { a += (double)ours[i] * ours[i]; b += (double)gv[i] * gv[i]; }
        double ratio = sqrt(b / a);
        printf("opusdec: +6.02 dB gain -> level x%.3f\n", ratio);
        CHECK(ratio > 1.95 && ratio < 2.05);
    }

    // tags
    if (system("ffmpeg -v quiet -y -i /tmp/yt_op.opus -c copy -metadata title=\"Song O\" -metadata artist=\"Art B\" "
               "-metadata album=\"Alb\" -metadata genre=Rock /tmp/yt_opm.opus </dev/null") == 0) {
        std::vector<unsigned char> mo = Slurp("/tmp/yt_opm.opus");
        FlacMemoryInput mi(&mo[0], mo.size());
        Tags tg; FlacInfo fi;
        CHECK(OpusReadTags(&mi, tg, &fi));
        CHECK_EQ(tg.title, "Song O"); CHECK_EQ(tg.artist, "Art B"); CHECK_EQ(tg.album, "Alb"); CHECK_EQ(tg.genre, "Rock");
        CHECK(fi.sampleRate == 48000 && fi.channels == 2);
        Tags tv;
        CHECK(!OggReadTags(&mi, tv));                             // not Vorbis
    }

    // mono, low bitrate (SILK / hybrid modes), in an .oga name
    if (system("ffmpeg -v quiet -y -f lavfi -i \"sine=frequency=300:sample_rate=16000:duration=2\" "
               "-c:a libopus -b:a 16k -application voip -f ogg /tmp/yt_opv.oga </dev/null") == 0) {
        std::vector<unsigned char> mv = Slurp("/tmp/yt_opv.oga");
        FlacMemoryInput mi(&mv[0], mv.size());
        OpusDecoder md;
        CHECK(md.Open(&mi));
        CHECK(md.Info().channels == 1);
        std::vector<short> mono = DecodeAll(md, 1);
        printf("opusdec: mono voip %lu frames (header %lu)\n", (unsigned long)mono.size(), (unsigned long)md.Info().totalSamples);
        CHECK(mono.size() == md.Info().totalSamples && mono.size() == 2u * 48000);
    }

    // Vorbis in .ogg: not Opus
    if (system("ffmpeg -v quiet -y -f lavfi -i \"sine=frequency=440:duration=1\" -c:a libvorbis /tmp/yt_opx.ogg </dev/null") == 0) {
        std::vector<unsigned char> vo = Slurp("/tmp/yt_opx.ogg");
        FlacMemoryInput vi(&vo[0], vo.size());
        CHECK(!OggIsOpus(&vi));
        OpusDecoder vd;
        CHECK(!vd.Open(&vi));
        CHECK_EQ(std::string(vd.Error()), "not an Ogg Opus file");
        Tags t;
        CHECK(!OpusReadTags(&vi, t));
    }

    // junk
    unsigned char junk[200]; for (int i = 0; i < 200; i++) junk[i] = (unsigned char)(i * 7);
    FlacMemoryInput bad(junk, sizeof junk);
    OpusDecoder d2;
    CHECK(!OggIsOpus(&bad));
    CHECK(!d2.Open(&bad));
    CHECK(d2.Error()[0] != 0);
    CHECK(d2.DecodeFrame(ints) == -1);
    TEST_DONE("opusdec");
}
