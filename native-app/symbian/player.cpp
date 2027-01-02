#include "player.h"
#include "log.h"
#include "level.h"

// start playing once this much audio is converted. Was 20 s = 3 HLS segments (~6.9 s each); a segment
// comes in 75-300 ms (25x realtime, 0.2.36 logs), so 2 are enough and the first audio is a segment sooner
static const TInt KStartMs = 12000;
static const TInt KRestartMs = 8000;     // restarting after the end of what we had
static const TInt KMaxRetry = 2;
static const TInt KMaxAttempt = 6;       // client chain retries via Resolve(aAttempt)
static const TInt KTickUs = 500000;
static const TInt KTicksPerMin = 60000000 / KTickUs;   // was 240 (a 0.25 s tick): sleep ran twice as long
static const TInt KErrSkipTicks = 12;    // 6 s before a failed song is skipped
static const TInt KSleepFadeTicks = 30000000 / KTickUs;  // the sleep timer fades out over its last 30 s
static const TInt KSleepEndFadeMs = 10000;               // "end of song": over the song's last 10 s
// "Cannot play" is mostly YouTube's bot check, which often clears by itself a little later:
// the song being started gets one retry at once and one after a short wait; the next song
// (fetched ahead while this one plays) gets quiet retries after 15 s and 60 s, so it is ready.
static const TInt KNowRetries = 2;
static const TInt KNowWaitSecs = 6;
static const TInt KNowWaitTicks = (TInt)(KNowWaitSecs * 1000000LL / KTickUs);
static const TInt KPreRetries = 2;
static const TInt KPreWaitTicks[KPreRetries] = { (TInt)(15 * 1000000LL / KTickUs), (TInt)(60 * 1000000LL / KTickUs) };

enum TDlState { EDlResolving, EDlLoading, EDlDone, EDlError };

static const TInt KAdtsRates[13] = { 96000, 88200, 64000, 48000, 44100, 32000, 24000,
                                     22050, 16000, 12000, 11025, 8000, 7350 };

// whole ADTS frames in aData
static void AdtsCount(const TDesC8& aD, TInt& aFrames, TInt& aRate)
{
    TInt pos = 0, n = aD.Length();
    aFrames = 0;
    aRate = 0;
    while (pos + 7 <= n) {
        if (aD[pos] == 0xFF && (aD[pos + 1] & 0xF6) == 0xF0) {
            TInt sr = (aD[pos + 2] >> 2) & 0x0F;
            TInt len = ((aD[pos + 3] & 3) << 11) | (aD[pos + 4] << 3) | (aD[pos + 5] >> 5);
            if (len >= 7 && sr <= 12) {
                if (pos + len > n) break;
                aFrames++;
                aRate = KAdtsRates[sr];
                pos += len;
                continue;
            }
        }
        pos++;
    }
}

static TInt NowStamp()
{
    TTime now, base(TDateTime(2000, EJanuary, 0, 0, 0, 0, 0));
    now.UniversalTime();
    TTimeIntervalSeconds s;
    now.SecondsFrom(base, s);
    return s.Int();
}

static void Id8(const TDesC& aId, TDes8& aOut)
{
    aOut.Copy(aId.Left(aOut.MaxLength()));
}

static TInt64 NowUs()
{
    TTime t;
    t.UniversalTime();
    return t.Int64();
}

// ------------------------------------------------------------------ download
class CDownload : public CBase
{
public:
    static CDownload* NewL(const TQItem& aItem, const TDesC& aPath, TInt aTag, TInt aPri)
    {
        CDownload* d = new (ELeave) CDownload;
        d->iItem = aItem;
        d->iPath.Copy(aPath);
        d->iTag = aTag;
        d->iPri = aPri;
        return d;
    }
    ~CDownload() { iSegs.ResetAndDestroy(); }
    TInt SecondsMs() const
    {
        if (!iRate) return 0;
        return (TInt)(((TInt64)iFrames * 1024000) / iRate);
    }
    TInt PercentDone() const
    {
        if (iSegs.Count() == 0) return -1;
        return iSi * 100 / iSegs.Count();
    }
    TQItem iItem;
    TFileName iPath;
    TInt iTag, iPri;
    TInt iState;
    RPointerArray<HBufC8> iSegs;
    TInt iSi, iFrames, iRate, iTotalMs, iDurMs, iLoudCb, iRetries, iAttempt;
    TInt iAutoTries;         // automatic retries after a failed start (the song itself, or the next one)
    TInt iWaitTicks;         // ticks left before the next automatic retry (0 = not waiting)
    TBuf<64> iError;
private:
    CDownload() : iState(EDlResolving), iSi(0), iFrames(0), iRate(0), iTotalMs(0), iDurMs(0),
                  iLoudCb(KNoLoudness), iRetries(0), iAttempt(0), iAutoTries(0), iWaitTicks(0) {}
};

// ------------------------------------------------------------------ setup
CPlayer::CPlayer(MPlayerObserver& aObs, RFs& aFs, IStreamSource* aSrc, ISegmentFetcher* aFetch)
    : iObs(aObs), iFs(aFs), iSrc(aSrc), iFetch(aFetch), iTagger(NULL), iQ(NULL), iCache(NULL),
      iHistory(NULL), iPlays(NULL), iStats(NULL), iCounted(EFalse), iVol(NULL), iKeyTarget(NULL), iFx(NULL), iTimer(NULL), iAudio(NULL), iDead(NULL),
      iPcm(NULL), iPcmDead(NULL), iPcmReady(EFalse), iState(EPlayIdle),
      iPosMs(0), iOpenedMs(0), iAudioDurMs(0), iLocalDurMs(0), iWantPlay(EFalse), iOpening(EFalse),
      iAudioReady(EFalse), iOffline(EFalse), iAutoplay(ETrue), iSleepAtEnd(EFalse), iFails(0), iErrTicks(0),
      iVolStep(5), iVolPm(500), iNextTag(1), iSleepMin(0), iTickCount(0), iLastToggleTick(0), iLevelOn(EFalse), iLevelPm(1000), iFadePm(1000), iXfadeMs(0), iRampPm(1000), iPressTimer(NULL), iXfadePm(1000), iAutoNext(EFalse), iStartAuto(EFalse), iXfadeTimer(NULL), iGainReader(NULL), iStallPos(-1), iStallTicks(0), iStallStage(0), iSleepUntilTick(0),
      iDl(NULL), iPre(NULL), iBg(NULL), iTapUs(0), iTapHow("")
{
}

CPlayer* CPlayer::NewL(MPlayerObserver& aObs, RFs& aFs, const TDesC& aDataDir,
                       IStreamSource* aSrc, ISegmentFetcher* aFetch)
{
    CPlayer* p = new (ELeave) CPlayer(aObs, aFs, aSrc, aFetch);
    CleanupStack::PushL(p);
    p->ConstructL(aDataDir);
    CleanupStack::Pop();
    return p;
}

void CPlayer::ConstructL(const TDesC& aDataDir)
{
    iDataDir.Copy(aDataDir);
    if (iDataDir.Length() == 0 || iDataDir[iDataDir.Length() - 1] != '\\') iDataDir.Append('\\');
    iFs.MkDirAll(iDataDir);
    LogLine("boot: player queue");
    iQ = CQueue::NewL();
    TFileName p(iDataDir);
    p.Append(_L("cache\\"));
    LogLine("boot: player cache");
    iCache = CCache::NewL(iFs, p);
    p.Copy(iDataDir);
    p.Append(_L("history.txt"));
    LogLine("boot: player history");
    iHistory = CHistory::NewL(iFs, p);
    p.Copy(iDataDir);
    p.Append(_L("plays"));
    iPlays = CPlayCounts::NewL(iFs, p);
    p.Copy(iDataDir);
    p.Append(_L("stats.txt"));
    iStats = CListenStats::NewL(iFs, p);
    LogLine("boot: player volkeys object");
    TRAPD(e, iVol = CVolKeys::NewL(*this));
    if (e != KErrNone) { LogF("boot: player volkeys failed %d", e); iVol = NULL; }
    LogLine("boot: player timer");
    iFx = CSoundFx::NewL();
    iTimer = CPeriodic::NewL(CActive::EPriorityStandard);
    p.Copy(iDataDir);
    p.Append(_L("downloads.txt"));
    LogLine("boot: player downloads list");
    TRAP(e, TItemFile::LoadL(iFs, p, iDownloads));
    if (e != KErrNone) { LogF("boot: player downloads list failed %d", e); iDownloads.Reset(); }
    for (TInt i = 0; i < iDownloads.Count(); i++)
        if (!IsSaved(iDownloads[i].iId)) iDlq.Append(iDownloads[i]);
}

