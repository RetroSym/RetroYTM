#include "adapters.h"
#include "hls.h"
#include "textconv.h"
#include "log.h"

static const TInt KSessionAgeSecs = 6 * 3600;
static const TInt KYoungSecs = 600;

// =============================================================== CNetHub
CNetHub* CNetHub::NewL()
{
    CNetHub* h = new (ELeave) CNetHub;
    CleanupStack::PushL(h);
    h->iNet = CNet::NewL(*h);
    CleanupStack::Pop();
    return h;
}

CNetHub::~CNetHub()
{
    delete iNet;
    iEntries.Close();
}

TInt CNetHub::Add(TInt aId, MNetClient& aClient, TInt aTag)
{
    if (aId <= 0) return aId;
    TEntry e;
    e.iId = aId; e.iClient = &aClient; e.iTag = aTag;
    TInt err = iEntries.Append(e);
    if (err != KErrNone) { iNet->Cancel(aId); return err; }
    return aId;
}

TInt CNetHub::Get(MNetClient& aClient, TInt aTag, const yt::Str& aUrl, const yt::Str& aHeaders, TInt aPrio)
{
    return Add(iNet->Get(tc::Ptr8(aUrl), tc::Ptr8(aHeaders), aPrio), aClient, aTag);
}

TInt CNetHub::GetToFile(MNetClient& aClient, TInt aTag, const yt::Str& aUrl, const yt::Str& aHeaders,
                        const TDesC& aPath, TBool aAppend, TInt aPrio)
{
    return Add(iNet->GetToFile(tc::Ptr8(aUrl), tc::Ptr8(aHeaders), aPath, aAppend, aPrio), aClient, aTag);
}

TInt CNetHub::Post(MNetClient& aClient, TInt aTag, const yt::Str& aUrl, const yt::Str& aHeaders,
                   const yt::Str& aBody, TInt aPrio)
{
    return Add(iNet->Post(tc::Ptr8(aUrl), tc::Ptr8(aHeaders), tc::Ptr8(aBody), aPrio), aClient, aTag);
}

TInt CNetHub::Send(MNetClient& aClient, TInt aTag, const yt::Request& aReq, TInt aPrio)
{
    if (aReq.body.empty()) return Get(aClient, aTag, aReq.url, aReq.headers, aPrio);
    return Post(aClient, aTag, aReq.url, aReq.headers, aReq.body, aPrio);
}

TInt CNetHub::Thumb(MNetClient& aClient, TInt aTag, const TDesC8& aUrl)
{
    return Add(iNet->GetThumb(aUrl), aClient, aTag);
}

void CNetHub::CancelTag(MNetClient& aClient, TInt aTag)
{
    for (TInt i = iEntries.Count() - 1; i >= 0; i--)
        if (iEntries[i].iClient == &aClient && iEntries[i].iTag == aTag) {
            iNet->Cancel(iEntries[i].iId);
            iEntries.Remove(i);
        }
}

void CNetHub::CancelClient(MNetClient& aClient)
{
    for (TInt i = iEntries.Count() - 1; i >= 0; i--)
        if (iEntries[i].iClient == &aClient) {
            iNet->Cancel(iEntries[i].iId);
            iEntries.Remove(i);
        }
}

void CNetHub::NetDone(TInt aId, TInt aErr, TInt aHttp, const TDesC8& aBody)
{
    for (TInt i = 0; i < iEntries.Count(); i++) {
        if (iEntries[i].iId != aId) continue;
        TEntry e = iEntries[i];
        iEntries.Remove(i);
        e.iClient->NetReply(e.iTag, aErr, aHttp, aBody);
        return;
    }
}

// =============================================================== CYtSession
TInt CYtSession::UnixNow()
{
    TTime epoch(TDateTime(1970, EJanuary, 0, 0, 0, 0, 0));
    TTime now;
    now.UniversalTime();
    TTimeIntervalSeconds s;
    now.SecondsFrom(epoch, s);
    return s.Int();
}

