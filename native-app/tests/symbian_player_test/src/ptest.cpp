// RetroYTM player test exe. Reads E:\retroytmn_player.ini, plays, logs to E:\retroytmn_log.txt.
//   path=E:\Music\song.aac     file to play (required)
//   path2=E:\Music\other.aac   optional second queue entry
//   mode=file | stream         file: local file; stream: the file is served as fake HLS segments
//                              (growing cache file, exercises progressive open + reopen)
//   secs=60                    run time before the exe exits (default 60)
//   actions=1                  pause at 10 s, resume at 13 s, seek to 30 s at 16 s
//   volume=5                   start volume step 0..10
//   chunk=40000                stream mode: bytes per fake segment (default 40000)
//   delay=1500                 stream mode: ms between fake segments (default 1500)
// Press the volume rocker while it plays: every key is logged with the counters.
#include <e32base.h>
#include <e32std.h>
#include <f32file.h>
#include "player.h"
#include "log.h"

_LIT(KIni, "E:\\retroytmn_player.ini");

struct TCfg
{
    TFileName iPath, iPath2;
    TBool iStream, iActions;
    TInt iSecs, iVolume, iChunk, iDelayMs;
    TCfg() : iStream(EFalse), iActions(EFalse), iSecs(60), iVolume(5), iChunk(40000), iDelayMs(1500) {}
};

static void LoadCfg(RFs& aFs, TCfg& c)
{
    RFile f;
    if (f.Open(aFs, KIni, EFileRead | EFileShareAny) != KErrNone) return;
    TBuf8<1024> b;
    f.Read(b);
    f.Close();
    TInt pos = 0;
    while (pos < b.Length()) {
        TPtrC8 rest = b.Mid(pos);
        TInt nl = rest.Locate('\n');
        TPtrC8 line = nl < 0 ? rest : rest.Left(nl);
        pos += nl < 0 ? rest.Length() : nl + 1;
        while (line.Length() && (line[line.Length() - 1] == '\r' || line[line.Length() - 1] == ' '))
            line.Set(line.Left(line.Length() - 1));
        TInt eq = line.Locate('=');
        if (eq < 1) continue;
        TPtrC8 k = line.Left(eq), v = line.Mid(eq + 1);
        TInt n = 0;
        TLex8 lex(v);
        lex.Val(n);
        if (k == _L8("path")) c.iPath.Copy(v);
        else if (k == _L8("path2")) c.iPath2.Copy(v);
        else if (k == _L8("mode")) c.iStream = (v == _L8("stream"));
        else if (k == _L8("secs")) c.iSecs = n;
        else if (k == _L8("actions")) c.iActions = n != 0;
        else if (k == _L8("volume")) c.iVolume = n;
        else if (k == _L8("chunk")) c.iChunk = n;
        else if (k == _L8("delay")) c.iDelayMs = n;
    }
}