CPlayer::~CPlayer()
{
    delete iPressTimer;
    delete iXfadeTimer;
    delete iStats;
    delete iPlays;
    delete iTimer;
    CloseAudio();
    delete iDead;
    delete iPcmDead;
    delete iFx;
    DeleteDl(iDl);
    DeleteDl(iPre);
    DeleteDl(iBg);
    delete iVol;
    delete iHistory;
    delete iCache;
    delete iQ;
    iDlq.Close();
    iDownloads.Close();
    iRefetched.Close();
}

// ------------------------------------------------------------------ helpers
void CPlayer::Changed() { iObs.PlayerChanged(); }

void CPlayer::SetState(TPlayerState aS)
{
    if (iState != aS) {
        iState = aS;
        iObs.PlayerStateChanged(aS);
    }
    UpdateTimer();
}

void CPlayer::SetError(TInt aCode, const TDesC& aMsg)
{
    iMessage.Copy(aMsg.Left(iMessage.MaxLength()));
    iErrTicks = 0;
    iFails++;
    iState = EPlayError;
    iObs.PlayerStateChanged(EPlayError);
    iObs.PlayerError(aCode, iMessage);
    UpdateTimer();
}

void CPlayer::UpdateTimer()
{
    TBool need = iState == EPlayLoading || iState == EPlayPlaying || iState == EPlayError ||
                 iDl || iPre || iBg || iDlq.Count() > 0;
    if (need && !iTimer->IsActive())
        iTimer->Start(KTickUs, KTickUs, TCallBack(TickCb, this));
    else if (!need && iTimer->IsActive())
        iTimer->Cancel();
}

TInt CPlayer::TickCb(TAny* aPtr)
{
    ((CPlayer*)aPtr)->Tick();
    return 0;
}

void CPlayer::SongPathFor(const TQItem& aItem, TDes& aOut)
{
    if (IsLocal(aItem)) aOut.Copy(aItem.iPath);
    else iCache->SongPath(aItem.iId, aOut);
}

TBool CPlayer::CachedItem(const TQItem& aItem)
{
    if (IsLocal(aItem)) {
        TEntry e;
        return iFs.Entry(aItem.iPath, e) == KErrNone;
    }
    return iCache->Exists(aItem.iId);
}

TBool CPlayer::IsCached(const TDesC& aId) { return iCache->Exists(aId); }

TBool CPlayer::IsSaved(const TDesC& aId)
{
    TCacheEntry* e = iCache->Find(aId);
    return e && !e->iPartial && iCache->Exists(aId);
}

TBool CPlayer::KeptFile(const TDesC& aId, TInt& aBytes, TInt& aMs)
{
    aBytes = 0; aMs = 0;
    TCacheEntry* e = iCache->Find(aId);
    if (!e || e->iPartial) return EFalse;
    TFileName path;
    if (e->iFile.Length()) path.Copy(e->iFile);
    else iCache->SongPath(aId, path);
    TEntry en;
    if (iFs.Entry(path, en) != KErrNone) return EFalse;
    aBytes = en.iSize;
    aMs = e->iDurMs;
    return ETrue;
}

TBool CPlayer::IsDownload(const TDesC& aId) const
{
    for (TInt i = 0; i < iDownloads.Count(); i++)
        if (iDownloads[i].iId == aId) return ETrue;
    return EFalse;
}

TBool CPlayer::KeepOffline(const TDesC& aId, TAny* aCtx)
{
    return ((CPlayer*)aCtx)->IsDownload(aId);
}

TBool CPlayer::CurDl()
{
    const TQItem* c = iQ->Current();
    return c && iDl && iDl->iItem.iId == c->iId;
}

void CPlayer::SaveCacheL()
{
    const TQItem* c = iQ->Current();
    iCache->TrimL(KeepOffline, this, c ? (const TDesC&)c->iId : (const TDesC&)KNullDesC);
}

// ------------------------------------------------------------------ queue ops
void CPlayer::PlayQueueL(const RQItemArray& aItems, TInt aIndex)
{
    TInt idx = iQ->SetItemsL(aItems, aIndex);
    if (idx < 0) return;
    iFails = 0;
    iMoreFor.Zero();
    StartL(idx);
}

TInt CPlayer::PlayFile(const TDesC& aPath)
{
    TQItem it;
    it.iPath.Copy(aPath);
    TParse p;
    p.Set(aPath, NULL, NULL);
    it.iId.Copy(_L("L:"));
    it.iId.Append(p.Name().Left(20));
    it.iTitle.Copy(p.Name().Left(it.iTitle.MaxLength()));
    RQItemArray a;
    a.Append(it);
    TRAPD(e, PlayQueueL(a, 0));
    a.Close();
    return e;
}

void CPlayer::AddNextL(const TQItem& aItem)
{
    if (iQ->Count() == 0) {
        RQItemArray a;
        CleanupClosePushL(a);
        User::LeaveIfError(a.Append(aItem));
        PlayQueueL(a, 0);
        CleanupStack::PopAndDestroy();
        return;
    }
    iQ->AddNextL(aItem);
    DropPrefetch();
    Changed();
}

void CPlayer::AddLastL(const TQItem& aItem)
{
    if (iQ->Count() == 0) { AddNextL(aItem); return; }
    iQ->AddLastL(aItem);
    Changed();
}

void CPlayer::SetQueueTailL(const RQItemArray& aItems)
{
    iQ->SetTailL(aItems);
    Changed();
}

TInt CPlayer::AppendItemsL(const RQItemArray& aItems)
{
    TInt n = iQ->AppendNewL(aItems);
    Changed();
    return n;
}

void CPlayer::RemoveAt(TInt aI)
{
    if (aI < 0 || aI >= iQ->Count()) return;
    TBuf<24> id = iQ->At(aI).iId;
    if (iQ->Remove(aI)) {
        if (iPre && iPre->iItem.iId == id) DropPrefetch();
        Changed();
    }
}

void CPlayer::MoveAt(TInt aI, TInt aD)
{
    if (iQ->Move(aI, aD)) {
        DropPrefetch();
        Changed();
    }
}

void CPlayer::SetShuffleL(TBool aOn)
{
    iQ->SetShuffleL(aOn);
    DropPrefetch();
    Changed();
}

TInt CPlayer::CycleRepeat()
{
    TInt r = iQ->CycleRepeat();
    Changed();
    return r;
}

void CPlayer::SetRepeat(TInt aR)
{
    iQ->SetRepeat(aR);
    Changed();
}

void CPlayer::WantMore()
{
    if (iOffline || !iAutoplay || iQ->Count() == 0 || iQ->Index() < iQ->Count() - 2 || iQ->Repeat() != ERepeatOff)
        return;
    const TQItem& last = iQ->At(iQ->Count() - 1);
    if (IsLocal(last)) return;
    if (iMoreFor != last.iId) {
        iMoreFor = last.iId;
        iObs.PlayerNeedMore(last);
    }
}

// ------------------------------------------------------------------ control
void CPlayer::Jump(TInt aIndex)
{
    if (aIndex >= 0 && aIndex < iQ->Count()) {
        iFails = 0;
        TRAPD(e, StartL(aIndex));
        if (e != KErrNone) SetError(e, _L("out of memory"));
    }
}

TBool CPlayer::CanPlay(const TQItem& aItem) { return !iOffline || IsLocal(aItem) || IsSaved(aItem.iId); }