CYtSession* CYtSession::NewL(CNetHub& aHub, CSettings& aSettings)
{
    CYtSession* s = new (ELeave) CYtSession(aHub, aSettings);
    CleanupStack::PushL(s);
    s->iClients = yt::DefaultClients();
    // optional override: <data dir>clients.json
    {
        RFs fs;
        if (fs.Connect() == KErrNone) {
            TFileName p(aSettings.Dir());
            p.Append(_L("clients.json"));
            RFile f;
            if (f.Open(fs, p, EFileRead | EFileShareAny) == KErrNone) {
                TInt size = 0;
                f.Size(size);
                HBufC8* h = size > 0 && size < 32768 ? HBufC8::New(size) : NULL;
                if (h) {
                    TPtr8 pp = h->Des();
                    if (f.Read(pp) == KErrNone) {
                        yt::Vec<yt::Client> cl;
                        if (yt::LoadClients(tc::Str8(pp), cl) && cl.size()) s->iClients = cl;
                    }
                    delete h;
                }
                f.Close();
            }
            fs.Close();
        }
    }
    s->iSession.version = aSettings.iClientVersion;
    if (!aSettings.iVisitor.empty() && UnixNow() - aSettings.iSessionAt < KSessionAgeSecs) {
        s->iSession.visitor = aSettings.iVisitor;
        s->iAt = aSettings.iSessionAt;
    }
    s->ApplyRegion(EFalse);
    CleanupStack::Pop();
    return s;
}

// Region: the chosen country, or (Auto) the phone's country from its dialling code, else US.
// A new region drops the cached visitorData and session time: both belong to the old country.
void CYtSession::ApplyRegion(TBool aDrop)
{
    TInt idx = iSet.iRegion > 0 ? iSet.iRegion - 1 : -1;
    const char* how = "chosen";
    if (idx < 0 || idx >= yt::RegionCount()) {
        TLocale loc;
        idx = yt::RegionFromDial(loc.CountryCode());
        how = idx >= 0 ? "auto, phone locale" : "auto, unknown country";
        if (idx < 0) idx = 0;
    }
    const yt::Region& r = yt::RegionAt(idx);
    iSession.gl = r.gl;
    iSession.hl = r.hl;
    if (aDrop) {
        Reset();
        iPage = EFalse;                        // nothing was refused
        iSet.iVisitor.clear(); iSet.iClientVersion.clear(); iSet.iSessionAt = 0;
        iSession.version.clear();
        iSet.Save();
    }
    LogF("region: gl %s hl %s (%s)", r.gl, r.hl, how);
}

CYtSession::~CYtSession()
{
    iHub.CancelClient(*this);
    iWaiters.Close();
}

TBool CYtSession::Have() const
{
    return !iSession.visitor.empty() && iAt != 0 && UnixNow() - iAt < KSessionAgeSecs;
}

TBool CYtSession::Young() const { return iAt != 0 && UnixNow() - iAt < KYoungSecs; }

void CYtSession::Reset()
{
    iSession.visitor.clear();
    iAt = 0;
    iPage = ETrue;
}

void CYtSession::Forget(MSessionWaiter& aWaiter)
{
    for (TInt i = iWaiters.Count() - 1; i >= 0; i--) if (iWaiters[i] == &aWaiter) iWaiters.Remove(i);
}

void CYtSession::Ensure(MSessionWaiter& aWaiter)
{
    if (Have()) { aWaiter.SessionReady(KErrNone); return; }
    iWaiters.Append(&aWaiter);
    if (iBusy) return;
    iBusy = ETrue;
    Fetch();
}

// Home waits for this: the small request first (the page took 3.5 to 6.3 s on the 808), the page
// only when YouTube refused the small one's id or gave none.
void CYtSession::Fetch()
{
    yt::Request r = iPage ? yt::SessionRequest(iSession.gl) : yt::VisitorRequest(iSession);
    TInt id = iHub.Send(*this, 1, r, KNetPrioUser);
    if (id <= 0) Finish(id < 0 ? id : KErrGeneral);
}

