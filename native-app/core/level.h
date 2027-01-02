// level.h: volume levelling (quiet and loud songs at a similar level). Header only, portable.
//
// Sources of a song's loudness:
//   - ReplayGain tags in files on the phone: REPLAYGAIN_TRACK_GAIN ("-6.54 dB") in FLAC / Ogg
//     Vorbis comments and in an ID3v2 TXXX frame (MP3); R128_TRACK_GAIN (Opus, Q7.8 dB
//     relative to -23 LUFS). ReplayGain 2 aims at -18 LUFS.
//   - streamed songs: the service's loudnessDb (how much louder than its -14 LUFS reference).
// Both are turned into one "level" in 1/100 dB towards a -14 LUFS target. The app only ever
// lowers a song (the phone's players cannot go above full volume without clipping), and by at
// most kMaxCutCb, so quiet songs stay as they are and very loud ones come down to them.
#ifndef YT_LEVEL_H
#define YT_LEVEL_H

#include <math.h>
#include <stddef.h>

namespace yt {

enum { kLevelNone = -0x7fffffff };          // no loudness known: play as it is
enum { kMaxCutCb = 1200 };                  // never lower a song by more than 12 dB

// "-6.54 dB", " +2.1dB", "3" -> 1/100 dB. Leading spaces allowed, text after the number is
// ignored. false when there is no number.
inline bool ParseGainDb(const char* s, size_t n, int& outCb)
{
    size_t i = 0;
    while (i < n && (s[i] == ' ' || s[i] == '\t')) i++;
    bool neg = false;
    if (i < n && (s[i] == '-' || s[i] == '+')) { neg = s[i] == '-'; i++; }
    long whole = 0;
    int digits = 0;
    while (i < n && s[i] >= '0' && s[i] <= '9') {
        if (whole < 100000) whole = whole * 10 + (s[i] - '0');
        i++; digits++;
    }
    long frac = 0;
    int fd = 0;
    if (i < n && (s[i] == '.' || s[i] == ',')) {
        i++;
        while (i < n && s[i] >= '0' && s[i] <= '9') {
            if (fd < 3) { frac = frac * 10 + (s[i] - '0'); fd++; }
            i++; digits++;
        }
    }
    if (!digits) return false;
    while (fd < 3) { frac *= 10; fd++; }            // thousandths
    long cb = whole * 100 + (frac + 5) / 10;        // rounded to 1/100 dB
    if (cb > 100000) cb = 100000;
    outCb = (int)(neg ? -cb : cb);
    return true;
}

// R128_TRACK_GAIN text (a signed integer in 1/256 dB, relative to -23 LUFS) -> ReplayGain
// (-18 LUFS) in 1/100 dB.
inline bool ParseR128Gain(const char* s, size_t n, int& outRgCb)
{
    size_t i = 0;
    while (i < n && s[i] == ' ') i++;
    bool neg = false;
    if (i < n && (s[i] == '-' || s[i] == '+')) { neg = s[i] == '-'; i++; }
    long v = 0;
    int digits = 0;
    while (i < n && s[i] >= '0' && s[i] <= '9') { if (v < 10000000) v = v * 10 + (s[i] - '0'); i++; digits++; }
    if (!digits) return false;
    if (neg) v = -v;
    long cb = v * 100 / 256;
    outRgCb = (int)(cb - 500);                      // -23 LUFS target -> -18 LUFS: 5 dB quieter
    return true;
}

// ReplayGain (towards -18 LUFS) -> level towards -14 LUFS
inline int LevelFromReplayGain(int rgCb) { return rgCb + 400; }

// the service's loudnessDb in 1/100 dB (positive = louder than -14 LUFS) -> level
inline int LevelFromServiceLoudness(int loudCb) { return -loudCb; }

// level -> volume factor in 1/1000 (1000 = as it is): only lowers, at most kMaxCutCb
inline int LevelFactorPm(int levelCb)
{
    if (levelCb == kLevelNone || levelCb >= 0) return 1000;
    if (levelCb < -kMaxCutCb) levelCb = -kMaxCutCb;
    double f = pow(10.0, (double)levelCb / 2000.0);  // amplitude: 20 dB per decade
    int pm = (int)(f * 1000.0 + 0.5);
    return pm < 1 ? 1 : pm;
}

}
#endif