void CPlayer::Next()
{
    TInt target = -1, n = iQ->Count();
    for (TInt k = 1; k <= n && target < 0; k++) {
        TInt i = iQ->Index() + k;
        if (i >= n) {
            if (iQ->Repeat() != ERepeatAll) break;
            i -= n;
        }
        if (CanPlay(iQ->At(i))) target = i;
    }
    if (target >= 0) {
        TRAPD(e, StartL(target));
        if (e != KErrNone) SetError(e, _L("out of memory"));
    } else {
        CloseAudio();
        iWantPlay = EFalse;
        SetState(EPlayIdle);
        Changed();
    }
}

void CPlayer::Prev()
{
    TInt i = iQ->Index() - 1;
    while (i >= 0 && !CanPlay(iQ->At(i))) i--;
    if (PositionMs() > 4000 || i < 0) Seek(0);
    else {
        TRAPD(e, StartL(i));
        if (e != KErrNone) SetError(e, _L("out of memory"));
    }
}

void CPlayer::Stop()
{
    CloseAudio();
    iWantPlay = EFalse;
    iPosMs = 0;
    SetState(EPlayIdle);
}

void CPlayer::PrepareAt(TInt aMs)
{
    iPosMs = aMs > 0 ? aMs : 0;   // MapcInitComplete / Resume seek here
    Pause();                      // loading -> paused: the open finishes paused
}

void CPlayer::Pause()
{
    if (iState == EPlayPlaying) {
        if (iPcm) {
            iPosMs = iPcm->PositionMs();
            iPcm->Pause();
        } else if (iAudio) {
            TTimeIntervalMicroSeconds p(0);
            if (iAudio->GetPosition(p) == KErrNone) iPosMs = (TInt)(p.Int64() / 1000);
            iAudio->Pause();
        }
        iWantPlay = EFalse;
        SetState(EPlayPaused);
    } else if (iState == EPlayLoading) {
        iWantPlay = EFalse;
        SetState(EPlayPaused);
    }
}

void CPlayer::Resume()
{
    if (iState != EPlayPaused) return;
    iWantPlay = ETrue;
    if (iPcm && iPcmReady) {
        iPcm->Play();
        if (iVol) iVol->Start();
        SetState(EPlayPlaying);
    } else if (iAudio && iAudioReady) {
        iAudio->SetPosition(TTimeIntervalMicroSeconds((TInt64)iPosMs * 1000));
        iAudio->Play();
        if (iVol) iVol->Start();       // re-register: the newest target gets the keys
        SetState(EPlayPlaying);
    } else {
        SetState(EPlayLoading);
        MaybeOpen();
    }
}

void CPlayer::Toggle()
{
    if (iState == EPlayPlaying) Pause();
    else if (iState == EPlayPaused) Resume();
    else if ((iState == EPlayIdle || iState == EPlayError) && iQ->Current()) {
        iFails = 0;
        TRAPD(e, StartL(iQ->Index()));
        if (e != KErrNone) SetError(e, _L("out of memory"));
    }
}

void CPlayer::Seek(TInt aMs)
{
    TInt avail = AvailableMs();
    if (aMs > avail - 1000) aMs = avail - 1000;
    if (aMs < 0) aMs = 0;
    iPosMs = aMs;
    if (iPcm && iPcmReady) {
        iPcm->SetPositionMs(aMs);
    } else if (iAudio && iAudioReady) {
        if (aMs >= iOpenedMs - 500 && CurDl() && iDl->iState != EDlDone) {
            // beyond what the open file holds: reopen once it has grown
            CloseAudio();
            if (iState == EPlayPlaying) SetState(EPlayLoading);
            MaybeOpen();
        } else {
            iAudio->SetPosition(TTimeIntervalMicroSeconds((TInt64)aMs * 1000));
        }
    }
    Changed();
}

TInt CPlayer::PositionMs()
{
    if (iState == EPlayPlaying && iPcm && iPcmReady) {
        iPosMs = iPcm->PositionMs();
    } else if (iState == EPlayPlaying && iAudio && iAudioReady) {
        TTimeIntervalMicroSeconds p(0);
        if (iAudio->GetPosition(p) == KErrNone) iPosMs = (TInt)(p.Int64() / 1000);
    }
    return iPosMs;
}

TInt CPlayer::AvailableMs()
{
    const TQItem* c = iQ->Current();
    if (!c) return 0;
    if (CurDl()) return iDl->SecondsMs();
    if (IsLocal(*c)) return iLocalDurMs;
    TCacheEntry* e = iCache->Find(c->iId);
    return e ? e->iSecsMs : 0;
}

TInt CPlayer::DurationMs()
{
    const TQItem* c = iQ->Current();
    if (!c) return 0;
    if (CurDl()) {
        if (iDl->iDurMs) return iDl->iDurMs;
        if (iDl->iTotalMs) return iDl->iTotalMs;
    }
    TCacheEntry* e = iCache->Find(c->iId);
    if (e && e->iDurMs) return e->iDurMs;
    if (IsLocal(*c) && iLocalDurMs) return iLocalDurMs;
    if (c->iDurSecs) return c->iDurSecs * 1000;
    return AvailableMs();
}

TInt CPlayer::BufferPercent()
{
    if (!iDl || iDl->iState == EDlDone || iDl->iState == EDlError) return -1;
    return iDl->PercentDone();
}

TInt CPlayer::LoudnessCb()
{
    const TQItem* c = iQ->Current();
    if (!c) return KNoLoudness;
    if (CurDl() && iDl->iLoudCb != KNoLoudness) return iDl->iLoudCb;
    TCacheEntry* e = iCache->Find(c->iId);
    return e ? e->iLoudCb : KNoLoudness;
}

// ------------------------------------------------------------------ volume
void CPlayer::ApplyVolume()
{
    TInt pm = iVolPm * LevelPm() / 1000;   // the levelling factor on top of the user's volume
    pm = pm * iFadePm / 1000;              // the sleep timer's fade-out
    pm = pm * iXfadePm / 1000;             // fade between songs
    pm = pm * iRampPm / 1000;              // the wake-up alarm
    if (iPcm) iPcm->SetVolumePm(pm);
    else if (iAudio && iAudioReady) iAudio->SetVolume(pm * iAudio->MaxVolume() / 1000);
}

// the sleep timer's fade (1/1000): smoothed a little, so the steps are not heard
void CPlayer::SetFade(TInt aPm)
{
    aPm = Max(0, Min(1000, aPm));
    if (aPm < 1000 && aPm > 0) aPm = aPm * aPm / 1000;   // ears hear loudness, not amplitude
    if (aPm == iFadePm) return;
    iFadePm = aPm;
    ApplyVolume();
}

// Fade between songs: the song fades out over its last seconds and the next one, started by that
// end, fades in over its first. (Not an overlap: the 808 plays one song at a time here.)
void CPlayer::SetXfade(TInt aSecs)
{
    iXfadeMs = aSecs > 0 ? Min(aSecs, 10) * 1000 : 0;
    if (!iXfadeMs) {
        if (iXfadeTimer) iXfadeTimer->Cancel();
        if (iXfadePm != 1000) { iXfadePm = 1000; ApplyVolume(); }
        return;
    }
    if (!iXfadeTimer) iXfadeTimer = CPeriodic::New(CActive::EPriorityStandard);
}

void CPlayer::SetRampPm(TInt aPm)
{
    aPm = Max(0, Min(1000, aPm));
    if (aPm == iRampPm) return;
    iRampPm = aPm;
    ApplyVolume();
}

