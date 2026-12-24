// Host test for core/hrmatch.cpp: matching accuracy (same recording yes, other versions no).
#include "check.h"
#include "../core/hrmatch.h"

using namespace yt::hr;

static TrackRef R(const char* t, const char* a, const char* al, unsigned durMs, const char* isrc = "")
{
    TrackRef r;
    r.title = t; r.artist = a; r.album = al; r.durMs = durMs; r.isrc = isrc;
    return r;
}
static Candidate C(const char* t, const char* a, const char* al, unsigned durMs, const char* isrc = "")
{
    Candidate c;
    c.title = t; c.artist = a; c.album = al; c.durMs = durMs; c.isrc = isrc;
    c.provider = "test";
    AudioFormat f; f.codec = CodecFlac; f.bits = 24; f.rate = 96000;
    c.formats.push_back(f);
    return c;
}
static int S(const TrackRef& r, const Candidate& c) { return Score(r, c, 0); }

int main()
{
    // normalising
    CHECK_EQ(NormText("  Don't Stop  Me Now! "), "dont stop me now");
    CHECK_EQ(NormText("Simon & Garfunkel"), "simon and garfunkel");
    CHECK_EQ(NormTitle("Adele - Skyfall (Official Lyric Video)", "Adele"), "skyfall");
    CHECK_EQ(NormTitle("Skyfall", "Adele"), "skyfall");
    CHECK_EQ(NormTitle("Bohemian Rhapsody - Remastered 2011", "Queen"), "bohemian rhapsody");
    CHECK_EQ(NormTitle("Stay (feat. Justin Bieber)", "The Kid LAROI"), "stay");
    CHECK_EQ(NormTitle("Stay feat. Justin Bieber", "The Kid LAROI"), "stay");
    CHECK_EQ(NormTitle("Part 1 - The Beginning", "X"), "part 1 the beginning");   // not a decoration
    CHECK(VersionFlags("Skyfall (Live at the Royal Albert Hall)") & VLive);
    CHECK(VersionFlags("Live Forever") == 0);                     // a title word, not a version
    CHECK(VersionFlags("Levitating (Remix) [feat. DaBaby]") & VRemix);
    CHECK(VersionFlags("Song - Acoustic") & VAcoustic);
    CHECK(VersionFlags("Song (Sped Up)") & VSpeed);
    CHECK(VersionFlags("Song (Instrumental)") & VInstrumental);
    CHECK(VersionFlags("Song (Karaoke Version)") & VKaraoke);
    CHECK(VersionFlags("Song (Radio Edit)") & VEdit);
    CHECK(VersionFlags("Song - Remastered 2009") & VRemaster);
    CHECK(VersionFlags("Song (Original Mix)") == 0);
    CHECK(VersionFlags("Song (Official Video)") == 0);
    yt::Vec<yt::Str> arts;
    SplitArtists("Daft Punk, Pharrell Williams & Nile Rodgers", arts);
    CHECK(arts.size() >= 3);
    CHECK_EQ(arts[0], "daft punk");
    SplitArtists("Adele - Topic", arts);
    CHECK_EQ(arts[0], "adele");

    CHECK(ParseIsoDurationMs("PT4M46S") == 286000);
    CHECK(ParseIsoDurationMs("PT3M5.5S") == 185500);
    CHECK(ParseIsoDurationMs("PT1H2M3S") == 3723000);
    CHECK(ParseIsoDurationMs("4M") == 0);
    CHECK(ParseSecondsMs("286.53") == 286530);
    CHECK(ParseSecondsMs("4:46") == 286000);
    CHECK(ParseSecondsMs("1:02:03") == 3723000);
    CHECK(ParseSecondsMs("abc") == 0);
    CHECK_EQ(NormIsrc("gb-bks-12-00164"), "GBBKS1200164");
    CHECK_EQ(NormIsrc("GBBKS1200164"), "GBBKS1200164");
    CHECK_EQ(NormIsrc("GBBKS120016"), "");
    CHECK_EQ(NormIsrc("12BKS1200164"), "");

    TrackRef sky = R("Skyfall", "Adele", "Skyfall", 286000);
    // exact ISRC wins
    {
        TrackRef r = sky; r.isrc = "GBBKS1200164";
        CHECK(S(r, C("Skyfall (Full Length)", "Adele", "", 286500, "GBBKS1200164")) == 100);
        // ISRC equal but the length is far off: bad data, not accepted
        CHECK(S(r, C("Skyfall", "Adele", "", 200000, "GBBKS1200164")) < 0);
        // an alternative ISRC of the same recording
        r.altIsrcs.push_back("GBBKS1200999");
        CHECK(S(r, C("Skyfall", "Adele", "", 286000, "GBBKS1200999")) == 100);
        // another ISRC: still possible by title, but marked down
        int s = S(r, C("Skyfall", "Adele", "Skyfall", 286000, "USXXX1200001"));
        CHECK(s > 0 && s < 100);
    }
    // title + artist + length
    CHECK(S(sky, C("Skyfall", "Adele", "Skyfall", 286400)) >= kMatchAccept);
    CHECK(S(sky, C("Skyfall", "Adele", "Other Album", 290500)) >= kMatchAccept);
    CHECK(S(sky, C("Skyfall", "Adele", "", 0)) >= kMatchAccept);   // length unknown: title+artist
    // wrong artist, wrong song, wrong length
    CHECK(S(sky, C("Skyfall", "Skyfall Tribute Band", "", 286000)) < 0);
    CHECK(S(sky, C("Rolling in the Deep", "Adele", "21", 286000)) < 0);
    CHECK(S(sky, C("Skyfall", "Adele", "", 330000)) < 0);
    // other versions are never the same recording
    CHECK(S(sky, C("Skyfall (Live)", "Adele", "Live at the Royal Albert Hall", 287000)) < 0);
    CHECK(S(sky, C("Skyfall (Instrumental)", "Adele", "", 286000)) < 0);
    CHECK(S(sky, C("Skyfall - Acoustic", "Adele", "", 286000)) < 0);
    CHECK(S(sky, C("Skyfall (Karaoke Version)", "Adele", "", 286000)) < 0);
    CHECK(S(sky, C("Skyfall (Sped Up)", "Adele", "", 286000)) < 0);
    // the YouTube side asked for a live version: only live matches
    {
        TrackRef live = R("Skyfall (Live at the Royal Albert Hall)", "Adele", "", 287000);
        CHECK(S(live, C("Skyfall (Live)", "Adele", "", 287500)) >= kMatchAccept);
        CHECK(S(live, C("Skyfall", "Adele", "Skyfall", 286000)) < 0);
    }
    // video-style title and "Artist - Topic"
    CHECK(S(R("Adele - Skyfall (Official Lyric Video)", "Adele", "", 288000), C("Skyfall", "Adele", "", 286000)) >=
          kMatchAccept);
    CHECK(S(R("Skyfall", "Adele - Topic", "", 286000), C("Skyfall", "Adele", "", 286000)) >= kMatchAccept);
    // featured artists on either side
    CHECK(S(R("Get Lucky (feat. Pharrell Williams & Nile Rodgers)", "Daft Punk", "Random Access Memories", 369000),
            C("Get Lucky", "Daft Punk, Pharrell Williams, Nile Rodgers", "Random Access Memories", 369600)) >= kMatchAccept);
    CHECK(S(R("Bohemian Rhapsody", "Queen", "A Night at the Opera", 354000),
            C("Bohemian Rhapsody - Remastered 2011", "Queen", "A Night At The Opera (2011 Remaster)", 355000)) >=
          kMatchAccept);
    // a remaster is soft: still accepted but below the plain one
    {
        TrackRef q = R("Bohemian Rhapsody", "Queen", "A Night at the Opera", 354000);
        CHECK(S(q, C("Bohemian Rhapsody", "Queen", "A Night at the Opera", 354000)) >
              S(q, C("Bohemian Rhapsody - Remastered 2011", "Queen", "A Night at the Opera", 354000)));
    }
    // "The Beatles" vs "Beatles"
    CHECK(S(R("Let It Be", "The Beatles", "", 243000), C("Let It Be", "Beatles", "", 243500)) >= kMatchAccept);
    // empty sides
    CHECK(S(R("", "Adele", "", 0), C("Skyfall", "Adele", "", 0)) < 0);
    CHECK(S(R("Skyfall", "", "", 286000), C("Skyfall", "Adele", "", 286000)) < 0);

    // Rank: rejects dropped, ISRC first, then score, then best format for the tier
    {
        TrackRef r = sky; r.isrc = "GBBKS1200164";
        yt::Vec<Candidate> v;
        v.push_back(C("Skyfall (Live)", "Adele", "", 287000));
        v.push_back(C("Skyfall", "Adele", "", 289000));
        v.push_back(C("Skyfall", "Adele", "", 286000, "GBBKS1200164"));
        Candidate hi = C("Skyfall", "Adele", "", 289000);
        hi.formats[0].rate = 192000;
        v.push_back(hi);
        v.push_back(C("Rolling in the Deep", "Adele", "", 286000));
        size_t n = Rank(r, v, TierHighest);
        CHECK(n == 3);
        CHECK(v[0].score == 100);
        CHECK(v[1].formats[0].rate == 192000);   // same score: the better format first
        CHECK(v[2].formats[0].rate == 96000);
    }
    TEST_DONE("hrmatch");
}
