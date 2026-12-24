// hrsource.cpp: see hrsource.h.
#include "hrsource.h"
#include "json.h"
#include <stdio.h>

namespace yt {
namespace hr {

// ------------------------------------------------------------------ helpers
Str UrlEncode(const Str& s)
{
    static const char kHex[] = "0123456789ABCDEF";
    Str o;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char)s[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
            c == '.' || c == '~') {
            o += (char)c;
        } else {
            o += '%';
            o += kHex[c >> 4];
            o += kHex[c & 15];
        }
    }
    return o;
}

// URL path segment: like UrlEncode but keeps '/' (file names inside item folders)
static Str PathEncode(const Str& s)
{
    Str o;
    size_t i = 0;
    while (i <= s.size()) {
        size_t j = s.find('/', i);
        if (j == Str::npos) j = s.size();
        if (i > 0) o += '/';
        o += UrlEncode(s.substr(i, j - i));
        i = j + 1;
        if (j == s.size()) break;
    }
    return o;
}

Str Base64(const Str& s)
{
    static const char kB[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    Str o;
    size_t i = 0;
    while (i + 2 < s.size()) {
        unsigned v = ((unsigned char)s[i] << 16) | ((unsigned char)s[i + 1] << 8) | (unsigned char)s[i + 2];
        o += kB[(v >> 18) & 63]; o += kB[(v >> 12) & 63]; o += kB[(v >> 6) & 63]; o += kB[v & 63];
        i += 3;
    }
    if (i + 1 == s.size()) {
        unsigned v = (unsigned char)s[i] << 16;
        o += kB[(v >> 18) & 63]; o += kB[(v >> 12) & 63]; o += "==";
    } else if (i + 2 == s.size()) {
        unsigned v = ((unsigned char)s[i] << 16) | ((unsigned char)s[i + 1] << 8);
        o += kB[(v >> 18) & 63]; o += kB[(v >> 12) & 63]; o += kB[(v >> 6) & 63]; o += '=';
    }
    return o;
}

static Str NoQuotes(const Str& s)
{
    Str o;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (c == '"' || c == '\\') o += ' ';
        else o += c;
    }
    return o;
}

// first credited artist as written ("A, B & C" -> "A")
static Str FirstArtist(const Str& aArtist)
{
    Str a = aArtist;
    size_t t = a.find(" - Topic");
    if (t != Str::npos) a = a.substr(0, t);
    static const char* kCut[] = { ",", " & ", " feat", " ft.", " x ", " with ", ";" };
    for (size_t k = 0; k < sizeof(kCut) / sizeof(kCut[0]); k++) {
        size_t at = a.find(kCut[k]);
        if (at != Str::npos && at > 0) a = a.substr(0, at);
    }
    return a;
}

// a JSON value that may be a string or an array of strings
static Str StrOrFirst(const Json& j)
{
    if (j.isStr()) return j.str();
    if (j.isArr() && j.size() > 0 && j.at(0).isStr()) return j.at(0).str();
    return Str();
}

static bool Contains(const Str& s, const char* p) { return s.find(p) != Str::npos; }

static Str Lower(const Str& s)
{
    Str o(s);
    for (size_t i = 0; i < o.size(); i++)
        if (o[i] >= 'A' && o[i] <= 'Z') o[i] = (char)(o[i] - 'A' + 'a');
    return o;
}

// ------------------------------------------------------------------ MusicBrainz
bool MbSearchReq(const TrackRef& aRef, const Str& aUserAgent, HttpReq& aOut)
{
    if (aRef.title.empty() || aRef.artist.empty()) return false;
    Str title = NormTitle(aRef.title, aRef.artist);
    Str q = "recording:\"" + NoQuotes(title) + "\" AND artist:\"" + NoQuotes(FirstArtist(aRef.artist)) + "\"";
    if (aRef.durMs > 0) {
        char b[64];
        unsigned lo = aRef.durMs > 5000 ? aRef.durMs - 5000 : 0;
        sprintf(b, " AND dur:[%u TO %u]", lo, aRef.durMs + 5000);
        q += b;
    }
    aOut = HttpReq();
    aOut.url = "https://musicbrainz.org/ws/2/recording?query=" + UrlEncode(q) + "&fmt=json&limit=8";
    aOut.headers = "User-Agent: " + aUserAgent + "\r\nAccept: application/json";
    return true;
}