// from the 0.5 s tick: the 50 ms steps run only near a song's start or end
void CPlayer::XfadeArm()
{
    if (!iXfadeTimer) return;
    TBool need = EFalse;
    if (iXfadeMs) {
        if (iAutoNext && (iState == EPlayLoading || iOpening || iPosMs < iXfadeMs + 1000)) need = ETrue;
        TInt dur = DurationMs();
        if (iState == EPlayPlaying && dur > 3 * iXfadeMs && dur - iPosMs < iXfadeMs + 1500) need = ETrue;
    }
    if (!need && iXfadePm != 1000 && iState != EPlayLoading) { iXfadePm = 1000; ApplyVolume(); }
    if (need && !iXfadeTimer->IsActive()) iXfadeTimer->Start(50000, 50000, TCallBack(XfadeCb, this));
    else if (!need && iXfadeTimer->IsActive()) iXfadeTimer->Cancel();
}

TInt CPlayer::XfadeCb(TAny* aSelf)
{
    static_cast<CPlayer*>(aSelf)->XfadeStep();
    return 0;
}

void CPlayer::XfadeStep()
{
    TInt pm = 1000;
    if (iXfadeMs && iState == EPlayPlaying && ((iPcm && iPcmReady) || (iAudio && iAudioReady))) {
        TInt pos = iPosMs;
        if (iPcm && iPcmReady) pos = iPcm->PositionMs();
        else {
            TTimeIntervalMicroSeconds p(0);
            if (iAudio->GetPosition(p) == KErrNone) pos = (TInt)(p.Int64() / 1000);
        }
        TInt dur = DurationMs();
        if (dur > 3 * iXfadeMs) {
            TInt left = dur - pos;
            TBool next = iQ->Repeat() != ERepeatOff || iQ->Index() + 1 < iQ->Count() || iAutoplay;
            if (next && !iSleepAtEnd && left < iXfadeMs) pm = Max(0, left) * 1000 / iXfadeMs;
            if (iAutoNext && pos < iXfadeMs) pm = Min(pm, Max(0, pos) * 1000 / iXfadeMs);
            else if (pos >= iXfadeMs) iAutoNext = EFalse;
            if (pm < 1000) pm = Max(0, pm) * pm / 1000;      // ears hear loudness, not amplitude
        }
    } else if (iXfadeMs && iAutoNext && (iState == EPlayLoading || iOpening)) {
        pm = 0;                              // the next song opens silent and fades in
    }
    if (pm != iXfadePm) { iXfadePm = pm; ApplyVolume(); }
}

void CPlayer::SetLevelling(TBool aOn, TGainReader aReader)
{
    iLevelOn = aOn;
    iGainReader = aReader;
    ApplyVolume();
}

// the levelling factor for the song about to open: its ReplayGain tag (a file on the phone) or
// the service's loudness (streamed / cached); none known = as it is
void CPlayer::UpdateLevel(const TDesC& aPath)
{
    iLevelPm = 1000;
    if (!iLevelOn) return;
    const TQItem* c = iQ->Current();
    if (!c) return;
    TInt level = yt::kLevelNone;
    if (IsLocal(*c)) {
        TInt g = iGainReader ? iGainReader(iFs, aPath) : (TInt)yt::kLevelNone;
        if (g != yt::kLevelNone) level = yt::LevelFromReplayGain(g);
    } else {
        TInt l = LoudnessCb();
        if (l != KNoLoudness) level = yt::LevelFromServiceLoudness(l);
    }
    iLevelPm = yt::LevelFactorPm(level);
    LogF("player level %d cB -> x%d/1000", level == yt::kLevelNone ? 0 : level, iLevelPm);
}

void CPlayer::SetVolume(TInt aStep)
{
    if (aStep < 0) aStep = 0;
    if (aStep > 10) aStep = 10;
    iVolStep = aStep;
    iVolPm = aStep * 100;
    ApplyVolume();
    iObs.PlayerVolumeChanged(iVolStep);
}

void CPlayer::SetVolumePm(TInt aPm)
{
    iVolPm = Max(0, Min(1000, aPm));
    iVolStep = (iVolPm + 50) / 100;
    ApplyVolume();
}

void CPlayer::SetVolumeStep(TInt aDelta) { SetVolume(iVolStep + aDelta); }

void CPlayer::VolumeKey(TInt aDir)
{
    if (iKeyTarget) { iKeyTarget->VolumeKey(aDir); return; }
    LogF("player volume key %d -> step %d", aDir, iVolStep + aDir);
    SetVolume(iVolStep + aDir);
}

void CPlayer::KeyEvent(const TDesC& aWhat)
{
    TBuf8<48> w;
    w.Copy(aWhat.Left(w.MaxLength()));
    LogF("key: %S", &w);
    iObs.PlayerButton(aWhat);
}

void CPlayer::MediaKey(TInt aCmd)
{
    if (iKeyTarget) { iKeyTarget->MediaKey(aCmd); return; }
    LogF("player media key %d (state %d)", aCmd, (TInt)iState);
    TBool playing = iState == EPlayPlaying || (iWantPlay && iState == EPlayLoading);
    switch (aCmd) {
    case 1: case 2: case 6: {
        if (iMulti.On() && iPressTimer) {
            // count the presses: twice = next, three times = previous (PressDue, when they stop)
            long now = (long)User::NTickCount();
            iMulti.Press(now);
            iPressTimer->Cancel();
            long w = iMulti.WaitMs(now);
            if (w >= 0) iPressTimer->Start((TInt)(w * 1000) + 1000, 10000000, TCallBack(PressCb, this));
            break;
        }
        // Earbuds track the play state themselves and drift out of sync with us (they send "play"
        // while we already play): any play/pause tap toggles. 0.5 s debounce against double sends.
        TUint now = User::NTickCount();
        if (iLastToggleTick && (TUint)(now - iLastToggleTick) < 500) return;
        iLastToggleTick = now ? now : 1;
        if (playing) Pause(); else Resume();
        break;
    }
    case 3: if (playing) Pause(); break;
    case 4: Next(); break;
    case 5: Prev(); break;
    default: break;
    }
}

void CPlayer::ReopenHere()
{
    const TQItem* c = iQ->Current();
    if (!c || iState == EPlayIdle || iState == EPlayError) return;
    TInt pos = iPosMs;
    if (iPcm && iPcmReady) pos = iPcm->PositionMs();
    else if (iAudio && iAudioReady) {
        TTimeIntervalMicroSeconds p(0);
        if (iAudio->GetPosition(p) == KErrNone) pos = (TInt)(p.Int64() / 1000);
    }
    TBool play = iWantPlay;
    LogF("player: reopen at %d ms", pos);
    CloseAudio();
    iPosMs = pos;
    iWantPlay = play;
    SetState(EPlayLoading);
    MaybeOpen();
    Changed();
}

void CPlayer::SetMultiPress(TBool aOn)
{
    if (aOn && !iPressTimer) iPressTimer = CPeriodic::New(CActive::EPriorityHigh);
    if (iPressTimer) iPressTimer->Cancel();
    iMulti.SetOn(aOn && iPressTimer ? true : false);
}

TInt CPlayer::PressCb(TAny* aSelf)
{
    static_cast<CPlayer*>(aSelf)->PressDue();
    return 0;
}

void CPlayer::PressDue()
{
    long now = (long)User::NTickCount();
    TInt out = iMulti.Due(now);
    if (out == yt::MultiPress::OutNone) {
        long w = iMulti.WaitMs(now);        // a press came late in the window: wait the rest
        iPressTimer->Cancel();
        if (w >= 0) iPressTimer->Start((TInt)(w * 1000) + 1000, 10000000, TCallBack(PressCb, this));
        return;
    }
    iPressTimer->Cancel();
    TBool playing = iState == EPlayPlaying || (iWantPlay && iState == EPlayLoading);
    LogF("key: headset button x%d", out == yt::MultiPress::OutToggle ? 1 : out == yt::MultiPress::OutNext ? 2 : 3);
    if (out == yt::MultiPress::OutNext) Next();
    else if (out == yt::MultiPress::OutPrev) Prev();
    else if (playing) Pause();
    else Resume();
}

void CPlayer::SetSleepMinutes(TInt aMin)
{
    iSleepMin = aMin > 0 ? aMin : 0;
    iSleepUntilTick = iTickCount + iSleepMin * KTicksPerMin;
    SetFade(1000);
}

