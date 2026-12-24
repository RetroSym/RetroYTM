// Host test for core/hrprobe.cpp: header probes on real files made with ffmpeg, and the
// genuineness checks (padded 16-bit in 24-bit, upsampled 44.1 / 48 kHz, lossy source, genuine).
#include "check.h"
#include "../core/hrprobe.h"
#include "../core/flac.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

using namespace yt::hr;

static unsigned char* ReadAll(const char* p, size_t& n)
{
    n = 0;
    FILE* f = fopen(p, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char* d = new unsigned char[(size_t)sz + 1];
    n = fread(d, 1, (size_t)sz, f);
    fclose(f);
    return d;
}

static bool Make(const char* aArgs, const char* aOut)
{
    char cmd[1024];
    snprintf(cmd, sizeof(cmd), "ffmpeg -y -v error %s \"%s\" 2>/dev/null", aArgs, aOut);
    return system(cmd) == 0;
}

static int g_skipped = 0;

static void ProbeFile(const char* aArgs, const char* aOut, int aCodec, unsigned aBits, unsigned aRate)
{
    if (!Make(aArgs, aOut)) { g_skipped++; return; }
    size_t n;
    unsigned char* d = ReadAll(aOut, n);
    ProbeInfo pi;
    unsigned long long need = 0;
    int st = ProbeHeader(d, n, pi, &need);
    CHECK(st == ProbeOk);
    if (st != ProbeOk) printf("  probe %s: status %d\n", aOut, st);
    CHECK(pi.codec == aCodec);
    if (aBits) CHECK(pi.bits == aBits);
    if (aRate) CHECK(pi.rate == aRate);
    if (aCodec == CodecFlac) {
        CHECK(pi.durMs >= 2900 && pi.durMs <= 3100);
        CHECK(pi.audioOffset > 4 && pi.audioOffset < n);
        // every shorter prefix up to the first frame asks for more, never "ok"
        for (size_t k = 0; k < pi.audioOffset + 2; k += 7) {
            ProbeInfo p2;
            unsigned long long nd = 0;
            int s2 = ProbeHeader(d, k, p2, &nd);
            if (s2 != ProbeNeedMore) { CHECK(s2 == ProbeNeedMore); break; }
        }
        AudioFormat f = ProbeFormat(pi, n);
        CHECK(f.verified && f.bits == aBits && f.rate == aRate && f.kbps > 0);
    }
    delete[] d;
    remove(aOut);
}

// decode a FLAC file and run the analyser over it
static int Analyse(const char* aPath, unsigned* aEffBits, unsigned* aEffRate, unsigned* aBits, unsigned* aRate)
{
    size_t n;
    unsigned char* d = ReadAll(aPath, n);
    if (!d) return -1;
    yt::FlacMemoryInput in(d, n);
    yt::FlacDecoder dec;
    if (!dec.Open(&in)) { delete[] d; return -1; }
    const yt::FlacInfo& fi = dec.Info();
    Analyser an;
    an.Begin(fi.bitsPerSample, fi.sampleRate, fi.channels);
    int* buf = new int[(size_t)fi.maxBlockSize * fi.channels];
    int k;
    while (!an.Enough() && (k = dec.DecodeFrame(buf)) > 0) an.Feed(buf, k);
    int v = an.Verdict(aEffBits, aEffRate);
    double lo, mi, ai, hi;
    an.Bands(&lo, &mi, &ai, &hi);
    printf("  %s: %u-bit %u Hz -> verdict %d (bands low %.0f mid %.0f air %.0f high %.0f dB)\n", aPath,
           fi.bitsPerSample, fi.sampleRate, v, lo, mi, ai, hi);
    if (aBits) *aBits = fi.bitsPerSample;
    if (aRate) *aRate = fi.sampleRate;
    delete[] buf;
    delete[] d;
    return v;
}

static void Verdicts()
{
    const char* f = "/tmp/yt_hrprobe_v.flac";
    unsigned eb = 0, er = 0, b = 0, r = 0;
    // genuine 24-bit / 96 kHz: noise reaching up to 48 kHz
    if (Make("-f lavfi -i anoisesrc=d=6:c=pink:r=96000:a=0.4 -ac 2 -c:a flac -sample_fmt s32 "
             "-bits_per_raw_sample 24", f)) {
        CHECK(Analyse(f, &eb, &er, &b, &r) == VerdictGenuine);
        CHECK(b == 24 && r == 96000 && eb == 24);
    } else g_skipped++;
    // upsampled from 44.1 kHz into 24 / 96
    if (Make("-f lavfi -i anoisesrc=d=6:c=pink:r=44100:a=0.4 -af aresample=96000:filter_size=256:cutoff=0.97 -ac 2 "
             "-c:a flac -sample_fmt s32 -bits_per_raw_sample 24", f)) {
        int v = Analyse(f, &eb, &er, &b, &r);
        CHECK(v == VerdictUpsampled);
        CHECK(er == 44100);
        AudioFormat in; in.codec = CodecFlac; in.bits = 24; in.rate = 96000; in.verified = true;
        yt::Str note;
        AudioFormat out = Analyser::Apply(in, v, eb, er, &note);
        CHECK(!IsHiRes(out) && out.rate == 44100);
        CHECK_EQ(note, "likely upsampled from 44.1 kHz");
    } else g_skipped++;
    // upsampled from 48 kHz into 24 / 192
    if (Make("-f lavfi -i anoisesrc=d=6:c=pink:r=48000:a=0.4 -af aresample=192000:filter_size=256:cutoff=0.97 -ac 2 "
             "-c:a flac -sample_fmt s32 -bits_per_raw_sample 24", f)) {
        CHECK(Analyse(f, &eb, &er, &b, &r) == VerdictUpsampled);
        CHECK(er == 48000);
    } else g_skipped++;
    // ffmpeg's default (short) resampler from 44.1 kHz: still caught as upsampled
    if (Make("-f lavfi -i anoisesrc=d=6:c=pink:r=44100:a=0.4 -af aresample=96000 -ac 2 -c:a flac "
             "-sample_fmt s32 -bits_per_raw_sample 24", f)) {
        CHECK(Analyse(f, &eb, &er, &b, &r) == VerdictUpsampled);
    } else g_skipped++;
    // 16-bit audio padded into a 24-bit file
    if (Make("-f lavfi -i anoisesrc=d=6:c=pink:r=48000:a=0.4 -ac 2 -c:a pcm_s16le", "/tmp/yt_hrprobe_16.wav") &&
        Make("-i /tmp/yt_hrprobe_16.wav -c:a flac -sample_fmt s32 -bits_per_raw_sample 24", f)) {
        int v = Analyse(f, &eb, &er, &b, &r);
        CHECK(b == 24);
        CHECK(v == VerdictPadded && eb <= 16);
        AudioFormat in; in.codec = CodecFlac; in.bits = 24; in.rate = 48000;
        yt::Str note;
        AudioFormat out = Analyser::Apply(in, v, eb, er, &note);
        CHECK(out.bits == 16 && !IsHiRes(out));
        CHECK_EQ(note, "24-bit file carrying 16-bit audio");
    } else g_skipped++;
    remove("/tmp/yt_hrprobe_16.wav");
    // made from a 128 kbps MP3
    const char* mp3 = "/tmp/yt_hrprobe_v.mp3";
    if (Make("-f lavfi -i anoisesrc=d=6:c=pink:r=44100:a=0.4 -ac 2 -c:a libmp3lame -b:a 128k", mp3) &&
        Make("-i /tmp/yt_hrprobe_v.mp3 -c:a flac", f)) {
        int v = Analyse(f, &eb, &er, &b, &r);
        CHECK(v == VerdictLossySource);
        AudioFormat in; in.codec = CodecFlac; in.bits = 16; in.rate = 44100;
        AudioFormat out = Analyser::Apply(in, v, eb, er, 0);
        CHECK(!IsLossless(out));
    } else g_skipped++;
    remove(mp3);
    // genuine CD quality
    if (Make("-f lavfi -i anoisesrc=d=6:c=pink:r=44100:a=0.4 -ac 2 -c:a flac", f)) {
        CHECK(Analyse(f, &eb, &er, &b, &r) == VerdictGenuine);
    } else g_skipped++;
    // too short / silent: not sure, nothing changed
    if (Make("-f lavfi -i anullsrc=r=96000:cl=stereo -t 4 -c:a flac -sample_fmt s32 -bits_per_raw_sample 24", f)) {
        CHECK(Analyse(f, &eb, &er, &b, &r) == VerdictUnsure);
    } else g_skipped++;
    if (Make("-f lavfi -i anoisesrc=d=1:c=pink:r=96000:a=0.4 -ac 2 -c:a flac -sample_fmt s32 "
             "-bits_per_raw_sample 24", f)) {
        CHECK(Analyse(f, &eb, &er, &b, &r) == VerdictUnsure);
    } else g_skipped++;
    remove(f);
}

int main()
{
    // FFT: a sine lands in its bin
    {
        const int n = 1024;
        double re[n], im[n];
        for (int i = 0; i < n; i++) { re[i] = sin(2 * 3.14159265358979 * 32 * i / n); im[i] = 0; }
        Fft(re, im, n);
        int peak = 0;
        double best = 0;
        for (int k = 1; k < n / 2; k++) {
            double p = re[k] * re[k] + im[k] * im[k];
            if (p > best) { best = p; peak = k; }
        }
        CHECK(peak == 32);
    }
    // not audio / truncated
    {
        const char* html = "<!DOCTYPE html><html><body>Not found</body></html>";
        ProbeInfo pi;
        CHECK(ProbeHeader((const unsigned char*)html, strlen(html), pi, 0) == ProbeNotAudio);
        unsigned char tiny[4] = { 'f', 'L', 'a', 'C' };
        unsigned long long need = 0;
        CHECK(ProbeHeader(tiny, 4, pi, &need) == ProbeNeedMore && need >= 12);
        unsigned char bad[16] = { 'f', 'L', 'a', 'C', 0x84, 0, 0, 34, 0 };   // first block is not STREAMINFO
        CHECK(ProbeHeader(bad, sizeof(bad), pi, 0) == ProbeBad);
    }
    ProbeFile("-f lavfi -i sine=f=1000:r=192000:d=3 -ac 2 -c:a flac -sample_fmt s32 -bits_per_raw_sample 24",
              "/tmp/yt_hrprobe_24_192.flac", CodecFlac, 24, 192000);
    ProbeFile("-f lavfi -i sine=f=1000:r=96000:d=3 -ac 2 -c:a flac -sample_fmt s32 -bits_per_raw_sample 24",
              "/tmp/yt_hrprobe_24_96.flac", CodecFlac, 24, 96000);
    ProbeFile("-f lavfi -i sine=f=1000:r=44100:d=3 -ac 2 -c:a flac", "/tmp/yt_hrprobe_16_44.flac", CodecFlac, 16,
              44100);
    // a big cover in front of the audio: all of it must be in before "ok"
    if (Make("-f lavfi -i color=c=red:s=1200x1200:d=1 -frames:v 1", "/tmp/yt_hrprobe_cover.png")) {
        ProbeFile("-f lavfi -i sine=f=1000:r=48000:d=3 -i /tmp/yt_hrprobe_cover.png -map 0 -map 1 -ac 2 -c:a flac "
                  "-c:v copy -disposition:v attached_pic -sample_fmt s32 -bits_per_raw_sample 24",
                  "/tmp/yt_hrprobe_cover.flac", CodecFlac, 24, 48000);
        remove("/tmp/yt_hrprobe_cover.png");
    }
    ProbeFile("-f lavfi -i sine=f=1000:r=44100:d=3 -ac 2 -c:a libmp3lame -b:a 192k", "/tmp/yt_hrprobe.mp3",
              CodecMp3, 0, 44100);
    ProbeFile("-f lavfi -i sine=f=1000:r=44100:d=3 -ac 2 -c:a aac -f adts", "/tmp/yt_hrprobe.aac", CodecAac, 0,
              44100);
    ProbeFile("-f lavfi -i sine=f=1000:r=48000:d=3 -ac 2 -c:a pcm_s24le", "/tmp/yt_hrprobe.wav", CodecWav, 24, 48000);
    ProbeFile("-f lavfi -i sine=f=1000:r=48000:d=3 -ac 2 -c:a libopus", "/tmp/yt_hrprobe.opus", CodecOpus, 0, 0);
    ProbeFile("-f lavfi -i sine=f=1000:r=44100:d=3 -ac 2 -c:a alac -f ipod", "/tmp/yt_hrprobe.m4a", CodecAlac, 0, 0);
    Verdicts();
    if (g_skipped) printf("hrprobe: %d ffmpeg cases skipped (encoder missing)\n", g_skipped);
    TEST_DONE("hrprobe");
}