int MbParse(const char* aBody, size_t aLen, TrackRef& aRef)
{
    Json j;
    if (!Json::parse(aBody, aLen, j)) return 0;
    const Json& recs = j.get("recordings");
    int found = 0;
    for (size_t i = 0; i < recs.size(); i++) {
        const Json& r = recs.at(i);
        if (r.get("score").toInt() < 90) continue;
        Candidate c;
        c.title = r.get("title").str();
        const Json& ac = r.get("artist-credit");
        for (size_t k = 0; k < ac.size(); k++) {
            const Json& e = ac.at(k);
            Str n = e.get("name").str();
            if (n.empty()) n = e.path("artist.name").str();
            c.artist += n;
            Str jp = e.get("joinphrase").str();
            c.artist += jp.empty() && k + 1 < ac.size() ? Str(", ") : jp;
        }
        c.durMs = (unsigned)r.get("length").toInt();
        Str why;
        TrackRef plain = aRef;
        plain.isrc.clear();
        plain.altIsrcs.clear();
        plain.album.clear();
        if (Score(plain, c, &why) < kMatchAccept) continue;
        if (c.durMs == 0 && aRef.durMs > 0) continue;   // MusicBrainz must confirm the length too
        const Json& is = r.get("isrcs");
        bool any = false;
        for (size_t k = 0; k < is.size(); k++) {
            Str v = NormIsrc(is.at(k).str());
            if (v.empty()) continue;
            any = true;
            if (aRef.isrc.empty()) { aRef.isrc = v; continue; }
            if (v == aRef.isrc) continue;
            bool have = false;
            for (size_t m = 0; m < aRef.altIsrcs.size(); m++) if (aRef.altIsrcs[m] == v) have = true;
            if (!have && aRef.altIsrcs.size() < 16) aRef.altIsrcs.push_back(v);
        }
        if (any) found++;
    }
    return found;
}

// ------------------------------------------------------------------ Internet Archive
Str ArchiveProvider::AccessNote() const
{
    return Str("Works now, no account. Plays only openly licensed (Creative Commons, public domain) "
               "recordings, so most chart songs are not there.");
}

bool ArchiveProvider::LicenceOk(const Str& aUrl)
{
    Str u = Lower(aUrl);
    return Contains(u, "creativecommons.org/licenses/") || Contains(u, "creativecommons.org/publicdomain/") ||
           Contains(u, "publicdomain");
}

bool ArchiveProvider::SearchReq(const TrackRef& aRef, HttpReq& aOut)
{
    if (aRef.title.empty() || aRef.artist.empty()) return false;
    Str title = NormTitle(aRef.title, aRef.artist);
    Str q = "creator:(\"" + NoQuotes(FirstArtist(aRef.artist)) + "\") AND (\"" + NoQuotes(title) +
            "\") AND mediatype:(audio) AND format:(Flac OR \"24bit Flac\") AND "
            "(licenseurl:*creativecommons.org* OR licenseurl:*publicdomain*)";
    aOut = HttpReq();
    aOut.url = "https://archive.org/advancedsearch.php?q=" + UrlEncode(q) +
               "&fl%5B%5D=identifier&fl%5B%5D=title&fl%5B%5D=creator&fl%5B%5D=licenseurl&rows=6&output=json";
    aOut.headers = "Accept: application/json";
    return true;
}

bool ArchiveProvider::ParseSearch(const TrackRef& aRef, const char* aBody, size_t aLen, Vec<Candidate>& aOut,
                                  bool& aNeedDetail)
{
    (void)aRef;
    aNeedDetail = true;
    Json j;
    if (!Json::parse(aBody, aLen, j)) return false;
    const Json& docs = j.path("response.docs");
    if (!docs.isArr()) return false;
    for (size_t i = 0; i < docs.size(); i++) {
        const Json& d = docs.at(i);
        Candidate c;
        c.provider = Key();
        c.id = d.get("identifier").str();
        c.album = StrOrFirst(d.get("title"));
        c.artist = StrOrFirst(d.get("creator"));
        c.license = StrOrFirst(d.get("licenseurl"));
        if (c.id.empty() || !LicenceOk(c.license)) continue;
        aOut.push_back(c);
    }
    return true;
}