// ------------------------------------------------------------------ start / open
void CPlayer::StartL(TInt aIndex)
{
    iAutoNext = iStartAuto;              // only a song that the one before started by ending fades in
    iStartAuto = EFalse;
    iXfadePm = iAutoNext ? 0 : 1000;     // (applied when it opens)
    CloseAudio();
    DeleteDl(iDl);                       // cancels what is still loading
    iQ->SetIndex(aIndex);
    iPosMs = 0;
    iWantPlay = ETrue;
    iCounted = EFalse;
    iMessage.Zero();
    iLocalDurMs = 0;
    TQItem item = iQ->At(aIndex);
    TRAPD(he, iHistory->AddL(item));
    iTapUs = IsLocal(item) ? 0 : NowUs();
    if (iPre && iPre->iItem.iId == item.iId) {
        iDl = iPre; iPre = NULL; iDl->iPri = 0;
        iTapHow = iDl->iState == EDlDone ? "prefetched" : "prefetching";
        if (iDl->iState == EDlError) { iDl->iAutoTries = 0; iDl->iWaitTicks = 0; }   // its own tries now
    } else if (iBg && iBg->iItem.iId == item.iId) {
        iDl = iBg; iBg = NULL; iDl->iPri = 0;
        iTapHow = "saving";
        Pump();
    } else if (CachedItem(item)) {
        iDl = NULL;
        iTapHow = "cached";
    } else {
        DropPrefetch();
        iTapHow = "stream";
        iDl = StartDownload(item, 0);
        if (!iDl) User::Leave(KErrNoMemory);
    }
    SetState(EPlayLoading);
    MaybeOpen();
    WantMore();
    iObs.PlayerTrackChanged(aIndex, item);
    Changed();
}

void CPlayer::MaybeOpen()
{
    const TQItem* c = iQ->Current();
    if (!c || !iWantPlay || iState == EPlayPlaying || iOpening) return;
    TFileName path;
    SongPathFor(*c, path);
    TInt secs = 0;
    if (iDl) {
        if (iDl->iState == EDlError) return;
        TInt need = iPosMs > 0 ? KRestartMs : KStartMs;
        if (iDl->iState != EDlDone && iDl->SecondsMs() - iPosMs < need) return;
        secs = iDl->SecondsMs();
    } else if (!IsLocal(*c)) {
        TCacheEntry* e = iCache->Find(c->iId);
        secs = e ? e->iSecsMs : 0;
    }
    OpenAudio(path, secs);
}

TBool CPlayer::IsPcmPath(const TDesC& aPath)
{
    TInt dot = aPath.LocateReverse('.');
    if (dot >= 0 && aPath.Mid(dot).CompareF(_L(".flac")) == 0) return ETrue;
    if (dot >= 0 && (aPath.Mid(dot).CompareF(_L(".ogg")) == 0 || aPath.Mid(dot).CompareF(_L(".oga")) == 0 ||
                     aPath.Mid(dot).CompareF(_L(".opus")) == 0)) return ETrue;   // Ogg Vorbis / Opus: own decoders
    if (dot >= 0 && (PcmOmtpOn() || PcmEqOn() || PcmVocalCut() > 0) && aPath.Mid(dot).CompareF(_L(".mp3")) == 0)
        return ETrue;   // own MP3 decode so the OMTP fix, the app's equaliser and karaoke reach MP3
    RFile f;
    TBool pcm = EFalse;
    if (f.Open(iFs, aPath, EFileRead | EFileShareAny) == KErrNone) {
        TBuf8<4> h;
        if (f.Read(h) == KErrNone && h.Length() == 4 &&
            h[0] == 'f' && h[1] == 'L' && h[2] == 'a' && h[3] == 'C')
            pcm = ETrue;
        f.Close();
    }
    return pcm;
}

void CPlayer::OpenAudio(const TDesC& aPath, TInt aSecsMs)
{
    CloseAudio();                    // iDead/iPcmDead may be the player whose callback we are in: Tick()/CloseAudio() free them later
    iOpening = ETrue;
    iOpenedMs = aSecsMs;
    LogF("player open %d ms avail", aSecsMs);
    UpdateLevel(aPath);
    if (IsPcmPath(aPath)) {
        LogLine("player pcm backend");
        TRAPD(pe, iPcm = CPcmAudio::NewL(*this, iFs));
        if (pe != KErrNone) {
            iOpening = EFalse;
            iPcm = NULL;
            HandleOpenFail(pe);
            return;
        }
        iPcmReady = EFalse;
        iPcm->Open(aPath);
        return;
    }
    TRAPD(e, iAudio = CMdaAudioPlayerUtility::NewFilePlayerL(aPath, *this));
    if (e != KErrNone) {
        iOpening = EFalse;
        iAudio = NULL;
        HandleOpenFail(e);
    }
}

void CPlayer::CloseAudio()
{
    iOpening = EFalse;
    iAudioReady = EFalse;
    iPcmReady = EFalse;
    if (iAudio) {
        if (iFx) iFx->Detach();      // the effects go before their player
        iAudio->Close();
        delete iDead;                // closed inside a callback is not safe to delete at once
        iDead = iAudio;
        iAudio = NULL;
    }
    if (iPcm) {
        iPcm->Close();
        delete iPcmDead;
        iPcmDead = iPcm;
        iPcm = NULL;
    }
}

void CPlayer::MapcInitComplete(TInt aError, const TTimeIntervalMicroSeconds& aDuration)
{
    if (!iAudio || !iOpening) return;
    iOpening = EFalse;
    if (aError != KErrNone) {
        LogF("player init failed %d", aError);
        HandleOpenFail(aError);
        return;
    }
    iAudioReady = ETrue;
    iAudioDurMs = (TInt)(aDuration.Int64() / 1000);
    const TQItem* c = iQ->Current();
    if (c && IsLocal(*c)) iLocalDurMs = iAudioDurMs;
    ApplyVolume();
    if (iFx) iFx->Attach(*iAudio);
    if (iPosMs > 0) iAudio->SetPosition(TTimeIntervalMicroSeconds((TInt64)iPosMs * 1000));
    if (!iWantPlay) {                     // paused while it was opening
        SetState(EPlayPaused);
        return;
    }
    iAudio->Play();
    if (iVol) iVol->Start();              // re-register the volume key target at every play
    iFails = 0;
    LogF("player playing dur %d ms, volume keys seen %d", iAudioDurMs, iVol ? iVol->Seen() : -1);
    LogFirstAudio();
    SetState(EPlayPlaying);
    if (!iDl && !iOffline) Prefetch();    // a saved song plays: get the next one ready meanwhile
    Changed();
}

void CPlayer::PcmOpened(TInt aError, TInt aDurMs)
{
    if (!iPcm || !iOpening) return;
    iOpening = EFalse;
    if (aError != KErrNone) {
        LogF("player pcm init failed %d", aError);
        HandleOpenFail(aError);
        return;
    }
    iPcmReady = ETrue;
    iAudioDurMs = aDurMs;
    const TQItem* c = iQ->Current();
    if (c && IsLocal(*c)) iLocalDurMs = iAudioDurMs;
    ApplyVolume();
    if (iPosMs > 0) iPcm->SetPositionMs(iPosMs);
    if (!iWantPlay) {
        SetState(EPlayPaused);
        return;
    }
    iPcm->Play();
    if (iVol) iVol->Start();
    iFails = 0;
    LogF("player pcm playing dur %d ms, volume keys seen %d", iAudioDurMs, iVol ? iVol->Seen() : -1);
    LogFirstAudio();
    SetState(EPlayPlaying);
    if (!iDl && !iOffline) Prefetch();    // a saved song plays: get the next one ready meanwhile
    Changed();
}

void CPlayer::PcmCompleted(TInt aError)
{
    if (!iPcm || iState != EPlayPlaying) return;
    TInt pm = iPcm->PositionMs();
    if (pm > iPosMs) iPosMs = pm;
    const TQItem* c = iQ->Current();
    if (!c) return;
    LogF("player pcm complete err %d pos %d", aError, iPosMs);
    if (aError != KErrNone && iPosMs + 3000 < DurationMs()) {
        HandleOpenFail(aError);
        return;
    }
    EndOfTrack();
}