void CYtSession::NetReply(TInt, TInt aErr, TInt aHttp, const TDesC8& aBody)
{
    if (aErr != KErrNone) {
        LogF("session fetch failed err %d http %d", aErr, aHttp);
        if (!iPage && (aErr == -5 || aErr == -6 || aErr == -7)) { iPage = ETrue; Fetch(); return; }   // the server, not the network
        Finish(aErr);
        return;
    }
    yt::Str html((const char*)aBody.Ptr(), (size_t)aBody.Length());
    yt::Str visitor, version;
    yt::ParseSession(html, visitor, version);
    if (visitor.empty()) {
        LogF("session: no visitorData (page %d)", iPage);
        if (!iPage) { iPage = ETrue; Fetch(); return; }
        Finish(KErrNotFound);
        return;
    }
    LogF("session: new id, %d bytes (page %d)", aBody.Length(), iPage);
    iPage = EFalse;
    iSession.visitor = visitor;
    if (!version.empty()) iSession.version = version;      // the small answer has none: keep the last one
    iAt = UnixNow();
    iSet.iVisitor = visitor; iSet.iClientVersion = iSession.version; iSet.iSessionAt = iAt;
    iSet.Save();
    Finish(KErrNone);
}

void CYtSession::Finish(TInt aErr)
{
    iBusy = EFalse;
    RPointerArray<MSessionWaiter> w;
    for (TInt i = 0; i < iWaiters.Count(); i++) w.Append(iWaiters[i]);
    iWaiters.Reset();
    for (TInt i = 0; i < w.Count(); i++) w[i]->SessionReady(aErr);
    w.Close();
}

// =============================================================== CStreamAdapter
CStreamAdapter* CStreamAdapter::NewL(CNetHub& aHub, CYtSession& aSession)
{
    CStreamAdapter* a = new (ELeave) CStreamAdapter(aHub, aSession);
    CleanupStack::PushL(a);
    a->iCb = new (ELeave) CAsyncCallBack(TCallBack(FailCb, a), CActive::EPriorityStandard);
    CleanupStack::Pop();
    return a;
}

TInt CStreamAdapter::FailCb(TAny* aPtr)
{
    CStreamAdapter* a = (CStreamAdapter*)aPtr;
    for (TInt i = 0; i < a->iJobs.Count(); i++)
        if (a->iJobs[i]->iStage == -1) { a->Fail(a->iJobs[i], KErrNotFound); i = -1; }
    return 0;
}

CStreamAdapter::~CStreamAdapter()
{
    delete iCb;
    iHub.CancelClient(*this);
    iSess.Forget(*this);
    iJobs.ResetAndDestroy();
}

CStreamAdapter::TJob* CStreamAdapter::Find(TInt aTag)
{
    for (TInt i = 0; i < iJobs.Count(); i++) if (iJobs[i]->iTag == aTag) return iJobs[i];
    return NULL;
}

void CStreamAdapter::Remove(TJob* aJ)
{
    for (TInt i = 0; i < iJobs.Count(); i++) if (iJobs[i] == aJ) { iJobs.Remove(i); return; }
}

TInt CStreamAdapter::Resolve(const TDesC8& aVideoId, TInt aTag, TInt aAttempt, MResolveObserver& aObs)
{
    CancelResolve(aTag);
    TJob* j = new TJob;
    if (!j) return KErrNoMemory;
    TInt n = (TInt)iSess.Clients().size();
    j->iTag = aTag; j->iTried = aAttempt < 0 ? 0 : aAttempt; j->iStartClient = j->iTried;
    j->iBase = iGood < n ? iGood : 0;
    j->iHost = iGoodHost;
    j->iClient = n > 0 ? (j->iBase + j->iTried) % n : 0;
    j->iVid = tc::Str8(aVideoId); j->iObs = &aObs;
    if (iJobs.Append(j) != KErrNone) { delete j; return KErrNoMemory; }
    if (j->iTried >= n) {
        // no more clients: report from the scheduler's next turn, not inside this call
        j->iWaiting = EFalse;
        j->iStage = -1;
        if (!iCb->IsActive()) iCb->CallBack();
        return KErrNone;
    }
    iSess.Ensure(*this);
    return KErrNone;
}

void CStreamAdapter::CancelResolve(TInt aTag)
{
    TJob* j = Find(aTag);
    if (!j) return;
    iHub.CancelTag(*this, aTag);
    Remove(j);
    delete j;
}

