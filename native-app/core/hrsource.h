// hrsource.h: Hi-Res Streaming Mode, provider adapters and the resolver. Portable C++98, host
// tested in tests/test_hrsource.cpp with recorded-shape fixtures.
//
// The resolver is a small state machine: the Symbian side asks Next() for an HTTP request, runs
// it with CNet, and hands the answer to Feed(), until Next() returns false. Then Found() / Best()
// say what to stream, or Why() says why there is nothing. Nothing here does I/O.
//
// Only documented, public APIs and properly licensed audio:
// - MusicBrainz (identification only): recording search by title / artist / length -> ISRCs.
//   Free, no key; needs a User-Agent naming the app.
// - Internet Archive (streams): advancedsearch + metadata API, FLAC files of items that carry a
//   Creative Commons or public-domain licence URL. Free, no key. Plain HTTPS with byte ranges.
//   Its catalogue is openly licensed music (live recordings, netlabels, public domain), so most
//   chart songs will not be there; the resolver then says so and offers the standard stream.
// - TIDAL (catalogue only): the TIDAL Developer Platform catalogue API (client credentials from
//   developer.tidal.com) can confirm by ISRC that TIDAL has a lossless / Hi-Res version. Full
//   track playback is only offered through TIDAL's Player SDK (Android, iOS, Web) with a user
//   login and encrypted manifests, so this adapter never streams; it only adds a note.
// - Qobuz (not built): Qobuz has no public developer programme; API app ids are given to approved
//   partners. The adapter is a stub that says what is needed.
#ifndef YT_HRSOURCE_H
#define YT_HRSOURCE_H
#include "ytstr.h"
#include "hrmatch.h"
#include "hrquality.h"