void CPlayer::HandleOpenFail(TInt aErr)
{
    const TQItem* c = iQ->Current();
    if (!c) return;
    TQItem cur = *c;
    CloseAudio();
    if (!iDl && !IsLocal(cur) && iCache->Find(cur.iId)) {
        TBool done = EFalse;
        for (TInt i = 0; i < iRefetched.Count(); i++)
            if (iRefetched[i] == cur.iId) done = ETrue;
        if (!done) {
            // a cached file the player cannot open is broken: fetch it again once
            TBuf<24> id = cur.iId;
            iRefetched.Append(id);
            TRAP_IGNORE(iCache->RemoveL(cur.iId, ETrue));
            iDl = StartDownload(cur, 0);
            iPosMs = 0;
            SetState(EPlayLoading);
            Changed();
            return;
        }
    }
    SetError(aErr, _L("cannot play this file"));
    Changed();
}

void CPlayer::MapcPlayComplete(TInt aError)
{
    if (iState != EPlayPlaying || !iAudio) return;
    TTimeIntervalMicroSeconds p(0);
    if (iAudio->GetPosition(p) == KErrNone) {
        TInt pm = (TInt)(p.Int64() / 1000);
        if (pm > iPosMs) iPosMs = pm;
    }
    const TQItem* c = iQ->Current();
    if (!c) return;
    TInt more = IsLocal(*c) ? 0 : AvailableMs() - iOpenedMs;   // local files never grow
    TBool loading = CurDl() && iDl->iState != EDlDone && iDl->iState != EDlError;
    LogF("player play complete err %d pos %d more %d", aError, iPosMs, more);
    if (more > 1000 || loading) {
        // the file grew while we played: reopen where we stopped
        CloseAudio();
        SetState(EPlayLoading);
        MaybeOpen();
        return;
    }
    if (aError != KErrNone && iPosMs + 3000 < DurationMs()) {
        HandleOpenFail(aError);
        return;
    }
    EndOfTrack();
}

void CPlayer::EndOfTrack()
{
    TQItem cur = *iQ->Current();
    CloseAudio();
    iPosMs = 0;
    iObs.PlayerTrackEnded(cur);
    if (iSleepAtEnd) {
        iSleepAtEnd = EFalse;
        iWantPlay = EFalse;
        SetFade(1000);                   // full volume again for the next play
        SetState(EPlayPaused);
        iObs.PlayerSleepFired();
        return;
    }
    iStartAuto = iXfadeMs > 0;           // the StartL below fades its song in
    if (iQ->Repeat() == ERepeatOne) {
        TRAPD(e, StartL(iQ->Index()));
        if (e != KErrNone) SetError(e, _L("out of memory"));
    } else if (iQ->Index() + 1 < iQ->Count()) {
        TRAPD(e, StartL(iQ->Index() + 1));
        if (e != KErrNone) SetError(e, _L("out of memory"));
    } else if (iQ->Repeat() == ERepeatAll && iQ->Count() > 0) {
        TRAPD(e, StartL(0));
        if (e != KErrNone) SetError(e, _L("out of memory"));
    } else {
        iWantPlay = EFalse;
        SetState(EPlayIdle);
        Changed();
    }
    iStartAuto = EFalse;
}

// ------------------------------------------------------------------ tick
void CPlayer::Tick()
{
    iTickCount++;
    if (iDead) { delete iDead; iDead = NULL; }
    if (iBg && iBg->iState == EDlError) {
        DeleteDl(iBg);
        Pump();
        Changed();
    } else if (!iBg && iDlq.Count() > 0) {
        Pump();
    }
    if (iSleepMin > 0 && iTickCount >= iSleepUntilTick) {
        iSleepMin = 0;
        Pause();
        SetFade(1000);                   // full volume again for the next play
        iObs.PlayerSleepFired();
    } else if (iSleepMin > 0 && iState == EPlayPlaying && iSleepUntilTick - iTickCount <= KSleepFadeTicks) {
        SetFade((iSleepUntilTick - iTickCount) * 1000 / KSleepFadeTicks);
    } else if (iSleepAtEnd && iState == EPlayPlaying && DurationMs() > 2 * KSleepEndFadeMs &&
               DurationMs() - iPosMs <= KSleepEndFadeMs) {
        SetFade(Max(0, DurationMs() - iPosMs) * 1000 / KSleepEndFadeMs);
    }
    if (iPre && iPre->iState == EDlError && iPre->iAutoTries < KPreRetries && !iOffline) {
        if (iPre->iWaitTicks == 0) iPre->iWaitTicks = KPreWaitTicks[iPre->iAutoTries];
        if (--iPre->iWaitTicks == 0) {
            TQItem it = iPre->iItem;
            TInt tries = iPre->iAutoTries + 1;
            TBuf8<24> id8;
            Id8(it.iId, id8);
            LogF("player next %S: retry %d of %d", &id8, tries, KPreRetries);
            DropPrefetch();
            iPre = StartDownload(it, 1);
            if (iPre) iPre->iAutoTries = tries;
        }
    }
    XfadeArm();
    const TQItem* c = iQ->Current();
    if (c) {
        if (iDl && iDl->iState == EDlError && iDl->iItem.iId == c->iId) {
            if (iState == EPlayLoading && iDl->iAutoTries < KNowRetries && !iOpening && !iAudio && !iPcm) {
                // nothing plays yet: another full try (new session/client chain/connection) before
                // "Cannot play"; the second one after a short wait
                TBool now = iDl->iAutoTries == 0;
                if (!now && iDl->iWaitTicks == 0) {
                    iDl->iWaitTicks = KNowWaitTicks;
                    LogF("player: retry %d in %d s", iDl->iAutoTries + 1, KNowWaitSecs);
                }
                if (now || --iDl->iWaitTicks == 0) {
                    TQItem item = iDl->iItem;
                    TInt tries = iDl->iAutoTries + 1;
                    TBuf8<24> id8;
                    Id8(item.iId, id8);
                    TBuf8<64> why;
                    why.Copy(iDl->iError);
                    LogF("player %S: %S, retry %d of %d", &id8, &why, tries, KNowRetries);
                    DeleteDl(iDl);
                    iDl = StartDownload(item, 0);
                    if (iDl) iDl->iAutoTries = tries;
                    else SetError(KErrNoMemory, _L("out of memory"));
                    Changed();
                }
            } else if (iState != EPlayError) {
                if (iTapUs) LogF("perf: tap -> Cannot play %d ms (%s)", (TInt)((NowUs() - iTapUs) / 1000), iTapHow);
                iTapUs = 0;
                SetError(KErrGeneral, iDl->iError);
                Changed();
            } else if (++iErrTicks > KErrSkipTicks && iFails < 3 && iQ->Index() + 1 < iQ->Count()) {
                Next();
            }
        } else if (iState == EPlayLoading) {
            MaybeOpen();
        } else if (iState == EPlayPlaying && ((iPcm && iPcmReady) || (iAudio && iAudioReady))) {
            if (iPcm && iPcmReady) iPosMs = iPcm->PositionMs();
            else {
                TTimeIntervalMicroSeconds p(0);
                if (iAudio->GetPosition(p) == KErrNone) iPosMs = (TInt)(p.Int64() / 1000);
            }
            iObs.PlayerPosition(iPosMs, DurationMs(), AvailableMs());
            iStats->AddMs(c->iArtist, KTickUs / 1000);      // listening time
            // Most played: the song counts once it has played 30 s, or half of a shorter one
            if (!iCounted && iPosMs > 0 && (iPosMs >= 30000 || (DurationMs() > 0 && iPosMs * 2 >= DurationMs()))) {
                iCounted = ETrue;
                TRAP_IGNORE(iPlays->AddL(*c));
            }
            // stuck-playback watchdog: position frozen for 3 s while "playing" (seen on Bluetooth sinks)
            if (iPosMs != iStallPos) {
                iStallPos = iPosMs; iStallTicks = 0; iStallStage = 0;
            } else if (++iStallTicks >= 6 && iPosMs + 1500 < DurationMs()) {
                iStallTicks = 0;
                if (iStallStage == 0) {
                    LogF("player stalled at %d ms: pause/play kick", iPosMs);
                    iStallStage = 1;
                    if (iPcm && iPcmReady) { iPcm->Pause(); iPcm->Play(); }
                    else { iAudio->Pause(); iAudio->Play(); }
                } else {
                    LogF("player stalled at %d ms: reopen", iPosMs);
                    iStallStage = 0;
                    CloseAudio();
                    SetState(EPlayLoading);
                    MaybeOpen();
                }
            }
        } else {
            iStallPos = -1; iStallTicks = 0; iStallStage = 0;
        }
    }
    UpdateTimer();
}

