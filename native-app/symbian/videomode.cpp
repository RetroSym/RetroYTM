// videomode: see videomode.h
#include <badesca.h>
#include <coemain.h>
#include <w32std.h>
#include <mmf/common/mmferrors.h>
#include "videomode.h"
#include "player.h"
#include "ui_gfx.h"
#include "textconv.h"
#include "log.h"
#include "thumbs.h"

static const TInt KQualityCap = 720;

CVideoMode* CVideoMode::NewL(CNetHub& aHub, CYtSession& aSess, RFs& aFs, CPlayer& aPlayer, MVideoModeHost& aHost)
{
    CVideoMode* self = new (ELeave) CVideoMode(aHub, aSess, aFs, aPlayer, aHost);
    CleanupStack::PushL(self);
    self->ConstructL();
    CleanupStack::Pop(self);
    return self;
}

CVideoMode::CVideoMode(CNetHub& aHub, CYtSession& aSess, RFs& aFs, CPlayer& aPlayer, MVideoModeHost& aHost)
    : iHub(aHub), iSess(aSess), iFs(aFs), iPlayer(aPlayer), iHost(aHost), iFetch(NULL), iScreen(NULL),
      iPanelHost(NULL), iPanel(NULL), iLook(NULL), iResolving(EFalse), iIsVideo(EFalse), iWasPlaying(EFalse),
      iSameMoment(EFalse), iStartVideoMs(0), iLastVideoMs(0), iKeptMs(0), iPanelDown(EFalse)
{
}

void CVideoMode::ConstructL()
{
    iFetch = CVideoFetch::NewL(iHub, iSess, iFs, *this);
    iLook = new (ELeave) CAvLookup(iHub, iSess, *this);
    iLeaveTimer = CPeriodic::NewL(CActive::EPriorityStandard);
}

CVideoMode::~CVideoMode()
{
    delete iLook;
    delete iLeaveTimer;
    if (iScreen && iScreen->Shown()) { iScreen->Hide(); iPlayer.SetKeyTarget(NULL); }
    delete iScreen;
    delete iFetch;
    delete iPanel;
}

TInt CVideoMode::State() const
{
    if (Shown()) return 1;
    return iResolving ? 2 : 0;
}

// ------------------------------------------------------------------ the switch
void CVideoMode::VideoL(const TDesC8& aId, const TDesC& aTitle, const TDesC& aArtist, TBool aIsVideo)
{
    EndLeave();
    if (Shown()) { if (Mini() && !Bare()) VideoExpand(); return; }
    if (aId.Length() == 0 || aId.Length() > iSongId.MaxLength() || aId.Left(4) == _L8("loc:")) {
        iHost.VmToast(_L("Video not available"));
        return;
    }
    iSongId = aId;
    iTitle.Copy(aTitle.Left(iTitle.MaxLength()));
    iArtist.Copy(aArtist.Left(iArtist.MaxLength()));
    iIsVideo = aIsVideo;
    iOnAtTap = iPlayer.State() == EPlayPlaying || iPlayer.State() == EPlayLoading;
    if (iPairFor == iSongId) { Resolved(ETrue); return; }     // asked before: no new request
    iResolving = ETrue;
    iHost.VmChanged();
    LogLine("video mode: looking for the song's video");
    iLook->Start(iSongId, iTitle, iArtist, iIsVideo);
}

void CVideoMode::Know(const TDesC8& aSongId, const TDesC8& aVideoId)
{
    if (iPairFor == aSongId || aSongId.Length() > iPairFor.MaxLength()) return;
    iPair = yt::AvPair();
    iPair.videoId = tc::Str8(aVideoId);
    iPairFor = aSongId;
}

void CVideoMode::AvFound(TBool aOk, const yt::AvPair& aPair)
{
    if (!iResolving) return;
    iPair = aPair;
    if (aOk && !aPair.videoId.empty()) iPairFor = iSongId;
    else iPairFor.Zero();                   // the next tap looks again
    Resolved(aOk);
}

