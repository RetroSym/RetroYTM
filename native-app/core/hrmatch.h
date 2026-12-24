// hrmatch.h: Hi-Res Streaming Mode, matching a YouTube Music song to the same recording at a
// lossless provider. Portable C++98, host tested in tests/test_hrmatch.cpp.
//
// Order of trust: an equal ISRC (with a sane duration), then title + artist + duration, then album.
// A different version (live, remix, acoustic, instrumental, karaoke, cover, sped up / slowed,
// demo, edits) is never accepted, and nothing is accepted without the artist and the title.
#ifndef YT_HRMATCH_H
#define YT_HRMATCH_H
#include "ytstr.h"
#include "hrquality.h"

namespace yt {
namespace hr {

// What we know about the YouTube Music song.
struct TrackRef {
    Str title, artist, album;   // UTF-8 as YouTube Music shows them
    Str isrc;                   // from an identification step (MusicBrainz), may be empty
    Vec<Str> altIsrcs;          // more ISRCs of the same recording (re-issues carry their own)
    unsigned durMs;             // 0 = unknown
    TrackRef() : durMs(0) {}
};

// One recording a provider offers.
struct Candidate {
    Str provider;               // provider key ("archive", "tidal", ...)
    Str id;                     // provider's id for the recording / file
    Str title, artist, album, isrc;
    unsigned durMs;
    Str license;                // licence URL for openly licensed sources
    Vec<AudioFormat> formats;   // offers for this recording (claimed until probed)
    Str streamRef;              // provider-specific: what StreamRequest needs (file URL path, ...)
    bool canStream;             // false: the provider lists it but gives no playback to this app
    Str note;                   // why canStream is false
    int score;                  // filled by Score / Rank
    Str why;                    // short reason for the score (log)
    Candidate() : durMs(0), canStream(true), score(0) {}
};

enum VersionFlag {
    VLive = 1, VRemix = 2, VAcoustic = 4, VInstrumental = 8, VKaraoke = 16, VCover = 32,
    VSpeed = 64,      // sped up / slowed / nightcore / reverb
    VDemo = 128, VEdit = 256 /* radio edit, extended, clean / explicit edit */, VRemaster = 512,
    VOrchestral = 1024, VAcapella = 2048
};

// Lower-case ASCII, punctuation to spaces, single spaces, accents kept as bytes.
Str NormText(const Str& s);
// Title without bracketed / dashed decorations: "(Official Video)", "[Lyrics]", "(feat. X)",
// "- Remastered 2011", "(Live at ...)" -> "skyfall". Version words are reported by VersionFlags.
Str NormTitle(const Str& aTitle, const Str& aArtist);
unsigned VersionFlags(const Str& aTitle);
// "Artist - Topic", "A, B & C", "A feat. B" -> list of normalised artist names.
void SplitArtists(const Str& aArtist, Vec<Str>& aOut);
// ISO 8601 duration "PT3M45S" -> ms (0 on failure); "245.6" or "4:05" seconds -> ms.
unsigned ParseIsoDurationMs(const Str& s);
unsigned ParseSecondsMs(const Str& s);
// "usrc17607839", "US-RC1-76-07839" -> "USRC17607839"; empty when not 12 chars.
Str NormIsrc(const Str& s);

// 0..100, or -1 when the candidate must not be played for this song. aWhy: short reason.
int Score(const TrackRef& aRef, const Candidate& aCand, Str* aWhy);
const int kMatchAccept = 70;   // accepted at or above this (an ISRC match scores 100)

// Scores every candidate, drops rejected ones and the ones below kMatchAccept, sorts the rest
// best first (score, then the best format for aTier). Returns how many are left.
size_t Rank(const TrackRef& aRef, Vec<Candidate>& aCands, int aTier);

}  // namespace hr
}  // namespace yt
#endif