void CStreamAdapter::SessionReady(TInt)
{
    // send every waiting job (copy: SendPlayer may fail a job and edit the list)
    RPointerArray<TJob> w;
    for (TInt i = 0; i < iJobs.Count(); i++) if (iJobs[i]->iWaiting) w.Append(iJobs[i]);
    for (TInt i = 0; i < w.Count(); i++) {
        if (iJobs.Find(w[i]) == KErrNotFound) continue;
        w[i]->iWaiting = EFalse;
        SendPlayer(w[i]);
    }
    w.Close();
}

void CStreamAdapter::SendPlayer(TJob* aJ)
{
    const yt::Vec<yt::Client>& cl = iSess.Clients();
    if (aJ->iClient >= (TInt)cl.size()) { Fail(aJ, KErrNotFound); return; }
    aJ->iStage = EStPlayer;
    yt::Request r = yt::PlayerRequest(iSess.S(), cl[aJ->iClient], aJ->iVid);
    if (aJ->iHost > 0) {
        static const char* const hosts[] = { "www.youtube.com", "music.youtube.com", "youtubei.googleapis.com" };
        const char* hn = hosts[aJ->iHost];
        r.url = yt::Str("https://") + hn + "/youtubei/v1/player?prettyPrint=false";
        yt::Str o = "Origin: https://www.youtube.com";
        size_t p = r.headers.find(o);
        if (p != yt::Str::npos) r.headers = r.headers.substr(0, p) + "Origin: https://" + hn + r.headers.substr(p + o.size());
    }
    TInt id = iHub.Send(*this, aJ->iTag, r, KNetPrioPlayback);
    if (id <= 0) Fail(aJ, id < 0 ? id : KErrGeneral);
}

void CStreamAdapter::NextClient(TJob* aJ, const char* aWhy)
{
    {   // once per run: the exact request the phone sent, to compare with a PC replay
        static TBool dumped = EFalse;
        const yt::Vec<yt::Client>& dc = iSess.Clients();
        if (!dumped && aJ->iClient < (TInt)dc.size()) {
            dumped = ETrue;
            yt::Request dr = yt::PlayerRequest(iSess.S(), dc[aJ->iClient], aJ->iVid);
            LogF("reqdump url %s", dr.url.c_str());
            for (size_t h = 0; h < dr.headers.size(); h += 380) LogF("reqdump hdr@%d %s", (int)h, dr.headers.substr(h, 380).c_str());
            for (size_t o = 0; o < dr.body.size(); o += 380) LogF("reqdump body@%d %s", (int)o, dr.body.substr(o, 380).c_str());
        }
    }
    LogF("resolve %s client %d: %s (visitor %d chars, session %d s)", aJ->iVid.c_str(), aJ->iClient, aWhy, (int)iSess.S().visitor.size(), (int)iSess.AgeSecs());
    TInt n = (TInt)iSess.Clients().size();
    aJ->iTried++;
    aJ->iClient = n > 0 ? (aJ->iBase + aJ->iTried) % n : 0;
    if (aJ->iTried >= n) {
        // a stale visitorData is the usual cause: once more with a new one. The bot check
        // ("Sign in to confirm you're not a bot") on every client also cleared with a new
        // one (36d 22:05:17) while the old was 4 min "young": refetch then too, at most once a minute
        // the bot check answers differ per API host: try the other hosts before a new session
        if (aJ->iBot && aJ->iHostsTried < 3) {
            aJ->iHost = (aJ->iHost + 1) % 3;
            aJ->iHostsTried++;
            LogF("resolve %s: bot check on every client, trying API host %d", aJ->iVid.c_str(), aJ->iHost);
            aJ->iTried = aJ->iStartClient;
            aJ->iClient = n > 0 ? (aJ->iBase + aJ->iTried) % n : 0;
            SendPlayer(aJ);
            return;
        }
        if (!aJ->iSessionRetried && (!iSess.Young() || (aJ->iBot && iSess.AgeSecs() >= 60))) {
            LogF("resolve %s: every client refused, new session and once more", aJ->iVid.c_str());
            aJ->iSessionRetried = ETrue;
            aJ->iTried = aJ->iStartClient;
            aJ->iClient = n > 0 ? (aJ->iBase + aJ->iTried) % n : 0;
            aJ->iWaiting = ETrue;
            iSess.Reset();
            iSess.Ensure(*this);
            return;
        }
        Fail(aJ, KErrNotFound);
        return;
    }
    SendPlayer(aJ);
}

