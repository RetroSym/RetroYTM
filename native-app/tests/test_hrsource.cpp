// Host test for core/hrsource.cpp: request builders, parsers (fixtures in the documented JSON
// shapes of MusicBrainz, the Internet Archive and the TIDAL catalogue API) and the resolver flow:
// identify -> search -> detail -> rank -> pick -> reject -> fallback reason.
#include "check.h"
#include "../core/hrsource.h"
#include <stdio.h>

using namespace yt::hr;

static const char* kMb =
    "{\"created\":\"2026-12-24T00:00:00Z\",\"count\":3,\"offset\":0,\"recordings\":["
    "{\"id\":\"r1\",\"score\":100,\"title\":\"Hallelujah\",\"length\":242000,"
    " \"artist-credit\":[{\"name\":\"Kimiko Ishizaka\",\"artist\":{\"id\":\"a1\",\"name\":\"Kimiko Ishizaka\"}}],"
    " \"isrcs\":[\"DEA621300101\",\"dea621300102\"],"
    " \"releases\":[{\"id\":\"rel1\",\"title\":\"Open Songs\"}]},"
    "{\"id\":\"r2\",\"score\":95,\"title\":\"Hallelujah (Live)\",\"length\":250000,"
    " \"artist-credit\":[{\"name\":\"Kimiko Ishizaka\"}],\"isrcs\":[\"DEA621300999\"]},"
    "{\"id\":\"r3\",\"score\":60,\"title\":\"Hallelujah\",\"length\":242000,"
    " \"artist-credit\":[{\"name\":\"Someone Else\"}],\"isrcs\":[\"USXXX0000001\"]}]}";

static const char* kIaSearch =
    "{\"responseHeader\":{\"status\":0},\"response\":{\"numFound\":3,\"start\":0,\"docs\":["
    "{\"identifier\":\"open-songs-2013\",\"title\":\"Open Songs\",\"creator\":\"Kimiko Ishizaka\","
    " \"licenseurl\":\"https://creativecommons.org/publicdomain/zero/1.0/\"},"
    "{\"identifier\":\"bootleg-123\",\"title\":\"Bootleg\",\"creator\":\"Kimiko Ishizaka\"},"
    "{\"identifier\":\"live-2014\",\"title\":\"Live in Berlin\",\"creator\":[\"Kimiko Ishizaka\"],"
    " \"licenseurl\":\"http://creativecommons.org/licenses/by-sa/4.0/\"}]}}";

static const char* kIaMeta1 =
    "{\"created\":1,\"d1\":\"ia600001.us.archive.org\",\"dir\":\"/12/items/open-songs-2013\","
    "\"server\":\"ia800001.us.archive.org\",\"metadata\":{\"identifier\":\"open-songs-2013\","
    "\"title\":\"Open Songs\",\"creator\":\"Kimiko Ishizaka\","
    "\"licenseurl\":\"https://creativecommons.org/publicdomain/zero/1.0/\"},\"files\":["
    "{\"name\":\"01 Hallelujah.flac\",\"source\":\"original\",\"format\":\"24bit Flac\",\"size\":\"84700000\","
    " \"length\":\"242.1\",\"title\":\"Hallelujah\",\"creator\":\"Kimiko Ishizaka\",\"track\":\"1\"},"
    "{\"name\":\"16bit/01 Hallelujah.flac\",\"source\":\"derivative\",\"format\":\"Flac\",\"size\":\"25000000\","
    " \"length\":\"242.1\",\"title\":\"Hallelujah\"},"
    "{\"name\":\"01 Hallelujah.mp3\",\"source\":\"derivative\",\"format\":\"VBR MP3\",\"size\":\"8000000\","
    " \"length\":\"242.1\",\"title\":\"Hallelujah\"},"
    "{\"name\":\"02 Other Song.flac\",\"source\":\"original\",\"format\":\"24bit Flac\",\"size\":\"60000000\","
    " \"length\":\"180.0\",\"title\":\"Other Song\"},"
    "{\"name\":\"03 Hidden.flac\",\"format\":\"Flac\",\"private\":\"true\",\"title\":\"Hallelujah\"}]}";