// Fake network: resolve gives N segment urls, fetch serves slices of the file one by one.
class CFake : public CBase, public IStreamSource, public ISegmentFetcher
{
public:
    CFake(const TCfg& aCfg) : iCfg(aCfg), iData(NULL), iRobs(NULL), iSobs(NULL), iTag(0), iSeg(0),
                              iTimer(NULL), iLeft(0), iResolve(EFalse) {}
    ~CFake() { delete iTimer; delete iData; }
    void ConstructL(RFs& aFs)
    {
        RFile f;
        User::LeaveIfError(f.Open(aFs, iCfg.iPath, EFileRead | EFileShareAny));
        TInt size = 0;
        f.Size(size);
        iData = HBufC8::NewL(size);
        TPtr8 p = iData->Des();
        f.Read(p);
        f.Close();
        iTimer = CPeriodic::NewL(CActive::EPriorityStandard);
    }
    virtual TInt Resolve(const TDesC8&, TInt aTag, TInt, MResolveObserver& aObs)
    {
        iRobs = &aObs; iTag = aTag; iResolve = ETrue; iLeft = 1;
        Arm(300);
        return KErrNone;
    }
    virtual void CancelResolve(TInt) { iResolve = EFalse; iTimer->Cancel(); }
    virtual TInt FetchSegment(const TDesC8& aUrl, TInt aTag, TInt, MSegmentObserver& aObs)
    {
        TLex8 lex(aUrl.Mid(3));
        lex.Val(iSeg);
        iSobs = &aObs; iTag = aTag; iResolve = EFalse;
        Arm(iCfg.iDelayMs);
        return KErrNone;
    }
    virtual void Cancel(TInt) { iTimer->Cancel(); }
private:
    void Arm(TInt aMs)
    {
        iTimer->Cancel();
        iTimer->Start(aMs * 1000, aMs * 1000, TCallBack(Cb, this));
    }
    static TInt Cb(TAny* p) { ((CFake*)p)->Fire(); return 0; }
    void Fire()
    {
        iTimer->Cancel();
        TInt n = SegCount();
        if (iResolve) {
            CStreamInfo* info = new CStreamInfo;
            if (!info) return;
            for (TInt i = 0; i < n; i++) {
                TBuf8<16> u;
                u.Format(_L8("seg%d"), i);
                HBufC8* h = u.Alloc();
                info->iSegUrls.Append(h);
            }
            info->iTotalMs = 0;
            iResolve = EFalse;
            iRobs->ResolveDone(iTag, KErrNone, info);
            delete info;
        } else {
            TInt from = iSeg * iCfg.iChunk;
            TInt len = Min(iCfg.iChunk, iData->Length() - from);
            // cut at the ADTS frame boundaries so every segment holds whole frames
            TInt start = Boundary(from), end = (iSeg + 1 >= n) ? iData->Length() : Boundary(from + len);
            iSobs->SegmentDone(iTag, KErrNone, iData->Mid(start, end - start));
        }
    }
    TInt SegCount() { return (iData->Length() + iCfg.iChunk - 1) / iCfg.iChunk; }
    // first frame start at or after aPos (frames are walked from the file start)
    TInt Boundary(TInt aPos)
    {
        TInt p = 0, n = iData->Length();
        while (p < n && p < aPos) {
            const TUint8* d = iData->Ptr();
            if (p + 7 > n || d[p] != 0xFF) { p++; continue; }
            TInt len = ((d[p + 3] & 3) << 11) | (d[p + 4] << 3) | (d[p + 5] >> 5);
            p += len < 7 ? 1 : len;
        }
        return p < n ? p : n;
    }
    TCfg iCfg;
    HBufC8* iData;
    MResolveObserver* iRobs;
    MSegmentObserver* iSobs;
    TInt iTag, iSeg;
    CPeriodic* iTimer;
    TInt iLeft;
    TBool iResolve;
};