void CStreamAdapter::Fail(TJob* aJ, TInt aErr)
{
    iHub.CancelTag(*this, aJ->iTag);
    Remove(aJ);
    MResolveObserver* o = aJ->iObs;
    TInt tag = aJ->iTag;
    delete aJ;
    o->ResolveDone(tag, aErr, NULL);
}

void CStreamAdapter::Succeed(TJob* aJ, const yt::Playlist& aPl, const yt::Str&)
{
    CStreamInfo* info = new CStreamInfo;
    TInt err = info ? KErrNone : KErrNoMemory;
    if (info) {
        for (size_t i = 0; i < aPl.segments.size() && err == KErrNone; i++) {
            HBufC8* u = HBufC8::New(aPl.segments[i].uri.size());
            if (!u) { err = KErrNoMemory; break; }
            u->Des().Copy(tc::Ptr8(aPl.segments[i].uri));
            if (info->iSegUrls.Append(u) != KErrNone) { delete u; err = KErrNoMemory; }
        }
        info->iDurMs = (TInt)aJ->iInfo.durationMs;
        info->iTotalMs = (TInt)(aPl.total * 1000.0);
        if (aJ->iInfo.hasLoudness) info->iLoudnessCb = (TInt)(aJ->iInfo.loudness * 100.0);
    }
    iUa = iSess.Clients()[aJ->iClient].ua;
    iGood = aJ->iClient;
    iGoodHost = aJ->iHost;
    Remove(aJ);
    MResolveObserver* o = aJ->iObs;
    TInt tag = aJ->iTag;
    delete aJ;
    // which public address YouTube saw (the segment URLs carry ip=): a flagged mobile address explains bot checks
    TBuf8<48> ipb;
    if (aPl.segments.size()) {
        const yt::Str& u0 = aPl.segments[0].uri;
        size_t ip = u0.find("ip=");
        if (ip == yt::Str::npos) ip = u0.find("/ip/");
        if (ip != yt::Str::npos) {
            ip += u0[ip] == '/' ? 4 : 3;
            while (ip < u0.size() && ipb.Length() < 45 && u0[ip] != '&' && u0[ip] != '/') ipb.Append((TUint8)u0[ip++]);
        }
    }
    LogF("resolve ok: %d segments, %d ms, client %d host %d, seen as %s, visitor %d chars, session %d s", info ? info->iSegUrls.Count() : 0, info ? info->iTotalMs : 0, iGood, iGoodHost,
         tc::Str8(ipb).c_str(), (int)iSess.S().visitor.size(), (int)iSess.AgeSecs());
    o->ResolveDone(tag, err, info);
    delete info;
}