void CVideoMode::Resolved(TBool aOk)
{
    iResolving = EFalse;
    // the song changed while YouTube Music answered: nothing to do
    const TQItem* cur = iPlayer.Current();
    TBuf8<16> curId;
    if (cur && cur->iId.Length() <= curId.MaxLength()) curId.Copy(cur->iId);
    if (curId != iSongId) { iHost.VmChanged(); return; }
    if (!aOk) {
        iHost.VmChanged();
        iHost.VmToast(_L("Could not reach YouTube Music for the video"));
        return;
    }
    if (iPair.videoId.empty() || iPair.videoId.size() > (size_t)iVideoId.MaxLength()) {
        iHost.VmChanged();
        iHost.VmToast(_L("Video not available"));
        return;
    }
    iVideoId.Copy(tc::Ptr8(iPair.videoId));
    iLower = 0;
    TRAPD(err, Enter());
    if (err != KErrNone) {
        LogF("video mode: enter %d", err);
        iHost.VmToast(_L("Could not open the video screen"));
    }
    iHost.VmChanged();
}

void CVideoMode::TrackChanged()
{
    const TQItem* cur = iPlayer.Current();
    TBuf8<16> curId;
    if (cur && cur->iId.Length() <= curId.MaxLength()) curId.Copy(cur->iId);
    if (iResolving && curId != iSongId) {
        iLook->Cancel();
        iResolving = EFalse;
        iHost.VmChanged();
    }
    if (curId != iKeptFor) iKeptFor.Zero();     // another song: its video starts from the beginning
}

// the video's place for the next time it is asked for (at its very end: from the beginning)
void CVideoMode::KeepPlace(TInt aMs)
{
    TInt len = iScreen->LengthMs();
    iKeptMs = len > 0 && aMs > len - 3000 ? 0 : aMs;
    iKeptFor = iSongId;
}

// the song pauses; the video starts where it was left, else from 0:00, or where the song was
// (through the segment map)
void CVideoMode::Enter()
{
    TPlayerState st = iPlayer.State();
    iWasPlaying = st == EPlayPlaying || st == EPlayLoading;
    TInt songMs = iPlayer.PositionMs();
    iPlayer.Pause();
    iSameMoment = iHost.VmSameMoment();
    iStartVideoMs = iSameMoment ? (TInt)yt::SongToVideoMs(iPair, songMs)
                                 : (iKeptFor == iSongId ? iKeptMs : 0);
    iLastVideoMs = iStartVideoMs;
    if (!iScreen) {
        iScreen = CVideoScreen::NewL(*this);
        iScreen->SetPanel(this);
        iScreen->SetPreview(this);
    }
    iPlayer.SetKeyTarget(iScreen);
    iScreen->SetVolumeStep(iPlayer.Volume());
    iFetch->SetExact(EFalse);           // one on the phone plays, whatever its quality
    iScreen->CloseVideo();
    if (iHost.VmBare()) {
        iMiniRect = TRect();
        iScreen->ShowBareL(iTitle, iArtist);
        if (iOnAtTap && !iWasPlaying) iScreen->Pause();     // paused while the video was looked up
        LogF("video mode: song at %d ms -> video at %d ms, in the player", songMs, iStartVideoMs);
        StartFetch(iStartVideoMs);
        return;
    }
    iScreen->ShowL(iTitle, iArtist);
    if (iOnAtTap && !iWasPlaying) iScreen->Pause();
    // the app is turned sideways already (Auto rotation): the video takes the whole screen
    TSize scr = CCoeEnv::Static()->ScreenDevice()->SizeInPixels();
    if (scr.iWidth > scr.iHeight) iScreen->SetLandscape(ETrue);
    LogF("video mode: song at %d ms -> video at %d ms", songMs, iStartVideoMs);
    StartFetch(iStartVideoMs);
}

void CVideoMode::StartFetch(TInt aVideoMs)
{
    TBuf<16> q;
    q.Format(_L("%dp"), AskHeight());
    iScreen->SetQualityLabel(q);
    iScreen->SetProgress(_L("Getting the video"), 0);
    if (iFetch->Busy()) iFetch->Cancel();
    TInt err = iFetch->Start(iVideoId, AskHeight(), EFalse, aVideoMs);
    LogF("video mode: fetch start %d", err);
    if (err != KErrNone) {
        TBuf<64> m;
        m.Format(_L("Could not start the video (%d)"), err);
        iScreen->SetMessage(m);
    }
}