// ------------------------------------------------------------------ downloads
CDownload* CPlayer::StartDownload(const TQItem& aItem, TInt aPri)
{
    TFileName path;
    iCache->SongPath(aItem.iId, path);
    CDownload* d = NULL;
    TRAPD(e, d = CDownload::NewL(aItem, path, iNextTag++, aPri));
    if (e != KErrNone) return NULL;
    RFile f;
    if (f.Replace(iFs, path, EFileWrite) == KErrNone) f.Close();
    if (!iSrc || !iFetch) {
        FailDl(d, _L("no network"));
        return d;
    }
    TBuf8<24> id8;
    Id8(aItem.iId, id8);
    TInt err = iSrc->Resolve(id8, d->iTag, 0, *this);
    if (err != KErrNone) FailDl(d, _L("cannot start"));
    UpdateTimer();
    return d;
}

void CPlayer::DeleteDl(CDownload*& aD)
{
    if (!aD) return;
    if (aD->iState == EDlResolving || aD->iState == EDlLoading) {
        if (iSrc) iSrc->CancelResolve(aD->iTag);
        if (iFetch) iFetch->Cancel(aD->iTag);
    }
    delete aD;
    aD = NULL;
}

CDownload* CPlayer::FindDl(TInt aTag)
{
    if (iDl && iDl->iTag == aTag) return iDl;
    if (iPre && iPre->iTag == aTag) return iPre;
    if (iBg && iBg->iTag == aTag) return iBg;
    return NULL;
}

void CPlayer::FailDl(CDownload* aD, const TDesC& aWhy)
{
    aD->iState = EDlError;
    aD->iError.Copy(aWhy.Left(aD->iError.MaxLength()));
    TBuf8<24> id8;
    Id8(aD->iItem.iId, id8);
    TBuf8<64> why;
    why.Copy(aWhy.Left(why.MaxLength()));
    LogF("player download %S failed: %S", &id8, &why);
    Changed();
}

// first audio of a song started from the queue (tap, next, auto-advance): "perf: tap -> first audio"
void CPlayer::LogFirstAudio()
{
    if (!iTapUs) return;
    LogF("perf: tap -> first audio %d ms (%s, %d ms buffered)", (TInt)((NowUs() - iTapUs) / 1000), iTapHow, iOpenedMs);
    iTapUs = 0;
}

void CPlayer::ResolveDone(TInt aTag, TInt aErr, const CStreamInfo* aInfo)
{
    CDownload* d = FindDl(aTag);
    if (!d || d->iState != EDlResolving) return;
    if (aErr != KErrNone || !aInfo || aInfo->iSegUrls.Count() == 0) {
        TBuf<64> why;
        if (aErr == KErrNone || aErr == KErrNotFound) why.Copy(_L("no playable stream"));
        else why.Format(_L("network error %d"), aErr);    // RTLS code from the stream source
        FailDl(d, why);
        return;
    }
    d->iSegs.ResetAndDestroy();
    for (TInt i = 0; i < aInfo->iSegUrls.Count(); i++) {
        HBufC8* u = aInfo->iSegUrls[i]->Alloc();
        if (!u || d->iSegs.Append(u) != KErrNone) { delete u; FailDl(d, _L("out of memory")); return; }
    }
    d->iSi = 0;
    d->iFrames = 0;
    d->iRate = 0;
    d->iDurMs = aInfo->iDurMs;
    d->iTotalMs = aInfo->iTotalMs;
    d->iLoudCb = aInfo->iLoudnessCb;
    d->iState = EDlLoading;
    RFile f;                              // a retry after a refused first segment starts the file again
    if (f.Replace(iFs, d->iPath, EFileWrite) == KErrNone) f.Close();
    LogF("player resolved %d segments, %d ms", d->iSegs.Count(), d->iTotalMs);
    NextSeg(d);
}

void CPlayer::NextSeg(CDownload* aD)
{
    TInt err = iFetch->FetchSegment(*aD->iSegs[aD->iSi], aD->iTag, aD->iPri, *this);
    if (err != KErrNone) FailDl(aD, _L("download failed"));
}

void CPlayer::SegmentDone(TInt aTag, TInt aErr, const TDesC8& aAdts)
{
    CDownload* d = FindDl(aTag);
    if (!d || d->iState != EDlLoading) return;
    TInt frames = 0, rate = 0;
    if (aErr == KErrNone) {
        AdtsCount(aAdts, frames, rate);
        if (frames == 0) {
            FailDl(d, _L("unsupported audio format"));
            return;
        }
    } else {
        if (d->iSi == 0 && aErr != KErrCancel && d->iAttempt + 1 < KMaxAttempt && iSrc) {
            // the first segment is refused: ask the source for its next client
            d->iAttempt++;
            d->iState = EDlResolving;
            TBuf8<24> id8;
            Id8(d->iItem.iId, id8);
            if (iSrc->Resolve(id8, d->iTag, d->iAttempt, *this) != KErrNone) FailDl(d, _L("download failed"));
            return;
        }
        d->iRetries++;
        if (d->iRetries <= KMaxRetry) {
            LogF("player segment %d failed %d, retry", d->iSi, aErr);
            NextSeg(d);
        } else {
            FailDl(d, _L("download failed"));
        }
        return;
    }
    d->iRetries = 0;
    RFile f;
    TInt e = f.Open(iFs, d->iPath, EFileWrite | EFileShareAny);
    if (e == KErrNotFound) e = f.Create(iFs, d->iPath, EFileWrite | EFileShareAny);
    if (e == KErrNone) {
        TInt end = 0;
        f.Seek(ESeekEnd, end);
        e = f.Write(aAdts);
        f.Close();
    }
    if (e != KErrNone) {
        FailDl(d, _L("cannot write the song file"));
        return;
    }
    d->iFrames += frames;
    if (rate) d->iRate = rate;
    d->iSi++;
    Changed();
    if (d->iSi >= d->iSegs.Count()) {
        DownloadDone(d);
        return;
    }
    if (d == iDl) MaybeOpen();
    NextSeg(d);
}

void CPlayer::DownloadDone(CDownload* aD)
{
    aD->iState = EDlDone;
    TCacheEntry e;
    e.iId = aD->iItem.iId;
    e.iSecsMs = aD->SecondsMs();
    e.iPartial = 0;
    e.iTime = NowStamp();
    e.iDurMs = aD->iDurMs ? aD->iDurMs : aD->iTotalMs;
    e.iLoudCb = aD->iLoudCb;
    TQItem item = aD->iItem;
    TRAPD(pe, iCache->PutL(e));
    Export(item);
    TRAP_IGNORE(SaveCacheL());
    LogF("player download done %d ms", e.iSecsMs);
    if (aD == iBg) {
        DeleteDl(iBg);
        Pump();
    } else if (aD == iDl) {
        MaybeOpen();
        Prefetch();
    }
    Changed();
}

void CPlayer::Prefetch()
{
    TInt nxt = iQ->Index() + 1;
    if (nxt >= iQ->Count() || iPre) return;
    const TQItem& it = iQ->At(nxt);
    if (CachedItem(it) || (iBg && iBg->iItem.iId == it.iId)) return;
    iPre = StartDownload(it, 1);
}