static const char* kIaMeta2 =
    "{\"server\":\"ia800002.us.archive.org\",\"dir\":\"/3/items/live-2014\",\"metadata\":{\"title\":\"Live in Berlin\","
    "\"creator\":\"Kimiko Ishizaka\",\"licenseurl\":\"http://creativecommons.org/licenses/by-sa/4.0/\"},\"files\":["
    "{\"name\":\"t01.flac\",\"format\":\"Flac\",\"size\":\"30000000\",\"length\":\"4:10\","
    " \"title\":\"Hallelujah (Live)\"}]}";

static const char* kTidalTok = "{\"access_token\":\"tok123\",\"token_type\":\"Bearer\",\"expires_in\":86400}";
static const char* kTidal =
    "{\"data\":[{\"id\":\"999\",\"type\":\"tracks\",\"attributes\":{\"title\":\"Hallelujah\","
    "\"isrc\":\"DEA621300101\",\"duration\":\"PT4M2S\",\"mediaTags\":[\"LOSSLESS\",\"HIRES_LOSSLESS\"]}}]}";

struct Fake {
    const char* prefix;
    int http;
    const char* body;
};

static int Serve(const HttpReq& r, const Fake* aFakes, int aN, const char** aBody)
{
    for (int i = 0; i < aN; i++)
        if (r.url.find(aFakes[i].prefix) == 0) { *aBody = aFakes[i].body; return aFakes[i].http; }
    *aBody = "";
    return 404;
}

static int Run(Resolver& res, const Fake* f, int n, yt::Vec<yt::Str>* urls)
{
    HttpReq q;
    int steps = 0;
    while (res.Next(q) && steps < 50) {
        if (urls) urls->push_back(q.url);
        const char* body;
        int http = Serve(q, f, n, &body);
        res.Feed(0, http, body, strlen(body));
        steps++;
    }
    return steps;
}

static TrackRef Ref()
{
    TrackRef r;
    r.title = "Hallelujah";
    r.artist = "Kimiko Ishizaka";
    r.album = "Open Songs";
    r.durMs = 242000;
    return r;
}