bool ArchiveProvider::DetailReq(const Candidate& aHit, HttpReq& aOut)
{
    if (aHit.id.empty()) return false;
    aOut = HttpReq();
    aOut.url = "https://archive.org/metadata/" + UrlEncode(aHit.id);
    aOut.headers = "Accept: application/json";
    return true;
}

static Str FileTitle(const Str& aName)
{
    // "01 - Skyfall.flac" / "band2024-01-01d1t03.flac" -> "Skyfall" / "band2024-01-01d1t03"
    Str n = aName;
    size_t slash = n.find('/');
    while (slash != Str::npos) { n = n.substr(slash + 1); slash = n.find('/'); }
    size_t dot = Str::npos;
    for (size_t i = 0; i < n.size(); i++) if (n[i] == '.') dot = i;
    if (dot != Str::npos) n = n.substr(0, dot);
    size_t i = 0;
    while (i < n.size() && n[i] >= '0' && n[i] <= '9') i++;
    if (i > 0 && i < n.size() && i <= 3) {
        while (i < n.size() && (n[i] == ' ' || n[i] == '-' || n[i] == '.' || n[i] == '_')) i++;
        n = n.substr(i);
    }
    return n;
}

bool ArchiveProvider::ParseDetail(const TrackRef& aRef, const Candidate& aHit, const char* aBody, size_t aLen,
                                  Vec<Candidate>& aOut)
{
    (void)aRef;
    Json j;
    if (!Json::parse(aBody, aLen, j)) return false;
    const Json& md = j.get("metadata");
    Str licence = StrOrFirst(md.get("licenseurl"));
    if (licence.empty()) licence = aHit.license;
    if (!LicenceOk(licence)) return false;               // checked again on the item itself
    Str itemArtist = StrOrFirst(md.get("creator"));
    if (itemArtist.empty()) itemArtist = aHit.artist;
    Str itemTitle = StrOrFirst(md.get("title"));
    if (itemTitle.empty()) itemTitle = aHit.album;
    Str server = j.get("server").str(), dir = j.get("dir").str();
    const Json& files = j.get("files");
    size_t first = aOut.size();
    for (size_t i = 0; i < files.size(); i++) {
        const Json& f = files.at(i);
        Str fmt = f.get("format").str();
        if (fmt != "Flac" && fmt != "24bit Flac") continue;
        if (f.get("private").str() == "true") continue;
        Str name = f.get("name").str();
        if (name.empty()) continue;
        Candidate c;
        c.provider = Key();
        c.id = aHit.id + "/" + name;
        c.title = f.get("title").str();
        if (c.title.empty()) c.title = FileTitle(name);
        c.artist = f.get("creator").str();
        if (c.artist.empty()) c.artist = f.get("artist").str();
        if (c.artist.empty()) c.artist = itemArtist;
        c.album = f.get("album").str();
        if (c.album.empty()) c.album = itemTitle;
        c.durMs = ParseSecondsMs(f.get("length").str());
        c.license = licence;
        AudioFormat af;
        af.codec = CodecFlac;
        af.bits = fmt == "24bit Flac" ? 24 : 0;      // "Flac" can be 16- or 24-bit: the probe tells
        af.index = (int)i;
        Str size = f.get("size").str();
        unsigned long long bytes = 0;
        for (size_t k = 0; k < size.size() && size[k] >= '0' && size[k] <= '9'; k++)
            bytes = bytes * 10 + (unsigned)(size[k] - '0');
        af.bytes = bytes;
        if (bytes && c.durMs) af.kbps = (unsigned)(bytes * 8ULL / c.durMs);
        if (!server.empty() && !dir.empty())
            c.streamRef = "https://" + server + PathEncode(dir) + "/" + PathEncode(name);
        else
            c.streamRef = "https://archive.org/download/" + UrlEncode(aHit.id) + "/" + PathEncode(name);
        // the same track as plain and 24-bit FLAC: one candidate with two offers
        bool merged = false;
        for (size_t k = first; k < aOut.size(); k++) {
            if (NormTitle(aOut[k].title, aOut[k].artist) == NormTitle(c.title, c.artist) &&
                (aOut[k].durMs == 0 || c.durMs == 0 ||
                 (aOut[k].durMs > c.durMs ? aOut[k].durMs - c.durMs : c.durMs - aOut[k].durMs) < 1500)) {
                af.index = (int)aOut[k].formats.size();
                aOut[k].formats.push_back(af);
                // keep each offer's own file in the stream ref list ("\n"-joined, index = offer)
                aOut[k].streamRef += "\n" + c.streamRef;
                merged = true;
                break;
            }
        }
        if (!merged) {
            af.index = 0;
            c.formats.push_back(af);
            aOut.push_back(c);
        }
    }
    return true;
}