void CPlayer::DropPrefetch()
{
    if (!iPre) return;
    TFileName p(iPre->iPath);
    DeleteDl(iPre);
    iFs.Delete(p);
}

void CPlayer::Pump()
{
    if (iBg) return;
    while (iDlq.Count() > 0) {
        TQItem it = iDlq[0];
        iDlq.Remove(0);
        if (IsSaved(it.iId)) continue;
        TBool busy = EFalse;
        if (iDl && iDl->iItem.iId == it.iId && iDl->iState != EDlError) busy = ETrue;
        if (iPre && iPre->iItem.iId == it.iId && iPre->iState != EDlError) busy = ETrue;
        if (busy) continue;
        iBg = StartDownload(it, 1);
        return;
    }
}

// ------------------------------------------------------------------ offline / export
TDownloadState CPlayer::DownloadState(const TDesC& aId)
{
    if (!IsDownload(aId)) return EDlsNone;
    CDownload* ds[3] = { iBg, iDl, iPre };
    for (TInt i = 0; i < 3; i++)
        if (ds[i] && ds[i]->iItem.iId == aId && (ds[i]->iState == EDlResolving || ds[i]->iState == EDlLoading))
            return EDlsLoading;
    for (TInt i = 0; i < iDlq.Count(); i++)
        if (iDlq[i].iId == aId) return EDlsQueued;
    if (iCache->Exists(aId)) {
        TCacheEntry* e = iCache->Find(aId);
        return (e && e->iPartial) ? EDlsPartial : EDlsDone;
    }
    return EDlsError;
}

static void SaveDownloads(RFs& aFs, const TDesC& aDir, const RQItemArray& aItems)
{
    TFileName p(aDir);
    p.Append(_L("downloads.txt"));
    TRAP_IGNORE(TItemFile::SaveL(aFs, p, aItems));
}

TInt CPlayer::Download(const TQItem& aItem)
{
    if (IsDownload(aItem.iId) || IsLocal(aItem)) return 0;
    if (iDownloads.Insert(aItem, 0) != KErrNone) return 0;
    if (!IsSaved(aItem.iId)) iDlq.Append(aItem);
    else Export(aItem);    // already cached from streaming: no download will finish, so copy it now
    SaveDownloads(iFs, iDataDir, iDownloads);
    TRAP_IGNORE(SaveCacheL());
    Pump();
    UpdateTimer();
    Changed();
    return 1;
}

void CPlayer::RemoveDownload(const TDesC& aId)
{
    for (TInt i = 0; i < iDownloads.Count(); i++)
        if (iDownloads[i].iId == aId) { iDownloads.Remove(i); break; }
    for (TInt i = 0; i < iDlq.Count(); i++)
        if (iDlq[i].iId == aId) { iDlq.Remove(i); break; }
    if (iBg && iBg->iItem.iId == aId) {
        TFileName p(iBg->iPath);
        DeleteDl(iBg);
        iFs.Delete(p);
    }
    const TQItem* c = iQ->Current();
    if (!(c && c->iId == aId) && iCache->Find(aId)) TRAP_IGNORE(iCache->RemoveL(aId, ETrue));
    SaveDownloads(iFs, iDataDir, iDownloads);
    Pump();
    Changed();
}

TInt CPlayer::RetryDownloads()
{
    TInt n = 0;
    for (TInt i = 0; i < iDownloads.Count(); i++) {
        TDownloadState s = DownloadState(iDownloads[i].iId);
        if (s == EDlsError || s == EDlsPartial) { iDlq.Append(iDownloads[i]); n++; }
    }
    Pump();
    UpdateTimer();
    Changed();
    return n;
}

void CPlayer::SetExportDir(const TDesC& aDir)
{
    iExportDir.Copy(aDir);
    if (iExportDir.Length() > 0 && iExportDir[iExportDir.Length() - 1] != '\\') iExportDir.Append('\\');
}

TInt CPlayer::ExportSaved()
{
    TInt n = 0;
    for (TInt i = 0; i < iDownloads.Count(); i++) {
        TCacheEntry* e = iCache->Find(iDownloads[i].iId);
        if (!e || e->iPartial || e->iFile.Length() > 0) continue;
        if (iDl && iDl->iItem.iId == iDownloads[i].iId) continue;   // playing from that file
        TQItem it = iDownloads[i];
        Export(it);
        e = iCache->Find(it.iId);
        if (e && e->iFile.Length() > 0) n++;
    }
    return n;
}

TInt CPlayer::ClearCache()
{
    const TQItem* c = iQ->Current();
    return iCache->ClearL(KeepOffline, this, c ? (const TDesC&)c->iId : (const TDesC&)KNullDesC);
}

// A finished offline song goes to the chosen folder as 'Artist - Title.aac' with an ID3 tag.
void CPlayer::Export(const TQItem& aItem)
{
    TCacheEntry* e = iCache->Find(aItem.iId);
    if (iExportDir.Length() == 0 || !e || e->iPartial || !IsDownload(aItem.iId)) {
        if (iExportDir.Length() > 0) LogF("player export skip: entry %d partial %d download %d", e ? 1 : 0, e ? (TInt)e->iPartial : -1, IsDownload(aItem.iId) ? 1 : 0);
        return;
    }
    TFileName src;
    iCache->SongPath(aItem.iId, src);
    TFileName name;
    if (iTagger) iTagger->FileName(aItem.iTitle, aItem.iArtist, aItem.iAlbum, name);
    else {
        name.Copy(aItem.iArtist.Left(60));
        if (name.Length()) name.Append(_L(" - "));
        name.Append(aItem.iTitle.Left(100));
        name.Append(_L(".aac"));
    }
    for (TInt i = 0; i < name.Length(); i++) {
        TUint16 ch = name[i];
        if (ch == '\\' || ch == '/' || ch == ':' || ch == '*' || ch == '?' || ch == '"' ||
            ch == '<' || ch == '>' || ch == '|' || ch < 32) name[i] = '_';
    }
    if (name.Length() < 5) { name.Copy(aItem.iId); name.Append(_L(".aac")); }
    TFileName dest(iExportDir);
    dest.Append(name.Left(Max(0, KMaxFileName - dest.Length() - 40)));
    TEntry te;
    if (iFs.Entry(dest, te) == KErrNone) {
        dest.SetLength(dest.Length() - 4);
        dest.Append(_L(" ("));
        dest.Append(aItem.iId);
        dest.Append(_L(").aac"));
    }
    TInt me = iFs.MkDirAll(dest);
    if (me != KErrNone && me != KErrAlreadyExists) LogF("player export: mkdir failed %d", me);
    RFile in, out;
    TInt oe = in.Open(iFs, src, EFileRead | EFileShareAny);
    if (oe != KErrNone) { LogF("player export: open source failed %d", oe); return; }
    oe = out.Replace(iFs, dest, EFileWrite);
    if (oe != KErrNone) { LogF("player export: create failed %d", oe); in.Close(); return; }
    TInt err = KErrNone;
    HBufC8* tag = NULL;
    if (iTagger) TRAP_IGNORE(tag = iTagger->Id3HeaderL(aItem.iTitle, aItem.iArtist, aItem.iAlbum));
    if (tag && tag->Length() > 0) err = out.Write(*tag);
    delete tag;
    HBufC8* buf = HBufC8::New(16384);
    if (!buf) err = KErrNoMemory;
    while (err == KErrNone) {
        TPtr8 p = buf->Des();
        err = in.Read(p);
        if (err != KErrNone || p.Length() == 0) break;
        err = out.Write(p);
    }
    delete buf;
    in.Close();
    out.Close();
    if (err != KErrNone) {
        iFs.Delete(dest);
        LogF("player export failed %d", err);
        return;
    }
    LogF("player exported %d ms ok", e->iSecsMs);
    e->iFile.Copy(dest);
    TRAP_IGNORE(iCache->SaveL());    // Export() is not an L function: no leave may escape into a callback
    iFs.Delete(src);
}
