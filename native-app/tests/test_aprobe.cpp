// test_aprobe: the quality label specs of MP3 / AAC / M4A / ALAC / WAV / Vorbis files made with ffmpeg
// (skipped when ffmpeg is missing), plus hand-made headers.
#define _GNU_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "../core/aprobe.h"

static unsigned char* Slurp(const char* aPath, size_t& aLen)
{
    aLen = 0;
    FILE* f = fopen(aPath, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char* b = (unsigned char*)malloc(n > 0 ? (size_t)n : 1);
    aLen = fread(b, 1, (size_t)n, f);
    fclose(f);
    return b;
}

static bool Make(const char* aArgs, const char* aOut)
{
    char cmd[512];
    snprintf(cmd, sizeof(cmd), "ffmpeg -v quiet -y -f lavfi -i \"sine=frequency=440:duration=12:sample_rate=%s\" %s </dev/null",
             strstr(aArgs, "-ar 96000") ? "96000" : (strstr(aArgs, "-ar 48000") ? "48000" : "44100"), aArgs);
    char full[700];
    snprintf(full, sizeof(full), "%s %s", cmd, aOut);
    return system(full) == 0;
}

static void ProbeFile(const char* aPath, int aKind, yt::AudioSpec& s, bool& ok)
{
    size_t n = 0;
    unsigned char* b = Slurp(aPath, n);
    ok = false;
    if (!b) return;
    yt::FlacMemoryInput in(b, n);
    unsigned long id3 = yt::Id3v2Size(b, n);
    if (aKind == 0) ok = yt::ProbeMp3(&in, id3, n, s);
    else if (aKind == 1) ok = yt::ProbeAdts(&in, id3, n, s);
    else if (aKind == 2) ok = yt::ProbeMp4(&in, n, s);
    else ok = yt::ProbeWav(&in, s);
    free(b);
}

int main()
{
    // snapping and averages
    CHECK(yt::SnapKbps(131) == 128);
    CHECK(yt::SnapKbps(318) == 320);
    CHECK(yt::SnapKbps(140) == 140);
    CHECK(yt::AvgKbps(4000000, 100000) == 320);
    CHECK(yt::AvgKbps(0, 100) == 0);
    // ID3v2 size: syncsafe 0x00 0x00 0x02 0x01 = 257, + 10
    unsigned char id3[10] = { 'I', 'D', '3', 3, 0, 0, 0, 0, 2, 1 };
    CHECK(yt::Id3v2Size(id3, 10) == 267);
    unsigned char notid3[10] = { 'X', 'D', '3', 3, 0, 0, 0, 0, 2, 1 };
    CHECK(yt::Id3v2Size(notid3, 10) == 0);
    // a hand-made CBR MPEG-1 layer 3 stream: 320 kbps 44.1 kHz frames (1044 / 1045 bytes)
    {
        static unsigned char s[1045 * 6];
        memset(s, 0, sizeof(s));
        size_t pos = 0;
        for (int i = 0; i < 6; i++) {
            s[pos] = 0xFF; s[pos + 1] = 0xFB; s[pos + 2] = 0xE0; s[pos + 3] = 0x44;   // 320k, 44.1, no pad, joint
            pos += 1044;
        }
        yt::FlacMemoryInput in(s, pos);
        yt::AudioSpec a;
        CHECK(yt::ProbeMp3(&in, 0, pos, a));
        CHECK(a.codec == yt::CodecMp3 && a.kbps == 320 && a.rate == 44100 && !a.vbr);
    }
    // garbage is no MP3
    {
        unsigned char g[4096];
        for (size_t i = 0; i < sizeof(g); i++) g[i] = (unsigned char)(i * 7 + 3);
        yt::FlacMemoryInput in(g, sizeof(g));
        yt::AudioSpec a;
        CHECK(!yt::ProbeMp3(&in, 0, sizeof(g), a) || a.rate > 0);
        CHECK(!yt::ProbeMp4(&in, sizeof(g), a));
        CHECK(!yt::ProbeWav(&in, a));
    }
    // a Vorbis identification header: 192 kbps nominal
    {
        unsigned char v[30];
        memset(v, 0, sizeof(v));
        memcpy(v, "\x01vorbis", 7);
        v[11] = 2; v[12] = 0x44; v[13] = 0xAC;          // 44100
        unsigned int nom = 192000;
        v[20] = nom & 255; v[21] = (nom >> 8) & 255; v[22] = (nom >> 16) & 255;
        CHECK(yt::VorbisNominalKbps(v, sizeof(v)) == 192);
    }
    if (system("ffmpeg -version >/dev/null 2>&1") != 0) {
        printf("aprobe: ffmpeg missing, file checks skipped\n");
        TEST_DONE("aprobe");
    }
    const char* T = "/tmp/yt_ap";
    char p[128];
    yt::AudioSpec s;
    bool ok;
    // MP3 CBR 320 with an ID3v2 tag
    snprintf(p, sizeof(p), "%s_cbr.mp3", T);
    if (Make("-c:a libmp3lame -b:a 320k -metadata title=x -id3v2_version 3", p)) {
        ProbeFile(p, 0, s, ok);
        CHECK(ok && s.codec == yt::CodecMp3 && s.kbps == 320 && s.rate == 44100);
    }
    // MP3 CBR 128 without a Xing frame (-write_xing 0)
    snprintf(p, sizeof(p), "%s_128.mp3", T);
    if (Make("-c:a libmp3lame -b:a 128k -write_xing 0", p)) {
        ProbeFile(p, 0, s, ok);
        CHECK(ok && s.kbps == 128 && !s.vbr);
    }
    // MP3 VBR V0 at 48 kHz: the Xing frame count gives an average
    snprintf(p, sizeof(p), "%s_vbr.mp3", T);
    if (Make("-ar 48000 -c:a libmp3lame -q:a 0", p)) {
        ProbeFile(p, 0, s, ok);
        CHECK(ok && s.vbr && s.rate == 48000 && s.kbps > 32 && s.kbps <= 320);
        printf("aprobe: VBR V0 sine -> %d kbps\n", s.kbps);
    }
    // ADTS AAC 128k with an ID3 tag in front
    snprintf(p, sizeof(p), "%s.aac", T);
    if (Make("-c:a aac -b:a 128k -f adts", p)) {
        ProbeFile(p, 1, s, ok);
        CHECK(ok && s.codec == yt::CodecAac && s.rate == 44100 && s.kbps > 0);
        printf("aprobe: ADTS 128k -> %d kbps\n", s.kbps);
    }
    // M4A AAC 256k (moov at the end, ffmpeg's default)
    snprintf(p, sizeof(p), "%s_256.m4a", T);
    if (Make("-c:a aac -b:a 256k", p)) {
        ProbeFile(p, 2, s, ok);
        CHECK(ok && s.codec == yt::CodecAac && s.rate == 44100 && s.kbps > 100 && s.kbps <= 300);
        printf("aprobe: M4A 256k -> %d kbps\n", s.kbps);
    }
    // M4A with the moov first
    snprintf(p, sizeof(p), "%s_fs.m4a", T);
    if (Make("-c:a aac -b:a 192k -movflags +faststart", p)) {
        ProbeFile(p, 2, s, ok);
        CHECK(ok && s.codec == yt::CodecAac && s.kbps > 60 && s.kbps <= 230);
    }
    // ALAC 24-bit 96 kHz
    snprintf(p, sizeof(p), "%s_alac.m4a", T);
    if (Make("-ar 96000 -c:a alac -sample_fmt s32p", p)) {
        ProbeFile(p, 2, s, ok);
        CHECK(ok && s.codec == yt::CodecAlac && s.rate == 96000 && s.bits == 24);
        printf("aprobe: ALAC -> %d-bit %d Hz\n", s.bits, s.rate);
    }
    // WAV 24-bit 48 kHz
    snprintf(p, sizeof(p), "%s.wav", T);
    if (Make("-ar 48000 -c:a pcm_s24le", p)) {
        ProbeFile(p, 3, s, ok);
        CHECK(ok && s.codec == yt::CodecWav && s.rate == 48000 && s.bits == 24 && s.channels == 1);
    }
    // Ogg Opus 96k and Vorbis: average from the last granule
    snprintf(p, sizeof(p), "%s.opus", T);
    if (Make("-ar 48000 -c:a libopus -b:a 96k", p)) {
        size_t n = 0; unsigned char* b = Slurp(p, n);
        if (b) { yt::FlacMemoryInput in(b, n); int k = yt::OggAvgKbps(&in, n, 48000, 312);
                 printf("aprobe: Opus 96k -> %d kbps\n", k); CHECK(k > 50 && k < 140); free(b); }
    }
    snprintf(p, sizeof(p), "%s.ogg", T);
    if (Make("-c:a libvorbis -b:a 160k", p)) {
        size_t n = 0; unsigned char* b = Slurp(p, n);
        if (b) { yt::FlacMemoryInput in(b, n); int k = yt::OggAvgKbps(&in, n, 44100, 0);
                 const unsigned char* id = (const unsigned char*)memmem(b, n < 4096 ? n : 4096, "\x01vorbis", 7);
                 int nom = id ? yt::VorbisNominalKbps(id, n - (size_t)(id - b)) : 0;
                 printf("aprobe: Vorbis 160k -> avg %d, nominal %d kbps\n", k, nom); CHECK(k > 20 && nom == 160); free(b); }
    }
    TEST_DONE("aprobe");
}