namespace yt {
namespace hr {

struct HttpReq {
    Str url;
    Str headers;      // "Name: value" lines joined by "\r\n", no trailing CRLF
    Str body;         // POST body when post
    bool post;
    HttpReq() : post(false) {}
};

enum Access {
    AccessOpen = 0,         // works now, no account
    AccessNeedsKey,         // works once the user adds their own developer credentials
    AccessCatalogueOnly,    // can look tracks up, can't stream them to this app
    AccessNeedsApproval     // needs the provider's partner approval: not built
};

struct ProviderKeys {       // from E:\Data\RetroYTMN\hires_keys.txt (never logged)
    Str tidalClientId, tidalClientSecret, tidalCountry;
    Str qobuzAppId, qobuzAppSecret;
};

class Provider {
public:
    virtual ~Provider() {}
    virtual const char* Key() const = 0;           // "archive"
    virtual const char* Name() const = 0;          // "Internet Archive"
    virtual int Access() const = 0;
    virtual Str AccessNote() const = 0;            // what this provider needs, in plain words
    virtual bool CanStream() const = 0;
    // optional token step
    virtual bool TokenReq(HttpReq& /*aOut*/) { return false; }
    virtual bool ParseToken(int /*aHttp*/, const char* /*aBody*/, size_t /*aLen*/) { return false; }
    // search: hits are either final candidates or items that need a detail request
    virtual bool SearchReq(const TrackRef& aRef, HttpReq& aOut) = 0;
    virtual bool ParseSearch(const TrackRef& aRef, const char* aBody, size_t aLen, Vec<Candidate>& aOut,
                             bool& aNeedDetail) = 0;
    virtual bool DetailReq(const Candidate& /*aHit*/, HttpReq& /*aOut*/) { return false; }
    virtual bool ParseDetail(const TrackRef& /*aRef*/, const Candidate& /*aHit*/, const char* /*aBody*/,
                             size_t /*aLen*/, Vec<Candidate>& /*aOut*/) { return false; }
    // the URL the stream layer fetches in byte ranges
    virtual bool StreamReq(const Candidate& aCand, const AudioFormat& aFmt, HttpReq& aOut) = 0;
};

// ---- adapters
class ArchiveProvider : public Provider {
public:
    virtual const char* Key() const { return "archive"; }
    virtual const char* Name() const { return "Internet Archive"; }
    virtual int Access() const { return AccessOpen; }
    virtual Str AccessNote() const;
    virtual bool CanStream() const { return true; }
    virtual bool SearchReq(const TrackRef& aRef, HttpReq& aOut);
    virtual bool ParseSearch(const TrackRef& aRef, const char* aBody, size_t aLen, Vec<Candidate>& aOut,
                             bool& aNeedDetail);
    virtual bool DetailReq(const Candidate& aHit, HttpReq& aOut);
    virtual bool ParseDetail(const TrackRef& aRef, const Candidate& aHit, const char* aBody, size_t aLen,
                             Vec<Candidate>& aOut);
    virtual bool StreamReq(const Candidate& aCand, const AudioFormat& aFmt, HttpReq& aOut);
    static bool LicenceOk(const Str& aLicenceUrl);
};

class TidalCatalogue : public Provider {
public:
    TidalCatalogue(const ProviderKeys& aKeys);
    virtual const char* Key() const { return "tidal"; }
    virtual const char* Name() const { return "TIDAL"; }
    virtual int Access() const;
    virtual Str AccessNote() const;
    virtual bool CanStream() const { return false; }
    virtual bool TokenReq(HttpReq& aOut);
    virtual bool ParseToken(int aHttp, const char* aBody, size_t aLen);
    virtual bool SearchReq(const TrackRef& aRef, HttpReq& aOut);
    virtual bool ParseSearch(const TrackRef& aRef, const char* aBody, size_t aLen, Vec<Candidate>& aOut,
                             bool& aNeedDetail);
    virtual bool StreamReq(const Candidate&, const AudioFormat&, HttpReq&) { return false; }
private:
    Str iId, iSecret, iCountry, iToken;
};

class QobuzStub : public Provider {
public:
    QobuzStub(const ProviderKeys& aKeys) : iHasKeys(!aKeys.qobuzAppId.empty()) {}
    virtual const char* Key() const { return "qobuz"; }
    virtual const char* Name() const { return "Qobuz"; }
    virtual int Access() const { return AccessNeedsApproval; }
    virtual Str AccessNote() const;
    virtual bool CanStream() const { return false; }
    virtual bool SearchReq(const TrackRef&, HttpReq&) { return false; }
    virtual bool ParseSearch(const TrackRef&, const char*, size_t, Vec<Candidate>&, bool&) { return false; }
    virtual bool StreamReq(const Candidate&, const AudioFormat&, HttpReq&) { return false; }
private:
    bool iHasKeys;
};

// MusicBrainz identification (not a provider: finds ISRCs for the matcher)
bool MbSearchReq(const TrackRef& aRef, const Str& aUserAgent, HttpReq& aOut);
// Adds ISRCs (aRef.isrc, aRef.altIsrcs) from recordings that match title, artist and length.
// Returns how many matching recordings it found.
int MbParse(const char* aBody, size_t aLen, TrackRef& aRef);

// ---- resolver
class Resolver {
public:
    Resolver();
    void SetUserAgent(const Str& aUa) { iUa = aUa; }
    void AddProvider(Provider* aP);            // not owned; tried in the order added
    void Start(const TrackRef& aRef, int aTier, bool aIdentify);
    bool Next(HttpReq& aOut);                  // false: finished
    void Feed(int aErr, int aHttp, const char* aBody, size_t aLen);
    bool Found() const { return iChosen >= 0; }
    const Candidate& Best() const { return iRanked[(size_t)iChosen]; }
    const AudioFormat& BestFormat() const { return iRanked[(size_t)iChosen].formats[(size_t)iFmt]; }
    Provider* BestProvider() const;
    bool StreamRequest(HttpReq& aOut) const;
    // The stream check refused the chosen format (not FLAC, an error page, ...): move to the next
    // format or candidate. false when nothing is left (Found() is then false too).
    bool Reject(const Str& aWhy);
    const TrackRef& Ref() const { return iRef; }
    Str Why() const;                           // for the user when nothing was found
    const Vec<Str>& Notes() const { return iNotes; }   // catalogue-only finds, providers not set up
    const Vec<Str>& Log() const { return iLog; }
private:
    enum { SIdle, SIdentify, SToken, SSearch, SDetail, SDone };
    void NextProvider();
    void Finish();
    void Choose();
    Str iUa;
    Vec<Provider*> iProv;
    TrackRef iRef;
    int iTier;
    int iState;
    size_t iP;                 // provider index
    Vec<Candidate> iHits;      // search hits waiting for a detail request
    size_t iHit;
    Vec<Candidate> iCands;     // all candidates
    Vec<Candidate> iRanked;
    int iChosen, iFmt;
    bool iTokenOk;
    Vec<Str> iNotes, iLog, iRejected;
};

// helpers (exposed for tests)
Str UrlEncode(const Str& s);
Str Base64(const Str& s);

}  // namespace hr
}  // namespace yt
#endif