class CTest : public CBase, public MPlayerObserver
{
public:
    CTest(RFs& aFs) : iFs(aFs), iPlayer(NULL), iFake(NULL), iDriver(NULL), iSec(0), iTicks(0) {}
    ~CTest() { delete iDriver; delete iPlayer; delete iFake; }
    void ConstructL()
    {
        LoadCfg(iFs, iCfg);
        LogF("ptest start stream=%d secs=%d vol=%d", iCfg.iStream, iCfg.iSecs, iCfg.iVolume);
        if (iCfg.iPath.Length() == 0) { LogLine("ptest: no path= in the ini"); User::Leave(KErrArgument); }
        IStreamSource* src = NULL;
        ISegmentFetcher* fet = NULL;
        if (iCfg.iStream) {
            iFake = new (ELeave) CFake(iCfg);
            iFake->ConstructL(iFs);
            src = iFake; fet = iFake;
        }
        iPlayer = CPlayer::NewL(*this, iFs, _L("E:\\RetroYTMN\\"), src, fet);
        iPlayer->SetVolume(iCfg.iVolume);
        TInt e = iPlayer->StartVolumeKeys();
        LogF("ptest volume keys registered %d", e);
        RArray<TQItem> q;
        TQItem a;
        if (iCfg.iStream) {
            a.iId.Copy(_L("ptest1"));
            a.iTitle.Copy(_L("stream test"));
        } else {
            a.iId.Copy(_L("Lptest1"));
            a.iPath.Copy(iCfg.iPath);
            a.iTitle.Copy(_L("file test"));
        }
        q.Append(a);
        if (iCfg.iPath2.Length() > 0 && !iCfg.iStream) {
            TQItem b;
            b.iId.Copy(_L("Lptest2"));
            b.iPath.Copy(iCfg.iPath2);
            b.iTitle.Copy(_L("file test 2"));
            q.Append(b);
        }
        TRAP(e, iPlayer->PlayQueueL(q, 0));
        q.Close();
        LogF("ptest PlayQueue -> %d", e);
        iDriver = CPeriodic::NewL(CActive::EPriorityLow);
        iDriver->Start(1000000, 1000000, TCallBack(DriveCb, this));
    }
    // MPlayerObserver
    virtual void PlayerStateChanged(TPlayerState aS)
    {
        LogF("ptest state %d (0 idle 1 loading 2 playing 3 paused 4 error) buf %d%%", (TInt)aS, iPlayer->BufferPercent());
    }
    virtual void PlayerPosition(TInt aPos, TInt aDur, TInt aAvail)
    {
        if (++iTicks % 8 == 0)
            LogF("ptest pos %d / dur %d ms, avail %d, vol %d, keys seen %d presses %d restarts %d",
                 aPos, aDur, aAvail, iPlayer->Volume(), iPlayer->VolKeys().Seen(),
                 iPlayer->VolKeys().Presses(), iPlayer->VolKeys().Restarts());
    }
    virtual void PlayerTrackEnded(const TQItem&) { LogLine("ptest track ended"); }
    virtual void PlayerError(TInt aCode, const TDesC&)
    {
        LogF("ptest ERROR %d", aCode);
    }
    virtual void PlayerTrackChanged(TInt aI, const TQItem&) { LogF("ptest track %d", aI); }
    virtual void PlayerVolumeChanged(TInt aStep)
    {
        LogF("ptest volume step %d, keys seen %d presses %d", aStep, iPlayer->VolKeys().Seen(),
             iPlayer->VolKeys().Presses());
    }
private:
    static TInt DriveCb(TAny* p) { ((CTest*)p)->Drive(); return 0; }
    void Drive()
    {
        iSec++;
        if (iCfg.iActions) {
            if (iSec == 10) { LogLine("ptest action: pause"); iPlayer->Pause(); }
            if (iSec == 13) { LogLine("ptest action: resume"); iPlayer->Resume(); }
            if (iSec == 16) { LogLine("ptest action: seek 30000"); iPlayer->Seek(30000); }
        }
        if (iSec >= iCfg.iSecs || (iPlayer->State() == EPlayIdle && iSec > 5)) {
            LogF("ptest done: keys seen %d presses %d restarts %d", iPlayer->VolKeys().Seen(),
                 iPlayer->VolKeys().Presses(), iPlayer->VolKeys().Restarts());
            CActiveScheduler::Stop();
        }
    }
    RFs& iFs;
    TCfg iCfg;
    CPlayer* iPlayer;
    CFake* iFake;
    CPeriodic* iDriver;
    TInt iSec, iTicks;
};

static void RunL()
{
    RFs fs;
    User::LeaveIfError(fs.Connect());
    CleanupClosePushL(fs);
    CActiveScheduler* sched = new (ELeave) CActiveScheduler;
    CleanupStack::PushL(sched);
    CActiveScheduler::Install(sched);
    CTest* t = new (ELeave) CTest(fs);
    CleanupStack::PushL(t);
    t->ConstructL();
    CActiveScheduler::Start();
    CleanupStack::PopAndDestroy(3);
}

GLDEF_C TInt E32Main()
{
    __UHEAP_MARK;
    CTrapCleanup* cleanup = CTrapCleanup::New();
    TRAPD(err, RunL());
    LogF("ptest exit %d", err);
    delete cleanup;
    __UHEAP_MARKEND;
    return err;
}