int main()
{
    CHECK_EQ(UrlEncode("a b&c/\xC3\xA9"), "a%20b%26c%2F%C3%A9");
    CHECK_EQ(Base64("id:secret"), "aWQ6c2VjcmV0");
    CHECK_EQ(Base64("a"), "YQ==");
    CHECK_EQ(Base64("ab"), "YWI=");
    CHECK(ArchiveProvider::LicenceOk("https://creativecommons.org/licenses/by/4.0/"));
    CHECK(ArchiveProvider::LicenceOk("http://creativecommons.org/publicdomain/mark/1.0/"));
    CHECK(!ArchiveProvider::LicenceOk(""));
    CHECK(!ArchiveProvider::LicenceOk("https://example.com/all-rights-reserved"));

    // MusicBrainz request + parse
    {
        TrackRef r = Ref();
        HttpReq q;
        CHECK(MbSearchReq(r, "RetroYTM/0.3 ( https://github.com/RetroSym/RetroYTM )", q));
        CHECK(q.url.find("https://musicbrainz.org/ws/2/recording?query=") == 0);
        CHECK(q.url.find("dur%3A%5B237000%20TO%20247000%5D") != yt::Str::npos);
        CHECK(q.headers.find("User-Agent: RetroYTM/0.3") == 0);
        CHECK(MbParse(kMb, strlen(kMb), r) == 1);     // the live take and the other artist are not it
        CHECK_EQ(r.isrc, "DEA621300101");
        CHECK(r.altIsrcs.size() == 1);
        CHECK_EQ(r.altIsrcs[0], "DEA621300102");
        CHECK(MbParse("not json", 8, r) == 0);
    }
    // Internet Archive builders / parsers
    {
        ArchiveProvider ia;
        TrackRef r = Ref();
        HttpReq q;
        CHECK(ia.SearchReq(r, q));
        CHECK(q.url.find("https://archive.org/advancedsearch.php?q=") == 0);
        CHECK(q.url.find("licenseurl") != yt::Str::npos);
        yt::Vec<Candidate> hits;
        bool detail = false;
        CHECK(ia.ParseSearch(r, kIaSearch, strlen(kIaSearch), hits, detail));
        CHECK(detail);
        CHECK(hits.size() == 2);                       // the item with no licence is dropped
        CHECK(ia.DetailReq(hits[0], q));
        CHECK_EQ(q.url, "https://archive.org/metadata/open-songs-2013");
        yt::Vec<Candidate> files;
        CHECK(ia.ParseDetail(r, hits[0], kIaMeta1, strlen(kIaMeta1), files));
        CHECK(files.size() == 2);                      // Hallelujah (2 offers) + Other Song; mp3 / private skipped
        CHECK_EQ(files[0].title, "Hallelujah");
        CHECK(files[0].formats.size() == 2);
        CHECK(files[0].formats[0].bits == 24 && files[0].formats[1].bits == 0);
        CHECK(files[0].durMs == 242100);
        CHECK(files[0].formats[0].kbps == 2798);
        HttpReq sq;
        CHECK(ia.StreamReq(files[0], files[0].formats[0], sq));
        CHECK_EQ(sq.url, "https://ia800001.us.archive.org/12/items/open-songs-2013/01%20Hallelujah.flac");
        CHECK(ia.StreamReq(files[0], files[0].formats[1], sq));
        CHECK_EQ(sq.url, "https://ia800001.us.archive.org/12/items/open-songs-2013/16bit/01%20Hallelujah.flac");
    }
    // TIDAL: needs keys; with keys: token, ISRC look-up, catalogue only
    {
        ProviderKeys none;
        TidalCatalogue t0(none);
        CHECK(t0.Access() == AccessNeedsKey);
        HttpReq q;
        CHECK(!t0.TokenReq(q));
        ProviderKeys k;
        k.tidalClientId = "id";
        k.tidalClientSecret = "secret";
        TidalCatalogue t(k);
        CHECK(t.Access() == AccessCatalogueOnly);
        CHECK(t.TokenReq(q) && q.post);
        CHECK(q.headers.find("Authorization: Basic aWQ6c2VjcmV0") == 0);
        CHECK_EQ(q.body, "grant_type=client_credentials");
        CHECK(t.ParseToken(200, kTidalTok, strlen(kTidalTok)));
        TrackRef r = Ref();
        CHECK(!t.SearchReq(r, q));                     // no ISRC: no look-up
        r.isrc = "DEA621300101";
        CHECK(t.SearchReq(r, q));
        CHECK(q.url.find("filter%5Bisrc%5D=DEA621300101") != yt::Str::npos);
        CHECK(q.headers.find("Bearer tok123") != yt::Str::npos);
        yt::Vec<Candidate> c;
        bool detail = true;
        CHECK(t.ParseSearch(r, kTidal, strlen(kTidal), c, detail) && !detail);
        CHECK(c.size() == 1 && !c[0].canStream && c[0].durMs == 242000);
        CHECK(c[0].formats.size() == 2 && c[0].formats[0].bits == 24);
        HttpReq sq;
        CHECK(!t.StreamReq(c[0], c[0].formats[0], sq));
    }

    // resolver end to end
    Fake fakes[] = {
        { "https://musicbrainz.org/", 200, kMb },
        { "https://archive.org/advancedsearch.php", 200, kIaSearch },
        { "https://archive.org/metadata/open-songs-2013", 200, kIaMeta1 },
        { "https://archive.org/metadata/live-2014", 200, kIaMeta2 },
        { "https://auth.tidal.com/", 200, kTidalTok },
        { "https://openapi.tidal.com/", 200, kTidal },
    };
    const int nf = sizeof(fakes) / sizeof(fakes[0]);
    {
        ProviderKeys k;
        k.tidalClientId = "id"; k.tidalClientSecret = "secret";
        ArchiveProvider ia;
        TidalCatalogue tidal(k);
        QobuzStub qobuz(k);
        Resolver res;
        res.AddProvider(&ia);
        res.AddProvider(&tidal);
        res.AddProvider(&qobuz);
        res.Start(Ref(), TierHighest, true);
        yt::Vec<yt::Str> urls;
        int steps = Run(res, fakes, nf, &urls);
        CHECK(steps == 6);                             // mb, ia search, 2 details, tidal token, tidal isrc
        CHECK(res.Found());
        CHECK_EQ(res.Best().provider, "archive");
        CHECK_EQ(res.Best().title, "Hallelujah");
        CHECK(res.Best().score == 70 + 30 || res.Best().score >= kMatchAccept);
        CHECK(res.BestFormat().bits == 24);            // Highest: the 24-bit offer
        HttpReq sq;
        CHECK(res.StreamRequest(sq));
        CHECK(sq.url.find("/01%20Hallelujah.flac") != yt::Str::npos);
        bool qobuzNote = false, tidalNote = false;
        for (size_t i = 0; i < res.Notes().size(); i++) {
            if (res.Notes()[i].find("Qobuz") == 0) qobuzNote = true;
            if (res.Notes()[i].find("TIDAL has a Hi-Res") == 0) tidalNote = true;
        }
        CHECK(qobuzNote && tidalNote);
        // the stream check says the 24-bit file is not FLAC: the 16-bit offer of the same file is next
        CHECK(res.Reject("not a FLAC stream"));
        CHECK(res.Found() && res.BestFormat().bits == 0);
        CHECK(res.StreamRequest(sq));
        CHECK(sq.url.find("/16bit/01%20Hallelujah.flac") != yt::Str::npos);
        // that one fails too: nothing left (the live take is never used for the studio song)
        CHECK(!res.Reject("HTTP 403"));
        CHECK(!res.Found());
        CHECK(res.Why().find("not genuine lossless") != yt::Str::npos);
        for (size_t i = 0; i < res.Log().size(); i++) printf("  log: %s\n", res.Log()[i].c_str());
    }
    // a song nobody has: honest reason, catalogue notes, no unrelated recording
    {
        ArchiveProvider ia;
        ProviderKeys none;
        TidalCatalogue tidal(none);
        Resolver res;
        res.AddProvider(&ia);
        res.AddProvider(&tidal);
        TrackRef r;
        r.title = "Skyfall"; r.artist = "Adele"; r.durMs = 286000;
        Fake empty[] = {
            { "https://musicbrainz.org/", 200, "{\"recordings\":[]}" },
            { "https://archive.org/advancedsearch.php", 200, "{\"response\":{\"numFound\":0,\"docs\":[]}}" },
        };
        res.Start(r, TierMedium, true);
        Run(res, empty, 2, 0);
        CHECK(!res.Found());
        CHECK(res.Why().find("Hi-Res is not available for this song") == 0);
        bool tidalKeyNote = false;
        for (size_t i = 0; i < res.Notes().size(); i++)
            if (res.Notes()[i].find("developer.tidal.com") != yt::Str::npos) tidalKeyNote = true;
        CHECK(tidalKeyNote);
    }
    // network down: every step fails, the resolver still ends, nothing found
    {
        ArchiveProvider ia;
        Resolver res;
        res.AddProvider(&ia);
        res.Start(Ref(), TierLow, true);
        HttpReq q;
        int steps = 0;
        while (res.Next(q) && steps < 20) { res.Feed(-14, 0, "", 0); steps++; }
        CHECK(steps == 2);
        CHECK(!res.Found());
    }
    // only the live take exists: a studio request must not play it
    {
        ArchiveProvider ia;
        Resolver res;
        res.AddProvider(&ia);
        Fake liveOnly[] = {
            { "https://archive.org/advancedsearch.php", 200, kIaSearch },
            { "https://archive.org/metadata/live-2014", 200, kIaMeta2 },
        };
        res.Start(Ref(), TierHighest, false);
        Run(res, liveOnly, 2, 0);
        CHECK(!res.Found());
    }
    TEST_DONE("hrsource");
}