void CVideoMode::Song()
{
    if (iResolving) {
        // still looking: stay with the song
        iLook->Cancel();
        iResolving = EFalse;
        iHost.VmChanged();
        return;
    }
    if (Shown()) Leave(EFalse);
}

// back to the song: where it was paused, or at the moment the video was at (or the next song)
void CVideoMode::Leave(TBool aNext, TBool aResume)
{
    if (!iScreen || iLeaving) return;
    if (aNext) {
        TInt k = iHost.VmNextVideo();
        if (k == 1) return;
        if (k == 2) aNext = aResume = EFalse;
    }
    iLeaveNext = aNext;
    iLeaveResume = aResume;
    if (!iScreen->Bare()) { DoLeave(); return; }
    // closing the phone's video player stands still for about a second: the player's page shows
    // the cover first, else its hole for the picture stays black that long
    iLeaving = ETrue;
    iHost.VmChanged();
    iLeaveTimer->Cancel();
    iLeaveTimer->Start(80000, 80000, TCallBack(LeaveCb, this));
}

void CVideoMode::DoLeave()
{
    iLeaveTimer->Cancel();
    TBool aNext = iLeaveNext, aResume = iLeaveResume;
    iLeaving = EFalse;
    TBool hadVideo = iScreen->HasVideo();
    TInt vMs = hadVideo ? iScreen->PositionMs() : iLastVideoMs;
    TBool playing = hadVideo ? iScreen->Playing() : iWasPlaying && !iScreen->Held();
    if (aNext) iKeptFor.Zero(); else KeepPlace(vMs);
    iScreen->Hide();                    // first: the player lets go of the window file
    iHost.VmRestoreRotation();          // the full screen button may have turned the app sideways
    if (iFetch->Busy()) iFetch->Cancel();
    iPlayer.SetKeyTarget(NULL);
    iPlayer.StartVolumeKeys();          // the audio player's key target again
    TInt songMs = iSameMoment ? (TInt)yt::VideoToSongMs(iPair, vMs) : iPlayer.PositionMs();
    TInt dur = iPlayer.DurationMs();
    LogF("video mode: left at video %d ms -> song %d ms of %d (next %d)", vMs, songMs, dur, aNext ? 1 : 0);
    if (aNext || (iSameMoment && dur > 0 && songMs >= dur - 1000)) {
        iPlayer.Next();
    } else {
        if (iSameMoment) iPlayer.Seek(songMs);
        if (playing && aResume) iPlayer.Resume();
    }
    iHost.VmChanged();
}

// ------------------------------------------------------------------ fetch
void CVideoMode::FetchProgress(TInt aStage, TInt aPermille)
{
    if (!Shown()) return;
    TBuf<48> t;
    if (aStage == EFetchResolve) t.Copy(_L("Finding the stream"));
    else if (iFetch->Streaming()) t.Format(_L("Loading  %d%%"), Min(100, aPermille / 10));
    else if (aStage == EFetchJoin) t.Copy(_L("Joining picture and sound"));
    else t.Format(_L("Loading %d%%"), Min(100, aPermille / 10));
    iScreen->SetProgress(t, aPermille);
}

void CVideoMode::FetchDone(TInt aErr, const TDesC& aPath, const TDesC& aMsg)
{
    LogF("video mode: fetch done %d", aErr);
    if (!Shown()) return;
    if (aErr != KErrNone) {
        iScreen->SetMessage(aMsg.Length() ? aMsg : (const TDesC&)_L("Could not get this video"));
        return;
    }
    // a whole file (one on the card already: RetroTube's download or cache)
    iScreen->SetWindow(0, 0, ETrue, EFalse);
    TRAPD(err, iScreen->OpenL(aPath, iStartVideoMs));
    if (err != KErrNone) {
        TBuf<64> m;
        m.Format(_L("The phone cannot open the video (%d)"), err);
        iScreen->SetMessage(m);
    }
}