bool ArchiveProvider::StreamReq(const Candidate& aCand, const AudioFormat& aFmt, HttpReq& aOut)
{
    // streamRef holds one URL per offer, "\n"-joined in offer order
    int want = aFmt.index < 0 ? 0 : aFmt.index;
    int k = 0;
    size_t i = 0;
    while (i <= aCand.streamRef.size()) {
        size_t j = aCand.streamRef.find('\n', i);
        if (j == Str::npos) j = aCand.streamRef.size();
        if (k == want) {
            aOut = HttpReq();
            aOut.url = aCand.streamRef.substr(i, j - i);
            aOut.headers.clear();
            return !aOut.url.empty();
        }
        k++;
        i = j + 1;
        if (j == aCand.streamRef.size()) break;
    }
    return false;
}

// ------------------------------------------------------------------ TIDAL (catalogue only)
TidalCatalogue::TidalCatalogue(const ProviderKeys& aKeys)
    : iId(aKeys.tidalClientId), iSecret(aKeys.tidalClientSecret), iCountry(aKeys.tidalCountry)
{
    if (iCountry.empty()) iCountry = "US";
}

int TidalCatalogue::Access() const
{
    return (iId.empty() || iSecret.empty()) ? AccessNeedsKey : AccessCatalogueOnly;
}

Str TidalCatalogue::AccessNote() const
{
    Str s("Catalogue look-up only. TIDAL plays full tracks only through its own Player SDK (Android, iOS, Web) "
          "with a TIDAL login, which can't run on Symbian, so RetroYTM can't stream from TIDAL.");
    if (Access() == AccessNeedsKey)
        s += " To let RetroYTM check TIDAL's catalogue, register an app at developer.tidal.com and put its client "
             "id and secret in hires_keys.txt.";
    return s;
}

bool TidalCatalogue::TokenReq(HttpReq& aOut)
{
    if (Access() == AccessNeedsKey) return false;
    aOut = HttpReq();
    aOut.post = true;
    aOut.url = "https://auth.tidal.com/v1/oauth2/token";
    aOut.headers = "Authorization: Basic " + Base64(iId + ":" + iSecret) +
                   "\r\nContent-Type: application/x-www-form-urlencoded";
    aOut.body = "grant_type=client_credentials";
    return true;
}

bool TidalCatalogue::ParseToken(int aHttp, const char* aBody, size_t aLen)
{
    iToken.clear();
    if (aHttp != 200) return false;
    Json j;
    if (!Json::parse(aBody, aLen, j)) return false;
    iToken = j.get("access_token").str();
    return !iToken.empty();
}

bool TidalCatalogue::SearchReq(const TrackRef& aRef, HttpReq& aOut)
{
    if (iToken.empty() || aRef.isrc.empty()) return false;   // ISRC look-up only
    aOut = HttpReq();
    aOut.url = "https://openapi.tidal.com/v2/tracks?countryCode=" + UrlEncode(iCountry) + "&filter%5Bisrc%5D=" +
               UrlEncode(aRef.isrc);
    aOut.headers = "Authorization: Bearer " + iToken + "\r\nAccept: application/vnd.api+json";
    return true;
}

bool TidalCatalogue::ParseSearch(const TrackRef& aRef, const char* aBody, size_t aLen, Vec<Candidate>& aOut,
                                 bool& aNeedDetail)
{
    (void)aRef;
    aNeedDetail = false;
    Json j;
    if (!Json::parse(aBody, aLen, j)) return false;
    const Json& data = j.get("data");
    for (size_t i = 0; i < data.size(); i++) {
        const Json& d = data.at(i);
        const Json& a = d.get("attributes");
        Candidate c;
        c.provider = Key();
        c.id = d.get("id").str();
        c.title = a.get("title").str();
        c.isrc = a.get("isrc").str();
        c.durMs = ParseIsoDurationMs(a.get("duration").str());
        c.canStream = false;
        const Json& tags = a.get("mediaTags");
        bool hires = false, lossless = false;
        for (size_t k = 0; k < tags.size(); k++) {
            if (tags.at(k).str() == "HIRES_LOSSLESS") hires = true;
            if (tags.at(k).str() == "LOSSLESS") lossless = true;
        }
        AudioFormat f;
        f.codec = CodecFlac;
        if (hires) { f.bits = 24; c.formats.push_back(f); }
        if (lossless) { f.bits = 16; f.rate = 44100; c.formats.push_back(f); }
        c.note = hires ? "TIDAL has a Hi-Res lossless version" : (lossless ? "TIDAL has a lossless version"
                                                                           : "TIDAL has this track");
        c.note += ", but TIDAL allows full playback only in its own app SDK.";
        aOut.push_back(c);
    }
    return true;
}

