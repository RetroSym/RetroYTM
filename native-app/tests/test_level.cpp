#include "check.h"
#include "../core/level.h"
#include "../core/id3.h"
#include "../core/flac.h"
using namespace yt;

static void Le32(Str& s, unsigned v) { for (int i = 0; i < 4; i++) s += (char)((v >> (8 * i)) & 0xff); }
static Str Vc(const char* const* c, int n)       // vorbis comment block
{
    Str s; Le32(s, 3); s += "lib"; Le32(s, (unsigned)n);
    for (int i = 0; i < n; i++) { Str e(c[i]); Le32(s, (unsigned)e.size()); s += e; }
    return s;
}
static Str Frame23(const char* id, const Str& body)
{
    Str f(id); unsigned n = (unsigned)body.size();
    f += (char)(n >> 24); f += (char)(n >> 16); f += (char)(n >> 8); f += (char)n; f += '\0'; f += '\0';
    return f + body;
}
static Str Tag23(const Str& frames)
{
    Str t("ID3"); t += (char)3; t += '\0'; t += '\0';
    unsigned n = (unsigned)frames.size();
    t += (char)((n >> 21) & 0x7f); t += (char)((n >> 14) & 0x7f); t += (char)((n >> 7) & 0x7f); t += (char)(n & 0x7f);
    return t + frames;
}

int main()
{
    int cb = 0;
    CHECK(ParseGainDb("-6.54 dB", 8, cb) && cb == -654);
    CHECK(ParseGainDb(" +2.1dB", 7, cb) && cb == 210);
    CHECK(ParseGainDb("3", 1, cb) && cb == 300);
    CHECK(ParseGainDb("-0.005 dB", 9, cb) && cb == -1);          // rounded
    CHECK(ParseGainDb("-7,25 dB", 8, cb) && cb == -725);         // comma decimals
    CHECK(!ParseGainDb(" dB", 3, cb));
    CHECK(!ParseGainDb("", 0, cb));
    CHECK(ParseR128Gain("-1280", 5, cb) && cb == -1000);           // -5 dB vs -23 LUFS = -10 dB vs -18
    CHECK(ParseR128Gain("0", 1, cb) && cb == -500);
    CHECK(!ParseR128Gain("x", 1, cb));

    CHECK(LevelFromReplayGain(-654) == -254);
    CHECK(LevelFromServiceLoudness(300) == -300);
    CHECK(LevelFactorPm(kLevelNone) == 1000);
    CHECK(LevelFactorPm(0) == 1000);
    CHECK(LevelFactorPm(500) == 1000);                            // never louder
    CHECK(LevelFactorPm(-600) == 501);                            // -6 dB = half amplitude
    CHECK(LevelFactorPm(-2000) == LevelFactorPm(-kMaxCutCb));     // at most 12 dB
    CHECK(LevelFactorPm(-1200) == 251);

    // Vorbis comments (FLAC, Ogg Vorbis, Opus)
    const char* a[] = { "TITLE=x", "replaygain_track_gain=-8.20 dB", "REPLAYGAIN_ALBUM_GAIN=-7 dB" };
    Str b = Vc(a, 3);
    Tags t;
    ParseVorbisComment((const unsigned char*)b.c_str(), b.size(), t);
    CHECK(t.hasGain && t.gainCb == -820 && !t.gainR128);
    CHECK_EQ(t.title, "x");

    const char* r[] = { "R128_TRACK_GAIN=-512" };
    b = Vc(r, 1);
    Tags t2;
    ParseVorbisComment((const unsigned char*)b.c_str(), b.size(), t2);
    CHECK(t2.hasGain && t2.gainR128 && t2.gainCb == -700);       // -2 dB vs -23 = -7 dB vs -18

    const char* both[] = { "R128_TRACK_GAIN=-512", "REPLAYGAIN_TRACK_GAIN=-3.00 dB" };
    b = Vc(both, 2);
    Tags t3;
    ParseVorbisComment((const unsigned char*)b.c_str(), b.size(), t3);
    CHECK(t3.hasGain && !t3.gainR128 && t3.gainCb == -300);      // ReplayGain wins

    Tags t4;
    const char* none[] = { "ARTIST=y" };
    b = Vc(none, 1);
    ParseVorbisComment((const unsigned char*)b.c_str(), b.size(), t4);
    CHECK(!t4.hasGain);

    // ID3v2.3 TXXX (MP3), Latin-1 and UTF-16
    Str body; body += '\0'; body += "REPLAYGAIN_TRACK_GAIN"; body += '\0'; body += "-5.31 dB";
    Str tit; tit += '\0'; tit += "Song";
    Str tag = Tag23(Frame23("TIT2", tit) + Frame23("TXXX", body));
    Tags t5;
    CHECK(ReadTagsV2((const unsigned char*)tag.c_str(), tag.size(), t5));
    CHECK(t5.hasGain && t5.gainCb == -531);
    CHECK_EQ(t5.title, "Song");

    Str u; u += (char)1; u += (char)0xff; u += (char)0xfe;
    const char* s16 = "replaygain_track_gain";
    for (const char* p = s16; *p; p++) { u += *p; u += '\0'; }
    u += '\0'; u += '\0'; u += (char)0xff; u += (char)0xfe;
    const char* v16 = "+1.50 dB";
    for (const char* p = v16; *p; p++) { u += *p; u += '\0'; }
    Str tag2 = Tag23(Frame23("TXXX", u));
    Tags t6;
    ReadTagsV2((const unsigned char*)tag2.c_str(), tag2.size(), t6);
    CHECK(t6.hasGain && t6.gainCb == 150);

    Str other; other += '\0'; other += "MusicBrainz Album Id"; other += '\0'; other += "abc";
    Str tag3 = Tag23(Frame23("TXXX", other));
    Tags t7;
    ReadTagsV2((const unsigned char*)tag3.c_str(), tag3.size(), t7);
    CHECK(!t7.hasGain);

    TEST_DONE("level");
}