void CVideoMode::FetchWindow(const TDesC& aPath, TInt aStartMs, TInt aOffsetMs, TInt aTotalMs, TBool aLast)
{
    if (!Shown()) return;
    TBuf<16> q;
    q.Format(_L("%dp"), iFetch->Height() ? iFetch->Height() : iHost.VmHeight());
    iScreen->SetQualityLabel(q);
    iScreen->SetWindow(aStartMs, aTotalMs, aLast, ETrue);
    TRAPD(err, iScreen->OpenL(aPath, aOffsetMs));
    if (err != KErrNone) {
        TBuf<64> m;
        m.Format(_L("The phone cannot open the video (%d)"), err);
        iScreen->SetMessage(m);
    }
}

// ------------------------------------------------------------------ the screen
void CVideoMode::VideoBack() { Leave(EFalse); }

// to the bar: out of sight until the view, drawn without the player, gives it a place
void CVideoMode::VideoMinimize()
{
    iMiniRect = TRect();
    iScreen->SetMini(iMiniRect);
    iHost.VmRestoreRotation();
    iHost.VmClosePlayer();
    iHost.VmChanged();
}

void CVideoMode::PlaceMini(const TRect& aRect)
{
    if (!Mini() || aRect == iMiniRect) return;
    iMiniRect = aRect;
    iScreen->SetMini(aRect);
}

void CVideoMode::VideoExpand()
{
    if (!Mini()) return;
    TRAPD(err, iScreen->SetFullL());
    if (err != KErrNone) { LogF("video mode: expand %d", err); return; }
    TSize scr = CCoeEnv::Static()->ScreenDevice()->SizeInPixels();
    if (scr.iWidth > scr.iHeight) iScreen->SetLandscape(ETrue);
    iHost.VmChanged();
}

void CVideoMode::SongPlays()
{
    if (!Mini()) return;
    KeepPlace(PositionMs());
    iScreen->Hide();
    if (iFetch->Busy()) iFetch->Cancel();
    iPlayer.SetKeyTarget(NULL);
    iPlayer.StartVolumeKeys();
    LogLine("video mode: a song plays, bar closed");
    iHost.VmChanged();
}

void CVideoMode::VideoEnded() { Leave(ETrue); }
void CVideoMode::VideoNext() { Leave(ETrue); }
void CVideoMode::VideoMenu() { TRAP_IGNORE(MenuL()); }
void CVideoMode::VideoError(TInt aErr)
{
    LogF("video mode: video error %d", aErr);
    // too little graphics memory for this size: the next smaller one from the same place
    // (a file on the phone has no other sizes: Qualities is empty)
    if (aErr != KErrMMPartialPlayback || !Shown()) return;
    const RArray<TInt>& qs = iFetch->Qualities();
    TInt h = 0;
    for (TInt i = 0; i < qs.Count(); i++) if (qs[i] < iFetch->Height()) h = Max(h, qs[i]);
    if (!h) return;
    LogF("video mode: again at %dp", h);
    iLower = h;
    iStartVideoMs = iLastVideoMs;
    StartFetch(iLastVideoMs);
}

void CVideoMode::VideoStarted()
{
    TInt err = iPlayer.StartVolumeKeys();       // the phone's video player may have taken the keys
    LogF("video mode: playing, volume keys %d", err);
}

void CVideoMode::VideoVolume(TInt aStep)
{
    iPlayer.SetVolume(aStep);
    iHost.VmVolume(aStep);
}

void CVideoMode::VideoWindowEnded()
{
    if (iFetch->Streaming()) { iFetch->NextWindow(); return; }
    if (Shown()) iScreen->SetMessage(_L("The video stopped loading. Drag the bar to try again"));
}

void CVideoMode::VideoSeek(TInt aMs)
{
    if (iThumbs) iThumbs->Forget(_L8("/sb/"));   // the preview sheets are big (about 1 MB each)
    iLastVideoMs = aMs;
    if (iFetch->Streaming()) { iFetch->SeekStream(aMs); return; }
    iStartVideoMs = aMs;                // the stream stopped (an error): start it again from there
    StartFetch(aMs);
}