// ------------------------------------------------------------------ Qobuz (stub)
Str QobuzStub::AccessNote() const
{
    Str s("Not built. Qobuz has no public developer programme: its API app id and secret are given only to "
          "approved partners, and streaming also needs a Qobuz subscription.");
    if (iHasKeys)
        s += " Keys in hires_keys.txt are not used until Qobuz approves RetroYTM and documents the access.";
    return s;
}

// ------------------------------------------------------------------ resolver
Resolver::Resolver()
    : iUa("RetroYTM ( https://github.com/RetroSym/RetroYTM )"), iTier(TierHighest), iState(SIdle), iP(0), iHit(0),
      iChosen(-1), iFmt(-1), iTokenOk(false)
{
}

void Resolver::AddProvider(Provider* aP) { if (aP) iProv.push_back(aP); }

void Resolver::Start(const TrackRef& aRef, int aTier, bool aIdentify)
{
    iRef = aRef;
    iTier = aTier;
    iP = 0;
    iHits.clear();
    iHit = 0;
    iCands.clear();
    iRanked.clear();
    iChosen = iFmt = -1;
    iNotes.clear();
    iLog.clear();
    iRejected.clear();
    iTokenOk = false;
    iState = aIdentify && iRef.isrc.empty() ? SIdentify : SToken;
    if (iState == SToken) { iP = 0; }
}

Provider* Resolver::BestProvider() const
{
    if (iChosen < 0) return 0;
    for (size_t i = 0; i < iProv.size(); i++)
        if (Best().provider == iProv[i]->Key()) return iProv[i];
    return 0;
}

void Resolver::NextProvider()
{
    iP++;
    iHits.clear();
    iHit = 0;
    iTokenOk = false;
    iState = SToken;
}

bool Resolver::Next(HttpReq& aOut)
{
    for (;;) {
        switch (iState) {
        case SIdentify:
            if (MbSearchReq(iRef, iUa, aOut)) return true;
            iState = SToken;
            break;
        case SToken:
            if (iP >= iProv.size()) { Finish(); return false; }
            {
                Provider* p = iProv[iP];
                if (p->Access() == AccessNeedsApproval || p->Access() == AccessNeedsKey) {
                    iNotes.push_back(Str(p->Name()) + ": " + p->AccessNote());
                    NextProvider();
                    break;
                }
                if (!iTokenOk && p->TokenReq(aOut)) return true;
                iState = SSearch;
            }
            break;
        case SSearch:
            if (iProv[iP]->SearchReq(iRef, aOut)) return true;
            NextProvider();
            break;
        case SDetail:
            while (iHit < iHits.size()) {
                if (iProv[iP]->DetailReq(iHits[iHit], aOut)) return true;
                iHit++;
            }
            NextProvider();
            break;
        case SDone:
        case SIdle:
        default:
            return false;
        }
    }
}