void CStreamAdapter::NetReply(TInt aTag, TInt aErr, TInt aHttp, const TDesC8& aBody)
{
    TJob* j = Find(aTag);
    if (!j) return;
    if (aErr != KErrNone) {
        if (aErr != -5 /* RTLS_E_HTTP */ && aErr != -6 /* RTLS_E_PROTO */ && aErr != -7 /* RTLS_E_REDIRECTS */) {
            // the network failed, not the client: other clients (and a new session) would only hit
            // the same dead network (36f: 6 requests and a session drop per song). Same client once more.
            LogF("resolve %s client %d: net %d http %d%s", j->iVid.c_str(), j->iClient, aErr, aHttp,
                j->iNetRetried ? "" : ", once more");
            if (j->iNetRetried) { Fail(j, aErr); return; }
            j->iNetRetried = ETrue;
            SendPlayer(j);
            return;
        }
        TBuf8<48> w;
        w.Format(_L8("net %d http %d"), aErr, aHttp);
        w.Append(TChar(0));
        NextClient(j, (const char*)w.Ptr());
        return;
    }
    const yt::Client& cl = iSess.Clients()[j->iClient];
    yt::Str body((const char*)aBody.Ptr(), (size_t)aBody.Length());
    if (j->iStage == EStPlayer) {
        yt::PlayerInfo info;
        if (!yt::ParsePlayer(body, info)) { NextClient(j, "player answer is not JSON"); return; }
        if (info.status != "OK") {
            if (info.status == "LOGIN_REQUIRED") j->iBot = ETrue;
            NextClient(j, (info.status + " " + info.reason).c_str());
            return;
        }
        if (info.hls.empty()) { NextClient(j, "no HLS manifest (direct client)"); return; }
        j->iInfo = info;
        j->iStage = EStMaster;
        TInt id = iHub.Get(*this, j->iTag, info.hls, yt::StreamHeaders(cl.ua), KNetPrioPlayback);
        if (id <= 0) Fail(j, id < 0 ? id : KErrGeneral);
    } else if (j->iStage == EStMaster) {
        yt::Str uri;
        if (!yt::HlsAudioPlaylist(body, "234", j->iInfo.track, uri)) { NextClient(j, "no AAC rendition"); return; }
        j->iMediaUrl = uri;
        j->iStage = EStMedia;
        TInt id = iHub.Get(*this, j->iTag, uri, yt::StreamHeaders(cl.ua), KNetPrioPlayback);
        if (id <= 0) Fail(j, id < 0 ? id : KErrGeneral);
    } else {
        yt::Playlist pl;
        if (!yt::ParseM3u8(body, j->iMediaUrl, pl)) { NextClient(j, "empty HLS playlist"); return; }
        Succeed(j, pl, j->iMediaUrl);
    }
}

// =============================================================== CSegmentAdapter
CSegmentAdapter* CSegmentAdapter::NewL(CNetHub& aHub, CStreamAdapter& aStreams)
{
    return new (ELeave) CSegmentAdapter(aHub, aStreams);
}

CSegmentAdapter::~CSegmentAdapter()
{
    iHub.CancelClient(*this);
    iSegs.Close();
}

TInt CSegmentAdapter::FetchSegment(const TDesC8& aUrl, TInt aTag, TInt aPrio, MSegmentObserver& aObs)
{
    TSeg s;
    s.iTag = aTag; s.iObs = &aObs;
    TInt err = iSegs.Append(s);
    if (err != KErrNone) return err;
    yt::Str ua = iStreams.StreamUa();
    yt::Str hdr = yt::StreamHeaders(ua);
    TInt id = iHub.Get(*this, aTag, tc::Str8(aUrl), hdr, aPrio == 0 ? KNetPrioPlayback : KNetPrioPrefetch);
    if (id <= 0) { iSegs.Remove(iSegs.Count() - 1); return id < 0 ? id : KErrGeneral; }
    return KErrNone;
}

void CSegmentAdapter::Cancel(TInt aTag)
{
    iHub.CancelTag(*this, aTag);
    for (TInt i = iSegs.Count() - 1; i >= 0; i--) if (iSegs[i].iTag == aTag) iSegs.Remove(i);
}

void CSegmentAdapter::NetReply(TInt aTag, TInt aErr, TInt aHttp, const TDesC8& aBody)
{
    MSegmentObserver* obs = NULL;
    for (TInt i = 0; i < iSegs.Count(); i++)
        if (iSegs[i].iTag == aTag) { obs = iSegs[i].iObs; iSegs.Remove(i); break; }
    if (!obs) return;
    if (aErr != KErrNone) {
        LogF("segment %d failed net %d http %d", aTag, aErr, aHttp);
        obs->SegmentDone(aTag, aErr, KNullDesC8);
        return;
    }
    HBufC8* out = HBufC8::New(aBody.Length() + 1);
    if (!out) { obs->SegmentDone(aTag, KErrNoMemory, KNullDesC8); return; }
    TPtr8 p = out->Des();
    size_t n = yt::FilterSegment(aBody.Ptr(), (size_t)aBody.Length(), (unsigned char*)p.Ptr());
    p.SetLength((TInt)n);
    obs->SegmentDone(aTag, KErrNone, *out);
    delete out;
}