void CVideoMode::VideoPosition(TInt aMs)
{
    iLastVideoMs = aMs;
    iFetch->SetPlayPos(aMs);
}

void CVideoMode::MenuL()
{
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(3);
    CleanupStack::PushL(o);
    o->AppendL(_L("Back to the song"));
    TBuf<40> q;
    q.Format(_L("Video quality (%dp)"), iFetch->Height() ? iFetch->Height() : iHost.VmHeight());
    o->AppendL(q);
    TInt k = iHost.VmChoose(iTitle, *o);
    CleanupStack::PopAndDestroy(o);
    if (k == 0) Leave(EFalse);
    else if (k == 1) QualityMenuL();
}

void CVideoMode::QualityMenuL()
{
    const RArray<TInt>& qs = iFetch->Qualities();
    RArray<TInt> hs;
    CleanupClosePushL(hs);
    for (TInt i = 0; i < qs.Count(); i++) if (qs[i] <= KQualityCap) hs.AppendL(qs[i]);
    if (!hs.Count()) { static const TInt KDef[] = { 144, 240, 360, 480, 720 }; for (TInt i = 0; i < 5; i++) hs.AppendL(KDef[i]); }
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(6);
    CleanupStack::PushL(o);
    for (TInt i = 0; i < hs.Count(); i++) {
        TBuf<32> t;
        t.Format(_L("%dp"), hs[i]);
        if (hs[i] == 360) t.Append(_L(" (default)"));
        if (hs[i] > 480) t.Append(_L(" (heavy on the 808)"));
        if (iHost.VmBare() && hs[i] == Height()) t.Append(_L("\tnow"));
        o->AppendL(t);
    }
    TInt k = iHost.VmChoose(_L("Video quality"), *o);
    CleanupStack::PopAndDestroy(o);
    if (k >= 0 && k < hs.Count() && Shown()) {
        iHost.VmSetHeight(hs[k]);
        iLower = 0;
        iFetch->SetExact(ETrue);
        TInt pos = iScreen->HasVideo() ? iScreen->PositionMs() : iLastVideoMs;
        iScreen->CloseVideo();
        iStartVideoMs = pos;
        StartFetch(pos);
    }
    CleanupStack::PopAndDestroy(&hs);
}

// ------------------------------------------------------------------ the panel under the picture
void CVideoMode::PanelAttach(MVideoPanelHost* aHost)
{
    iPanelHost = aHost;
    if (aHost) PaintPanel();
}

void CVideoMode::PanelResize(const TSize& aSize)
{
    if (aSize.iWidth <= 0 || aSize.iHeight <= 0) { delete iPanel; iPanel = NULL; return; }
    if (iPanel && iPanel->Size() == aSize) { PaintPanel(); return; }
    delete iPanel;
    iPanel = NULL;
    TRAPD(err, iPanel = CUiCanvas::NewL(aSize, iHost.VmMode()));
    if (err != KErrNone) LogF("video mode: no memory for the panel (%d)", err);
    PaintPanel();
}

CFbsBitmap* CVideoMode::PanelBitmap() { return iPanel ? iPanel->Bitmap() : NULL; }

// the Song / Video switch, centred near the top of the panel
TRect CVideoMode::PanelSwitch() const
{
    if (!iPanel) return TRect();
    TInt w = iPanel->Size().iWidth;
    return TRect(w / 2 - 60, 18, w / 2 + 60, 54);
}