void Resolver::Feed(int aErr, int aHttp, const char* aBody, size_t aLen)
{
    char b[96];
    switch (iState) {
    case SIdentify:
        if (aErr == 0 && aHttp == 200) {
            int n = MbParse(aBody, aLen, iRef);
            sprintf(b, "musicbrainz: %d matching recordings, %d ISRCs", n,
                    (int)(iRef.isrc.empty() ? 0 : 1 + iRef.altIsrcs.size()));
            iLog.push_back(Str(b));
        } else {
            sprintf(b, "musicbrainz: failed %d / HTTP %d (matching goes on by title and length)", aErr, aHttp);
            iLog.push_back(Str(b));
        }
        iState = SToken;
        iP = 0;
        break;
    case SToken:
        if (aErr == 0 && iProv[iP]->ParseToken(aHttp, aBody, aLen)) {
            iTokenOk = true;
            iState = SSearch;
        } else {
            sprintf(b, "%s: sign-in with the app keys failed (HTTP %d)", iProv[iP]->Name(), aHttp);
            iLog.push_back(Str(b));
            iNotes.push_back(Str(iProv[iP]->Name()) + ": could not sign in with the keys in hires_keys.txt.");
            NextProvider();
        }
        break;
    case SSearch:
        {
            Provider* p = iProv[iP];
            Vec<Candidate> got;
            bool needDetail = false;
            if (aErr != 0 || aHttp != 200 || !p->ParseSearch(iRef, aBody, aLen, got, needDetail)) {
                sprintf(b, "%s: search failed %d / HTTP %d", p->Name(), aErr, aHttp);
                iLog.push_back(Str(b));
                NextProvider();
                break;
            }
            sprintf(b, "%s: %d hits", p->Name(), (int)got.size());
            iLog.push_back(Str(b));
            if (needDetail) {
                iHits = got;
                if (iHits.size() > 4) {   // look into the first few items only
                    Vec<Candidate> few;
                    for (size_t i = 0; i < 4; i++) few.push_back(iHits[i]);
                    iHits = few;
                }
                iHit = 0;
                iState = SDetail;
            } else {
                for (size_t i = 0; i < got.size(); i++) iCands.push_back(got[i]);
                NextProvider();
            }
        }
        break;
    case SDetail:
        {
            Provider* p = iProv[iP];
            Vec<Candidate> got;
            if (aErr == 0 && aHttp == 200 && iHit < iHits.size() &&
                p->ParseDetail(iRef, iHits[iHit], aBody, aLen, got)) {
                for (size_t i = 0; i < got.size(); i++) iCands.push_back(got[i]);
            }
            iHit++;
        }
        break;
    default:
        break;
    }
}

void Resolver::Choose()
{
    iChosen = iFmt = -1;
    for (size_t i = 0; i < iRanked.size(); i++) {
        Candidate& c = iRanked[i];
        if (!c.canStream || c.formats.empty()) continue;
        int f = PickFormat(c.formats, iTier, 0);
        if (f < 0) continue;
        iChosen = (int)i;
        iFmt = f;
        return;
    }
}

void Resolver::Finish()
{
    iState = SDone;
    iRanked = iCands;
    Rank(iRef, iRanked, iTier);
    char b[160];
    for (size_t i = 0; i < iRanked.size() && i < 6; i++) {
        const Candidate& c = iRanked[i];
        sprintf(b, "match %d: %.20s score %d (%.60s)%s", (int)i, c.provider.c_str(), c.score, c.why.c_str(),
                c.canStream ? "" : " catalogue only");
        iLog.push_back(Str(b));
        if (!c.canStream && !c.note.empty()) {
            bool have = false;
            for (size_t k = 0; k < iNotes.size(); k++) if (iNotes[k] == c.note) have = true;
            if (!have) iNotes.push_back(c.note);
        }
    }
    Choose();
}

bool Resolver::StreamRequest(HttpReq& aOut) const
{
    Provider* p = BestProvider();
    return p && p->StreamReq(Best(), BestFormat(), aOut);
}

bool Resolver::Reject(const Str& aWhy)
{
    if (iChosen < 0) return false;
    Candidate& c = iRanked[(size_t)iChosen];
    iLog.push_back("rejected " + c.provider + " " + c.id + ": " + aWhy);
    iRejected.push_back(aWhy);
    // drop the offer (keep indices of the rest: stream refs are by offer index)
    Vec<AudioFormat> rest;
    for (size_t i = 0; i < c.formats.size(); i++) if ((int)i != iFmt) rest.push_back(c.formats[i]);
    c.formats = rest;
    Choose();
    return iChosen >= 0;
}

Str Resolver::Why() const
{
    if (!iRejected.empty())
        return "Hi-Res is not available for this song: the matching file was not genuine lossless (" +
               iRejected[iRejected.size() - 1] + ").";
    for (size_t i = 0; i < iRanked.size(); i++)
        if (!iRanked[i].canStream) return Str("Hi-Res is not available for this song in RetroYTM. ") + iRanked[i].note;
    return Str("Hi-Res is not available for this song: no source RetroYTM may stream has this recording in lossless.");
}

}  // namespace hr
}  // namespace yt
