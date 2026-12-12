// RetroYTM service test exe: no UI. Runs the application layer end to end and logs every step with
// timing to E:\retroytmn_log.txt:
//   session -> Home (ParseHome of the real feed) -> Search "arijit" -> resolve first song ->
//   download ~20 s of segments into E:\Data\RetroYTMN\svctest.aac -> play it with CPlayer -> exit.
#include <e32base.h>
#include <e32std.h>
#include <f32file.h>
#include "service.h"
#include "player.h"
#include "log.h"
#include "textconv.h"

_LIT(KOut, "E:\\Data\\RetroYTMN\\svctest.aac");
_LIT8(KVer, "0.1.0-test");
static const TInt KWantMs = 20000;
static const TInt KPlayMs = 12000;

class CTest : public CBase, public MServiceObserver, public MResolveObserver, public MSegmentObserver,
              public MPlayerObserver
{
public:
    RFs iFs;
    CService* iSvc;
    CPlayer* iPlayer;
    CPeriodic* iGuard;
    TInt iT0, iStepT, iSeg, iNeed, iAvgMs, iBytes, iLastPosLog;
    TBuf8<24> iVid;
    RPointerArray<HBufC8> iUrls;
    RFile iFile;
    TBool iPlaying;

    CTest() : iSvc(NULL), iPlayer(NULL), iGuard(NULL), iT0(0), iStepT(0), iSeg(0), iNeed(0), iAvgMs(0),
              iBytes(0), iLastPosLog(-5000), iPlaying(EFalse) {}
    ~CTest()
    {
        delete iGuard; delete iPlayer; delete iSvc;
        iUrls.ResetAndDestroy();
        iFile.Close();
        iFs.Close();
    }
    TInt Now() { return (TInt)User::NTickCount(); }
    void Step(const char* aWhat)
    {
        TInt n = Now();
        LogF("STEP %s (+%d ms, total %d ms)", aWhat, n - iStepT, n - iT0);
        iStepT = n;
    }
    void Finish(const char* aWhy)
    {
        LogF("TEST end: %s (total %d ms)", aWhy, Now() - iT0);
        CActiveScheduler::Stop();
    }
    static TInt GuardCb(TAny* p) { ((CTest*)p)->Finish("guard timeout"); return 0; }

    void StartL()
    {
        User::LeaveIfError(iFs.Connect());
        iT0 = iStepT = Now();
        LogLine("TEST start (service_test)");
        iSvc = CService::NewL(iFs, KDataDirDefault, *this, KVer);
        Step("service created");
        iGuard = CPeriodic::NewL(CActive::EPriorityLow);
        iGuard->Start(180 * 1000000, 180 * 1000000, TCallBack(GuardCb, this));
        iSvc->EnsureSession();
    }

    // ---- MServiceObserver
    virtual void SessionReady(TInt, TInt aErr)
    {
        LogF("session err %d visitor-len %d", aErr, (TInt)iSvc->Session().S().visitor.size());
        Step("session");
        iSvc->Home();
    }
    virtual void HomeReady(TInt, const yt::Home& aHome, TBool)
    {
        TInt items = 0;
        for (size_t i = 0; i < aHome.shelves.size(); i++) items += (TInt)aHome.shelves[i].items.size();
        LogF("home: %d shelves, %d items, %d chips, cont=%d", (TInt)aHome.shelves.size(), items,
             (TInt)aHome.chips.size(), (TInt)aHome.cont.size());
        if (aHome.shelves.size()) {
            const yt::Shelf& s = aHome.shelves[0];
            LogF("home shelf0 '%s' (%d items) first '%s'", s.title.c_str(), (TInt)s.items.size(),
                 s.items.size() ? s.items[0].title.c_str() : "-");
        }
        Step("home parsed");
        _LIT(KQ, "arijit");
        iSvc->Search(KQ, "songs");
    }
    virtual void SearchReady(TInt, const yt::Vec<yt::Item>& aItems, const yt::Str&, TBool)
    {
        LogF("search: %d items", (TInt)aItems.size());
        Step("search");
        for (size_t i = 0; i < aItems.size(); i++) {
            if (aItems[i].kind == yt::KSong || aItems[i].kind == yt::KVideo) {
                LogF("picked '%s' - '%s' id %s", aItems[i].title.c_str(), aItems[i].artist.c_str(), aItems[i].id.c_str());
                iVid.Copy(tc::Ptr8(aItems[i].id));
                iSvc->Streams().Resolve(iVid, 1, 0, *this);
                return;
            }
        }
        Finish("search gave no song");
    }
    virtual void ServiceError(TInt aReq, TReqKind aKind, const TDesC& aMsg)
    {
        TBuf8<96> m;
        m.Copy(aMsg);
        m.Append(TChar(0));
        LogF("SERVICE ERROR req %d kind %d: %s", aReq, (TInt)aKind, (const char*)m.Ptr());
        Finish("service error");
    }

    // ---- resolve + download
    virtual void ResolveDone(TInt, TInt aErr, const CStreamInfo* aInfo)
    {
        if (aErr != KErrNone || !aInfo || aInfo->iSegUrls.Count() == 0) {
            LogF("resolve failed %d", aErr);
            Finish("resolve failed");
            return;
        }
        LogF("resolved: %d segments, total %d ms, dur %d ms, loud %d", aInfo->iSegUrls.Count(), aInfo->iTotalMs,
             aInfo->iDurMs, aInfo->iLoudnessCb);
        Step("resolve (player+master+media)");
        for (TInt i = 0; i < aInfo->iSegUrls.Count(); i++) {
            HBufC8* u = aInfo->iSegUrls[i]->Alloc();
            if (u) iUrls.Append(u);
        }
        TInt total = aInfo->iTotalMs > 0 ? aInfo->iTotalMs : aInfo->iDurMs;
        iAvgMs = total > 0 ? total / aInfo->iSegUrls.Count() : 10000;
        if (iAvgMs < 1000) iAvgMs = 1000;
        iNeed = Min(iUrls.Count(), (KWantMs + iAvgMs - 1) / iAvgMs);
        LogF("need %d segments (avg %d ms)", iNeed, iAvgMs);
        iFs.MkDirAll(KOut);
        if (iFile.Replace(iFs, KOut, EFileWrite) != KErrNone) { Finish("cannot create output"); return; }
        iSeg = 0;
        iSvc->Segments().FetchSegment(*iUrls[0], 100, 0, *this);
    }
    virtual void SegmentDone(TInt, TInt aErr, const TDesC8& aAdts)
    {
        if (aErr != KErrNone) { LogF("segment %d failed %d", iSeg, aErr); Finish("segment failed"); return; }
        iFile.Write(aAdts);
        iBytes += aAdts.Length();
        LogF("segment %d ok: %d bytes ADTS (total %d)", iSeg, aAdts.Length(), iBytes);
        Step("segment");
        iSeg++;
        if (iSeg < iNeed) { iSvc->Segments().FetchSegment(*iUrls[iSeg], 100 + iSeg, 0, *this); return; }
        iFile.Close();
        Step("download done");
        StartPlay();
    }

    // ---- play
    void StartPlay()
    {
        TRAPD(err, iPlayer = CPlayer::NewL(*this, iFs, iSvc->DataDir(), &iSvc->Streams(), &iSvc->Segments()));
        if (err != KErrNone) { LogF("CPlayer::NewL failed %d", err); Finish("player create failed"); return; }
        iPlayer->SetVolume(5);
        TInt e = iPlayer->PlayFile(KOut);
        LogF("PlayFile -> %d", e);
        iPlaying = ETrue;
    }
    virtual void PlayerStateChanged(TPlayerState aState)
    {
        LogF("player state %d", (TInt)aState);
        Step("player state");
    }
    virtual void PlayerPosition(TInt aPos, TInt aDur, TInt aAvail)
    {
        if (aPos - iLastPosLog >= 2000) {
            iLastPosLog = aPos;
            LogF("player pos %d / %d ms (avail %d)", aPos, aDur, aAvail);
        }
        if (aPos >= KPlayMs) { iPlayer->Stop(); Finish("played ok"); }
    }
    virtual void PlayerTrackEnded(const TQItem&) { Finish("track ended"); }
    virtual void PlayerError(TInt aCode, const TDesC& aMsg)
    {
        TBuf8<96> m;
        m.Copy(aMsg.Left(90));
        m.Append(TChar(0));
        LogF("PLAYER ERROR %d %s", aCode, (const char*)m.Ptr());
        Finish("player error");
    }
};

static void RunL()
{
    CActiveScheduler* as = new (ELeave) CActiveScheduler;
    CleanupStack::PushL(as);
    CActiveScheduler::Install(as);
    CTest* t = new (ELeave) CTest;
    CleanupStack::PushL(t);
    t->StartL();
    CActiveScheduler::Start();
    CleanupStack::PopAndDestroy(t);
    CleanupStack::PopAndDestroy(as);
}

TInt E32Main()
{
    CTrapCleanup* cleanup = CTrapCleanup::New();
    TRAPD(err, RunL());
    if (err) LogF("TEST failed %d", err);
    delete cleanup;
    return 0;
}