void CVideoMode::PaintPanel()
{
    CUiFonts* f = iHost.VmFonts();
    if (!iPanel || !f) return;
    TSize sz = iPanel->Size();
    TUiPainter p(iPanel->Gc(), *f, sz.iWidth);
    p.Rect(0, 0, sz.iWidth, sz.iHeight, KUiBg);
    TRect r = PanelSwitch();
    TInt rad = r.Height() / 2, mid = (r.iTl.iX + r.iBr.iX) / 2, pad = 3, cy = (r.iTl.iY + r.iBr.iY) / 2;
    p.RRect(r.iTl.iX, r.iTl.iY, r.iBr.iX, r.iBr.iY, rad, KUiChip);
    p.RRect(mid, r.iTl.iY + pad, r.iBr.iX - pad, r.iBr.iY - pad, rad - pad, iPanelDown ? 0x4A4A4A : 0x3A3A3A);
    if (iPanelDown) p.RRect(r.iTl.iX + pad, r.iTl.iY + pad, mid, r.iBr.iY - pad, rad - pad, 0x2A2A2A);
    p.Icon(EIcHeadphones, (r.iTl.iX + mid) / 2, cy, 19, KUiDim);
    p.Icon(EIcVideoBox, (mid + r.iBr.iX) / 2, cy, 19, KUiFg);
    TInt x = 20, tw = sz.iWidth - 40, y = r.iBr.iY + 22;
    p.TextFit(x, y, iTitle, KUiFg, 18, tw, ETrue);
    p.TextFit(x, y + 28, iArtist, KUiSub, 14, tw);
    _LIT(KHint, "Same moment as the song. The headphones go back to it there.");
    _LIT(KHintStart, "The headphones go back to the song where you left it.");
    p.Wrap(iSameMoment ? (const TDesC&)KHint : (const TDesC&)KHintStart, x, y + 64, tw, 13, KUiDim, 3, EFalse, 18, ETrue);
}

void CVideoMode::PanelPointer(TInt aType, const TPoint& aPt)
{
    TRect r = PanelSwitch();
    TRect song(r.iTl.iX - 8, r.iTl.iY - 10, (r.iTl.iX + r.iBr.iX) / 2, r.iBr.iY + 10);
    if (aType == 0) {
        iPanelDown = song.Contains(aPt);
        if (iPanelDown) { PaintPanel(); if (iPanelHost) iPanelHost->PanelRedraw(); }
        return;
    }
    if (aType == 2) {
        TBool hit = iPanelDown && song.Contains(aPt);
        iPanelDown = EFalse;
        PaintPanel();
        if (iPanelHost) iPanelHost->PanelRedraw();
        if (hit) Leave(EFalse);
    }
}

// ------------------------------------------------------------------ seek previews
// YouTube's storyboard: grids of small frames (160x90 at the level picked) in a jpg per sheet. The
// spec comes with the player answer (kept on the card for saved videos); the sheets go through the
// thumbnail cache, so a sheet seen once shows again at once, offline too.
TBool CVideoMode::HasPreview()
{
    if (!iThumbs || !iVideoId.Length()) return EFalse;
    if (iSbFor != iVideoId) {
        iSbFor = iVideoId;
        iSbOk = EFalse;
        yt::Str spec;
        if (CVideoFetch::StoryboardOf(iFs, iVideoId, spec)) iSbOk = yt::StoryboardPick(spec, 160, iSb);
        LogF("video: seek previews %s", iSbOk ? "yes" : "none");
    }
    return iSbOk;
}

CFbsBitmap* CVideoMode::PreviewFrame(TInt aMs, TRect& aSrc)
{
    if (!HasPreview()) return NULL;
    yt::StoryboardCell c;
    if (!yt::StoryboardFrame(iSb, aMs, DurationMs(), c)) return NULL;
    yt::Str url = yt::StoryboardUrl(iSb, c.sheet);
    if (url.size() > 1000) return NULL;
    TPtrC8 u((const TUint8*)url.data(), (TInt)url.size());
    CFbsBitmap* b = iThumbs->Bitmap(u, TSize(c.sheetCols * iSb.width, c.sheetRows * iSb.height));
    if (!b) return NULL;                 // coming: ThumbReady redraws
    aSrc = TRect(TPoint(c.col * iSb.width, c.row * iSb.height), TSize(iSb.width, iSb.height));
    return b;
}

void CVideoMode::Scrub(TInt aMs)
{
    if (!iScreen) return;
    iScreen->Scrub(aMs);
    if (aMs < 0 && iThumbs) iThumbs->Forget(_L8("/sb/"));
}

void CVideoMode::ThumbReady(const TDesC8& aUrl)
{
    if (iScreen && iSbOk && aUrl.Find(_L8("/sb/")) >= 0) iScreen->PreviewReady();
}
