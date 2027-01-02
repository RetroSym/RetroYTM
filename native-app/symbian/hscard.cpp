// The now-playing card for the Belle home screen widget (see hscard.h).
#include "hscard.h"
#include <fbs.h>
#include <bitdev.h>
#include <bitstd.h>
#include <e32property.h>
#include <imageconversion.h>
#include "ui_gfx.h"
#include "log.h"

_LIT(KHelperExe, "retroytmw.exe");
static const TInt KWaitUs = 600000;      // changes that come together (song, cover, playing) make one card

CHsCard::CHsCard(RFs& aFs)
    : CActive(EPriorityIdle), iFs(aFs), iOn(EFalse), iStage(EIdle), iState(EHsIdle), iTint(0),
      iSig(1), iDrawnSig(0), iSeq(0)
    {
    CActiveScheduler::Add(this);
    }

CHsCard* CHsCard::NewL(RFs& aFs)
    {
    CHsCard* self = new (ELeave) CHsCard(aFs);
    CleanupStack::PushL(self);
    self->ConstructL();
    CleanupStack::Pop(self);
    return self;
    }

void CHsCard::ConstructL()
    {
    // the helper: one copy runs (it checks), so starting it at every app start is fine
    RProcess p;
    TInt err = p.Create(KHelperExe, KNullDesC);
    if (err != KErrNone)
        {
        LogF("widget: helper not started (%d), no home screen card", err);
        return;
        }
    p.Resume();
    p.Close();
    User::LeaveIfError(iTimer.CreateLocal());
    iFs.MkDirAll(KHsCardDir);
    err = RProperty::Define(TUid::Uid(KHsCardCat), KHsCardKey, RProperty::EInt,
                            TSecurityPolicy(TSecurityPolicy::EAlwaysPass),
                            TSecurityPolicy(TSecureId(KHsCardCat)));
    if (err != KErrNone && err != KErrAlreadyExists) LogF("widget: key define %d", err);
    // go on from the card number the helper shows, so the next one has the other name
    TInt v = 0;
    if (RProperty::Get(TUid::Uid(KHsCardCat), KHsCardKey, v) == KErrNone && v > 0) iSeq = v;
    iCanvas = CUiCanvas::NewL(TSize(Width(), Height()), KUiMode);
    iFonts = CUiFonts::NewL(iCanvas->Device());
    iOut = new (ELeave) CFbsBitmap;
    User::LeaveIfError(iOut->Create(TSize(Width(), Height()), EColor16M));
    iTitle = KNullDesC().AllocL();
    iArtist = KNullDesC().AllocL();
    iOn = ETrue;
    LogF("widget: helper started");
    Schedule();                              // a first card ("RetroYTM"), so the widget can be added
    }

CHsCard::~CHsCard()
    {
    Cancel();
    if (iOn) iTimer.Close();
    delete iEnc;
    delete iOut;
    delete iFonts;
    delete iCanvas;
    delete iCover;
    delete iTitle;
    delete iArtist;
    }

static TUint32 Mix(TUint32 h, TUint32 v) { return (h ^ v) * 16777619u; }

void CHsCard::Update(const TDesC& aTitle, const TDesC& aArtist, THsCardState aState,
                     const CFbsBitmap* aCover, TUint32 aTint)
    {
    if (!iOn) return;
    HBufC* t = aTitle.Left(128).Alloc();
    HBufC* a = aArtist.Left(128).Alloc();
    if (!t || !a) { delete t; delete a; return; }
    delete iTitle; iTitle = t;
    delete iArtist; iArtist = a;
    iState = aState;
    iTint = aTint;
    delete iCover;
    iCover = NULL;
    if (aCover && aCover->SizeInPixels().iWidth > 0)
        {
        CFbsBitmap* c = new CFbsBitmap;
        if (c && c->Create(TSize(CoverSize(), CoverSize()), KUiMode) == KErrNone)
            {
            CFbsBitmapDevice* dev = NULL;
            CFbsBitGc* gc = NULL;
            TRAPD(err, dev = CFbsBitmapDevice::NewL(c));
            if (err == KErrNone && dev->CreateContext(gc) == KErrNone)
                {
                gc->DrawBitmap(TRect(0, 0, CoverSize(), CoverSize()), aCover);
                iCover = c;
                c = NULL;
                }
            delete gc;
            delete dev;
            }
        delete c;
        }
    TUint32 h = 2166136261u;
    for (TInt i = 0; i < iTitle->Length(); i++) h = Mix(h, (*iTitle)[i]);
    for (TInt i = 0; i < iArtist->Length(); i++) h = Mix(h, (*iArtist)[i]);
    h = Mix(h, (TUint32)aState);
    h = Mix(h, aTint);
    h = Mix(h, iCover ? 1 : 0);
    if (h == iSig && (iStage != EIdle || iSig == iDrawnSig)) return;
    iSig = h;
    Schedule();
    }

void CHsCard::Schedule()
    {
    if (iStage != EIdle) return;             // the wait or encode under way picks the change up after
    iStage = EWait;
    iTimer.After(iStatus, KWaitUs);
    SetActive();
    }

void CHsCard::RunL()
    {
    if (iStage == EWait)
        {
        iStage = EIdle;
        if (iSig == iDrawnSig) return;
        RenderL();
        return;
        }
    // EEncode
    TInt err = iStatus.Int();
    delete iEnc;
    iEnc = NULL;
    iStage = EIdle;
    if (err == KErrNone) Published();
    else LogF("widget: card png %d", err);
    if (iSig != iDrawnSig) Schedule();      // it changed meanwhile
    }

TInt CHsCard::RunError(TInt aErr)
    {
    LogF("widget: card failed %d", aErr);
    delete iEnc;
    iEnc = NULL;
    iStage = EIdle;
    iDrawnSig = iSig;                        // not again and again
    return KErrNone;
    }

void CHsCard::DoCancel()
    {
    if (iStage == EWait) iTimer.Cancel();
    else if (iStage == EEncode && iEnc) iEnc->Cancel();
    iStage = EIdle;
    }

void CHsCard::RenderL(TBool aWait)
    {
    const TInt W = Width(), H = Height(), C = CoverSize();
    TUint32 bg = iTint ? UiBlend(KUiCard, iTint, 280) : KUiCard;
    TUiPainter p(iCanvas->Gc(), *iFonts, W);
    p.Rect(0, 0, W, H, bg);
    const TInt cx = 8, cy = (H - C) / 2;
    if (iCover) p.ImageRound(iCover, cx, cy, 6);
    else
        {
        p.RRect(cx, cy, cx + C, cy + C, 6, KUiCard2);
        p.Icon(EIcPlay, cx + C / 2, cy + C / 2, 26, KUiAcc);
        }
    const TInt tx = cx + C + 12, tw = W - tx - 10;
    TBool song = iTitle->Length() > 0;
    if (song)
        {
        p.TextFit(tx, 9, *iTitle, KUiFg, 17, tw, ETrue);
        p.TextFit(tx, 32, *iArtist, KUiSub, 14, tw);
        }
    else
        {
        p.Text(tx, 12, _L("RetroYTM"), KUiFg, 18, ETrue);
        p.Text(tx, 36, _L("Tap to open"), KUiSub, 14);
        }
    // state line: an icon and a word; the app's name on the right
    const TInt ly = H - 22;
    if (song)
        {
        TInt ic = iState == EHsPlaying ? EIcPlay : iState == EHsPaused ? EIcPause : EIcNone;
        TPtrC word(iState == EHsPlaying ? _L("Playing") : iState == EHsPaused ? _L("Paused") :
                   iState == EHsLoading ? _L("Loading") : _L("Stopped"));
        TInt wx = tx;
        if (ic != EIcNone) { p.Icon(ic, tx + 6, ly + 8, 12, KUiAcc); wx = tx + 17; }
        p.Text(wx, ly, word, KUiAcc, 13);
        TInt nw = p.Width(_L("RetroYTM"), 12);
        p.Text(W - 10 - nw, ly + 1, _L("RetroYTM"), KUiDim, 12);
        }
    // 24-bit copy for the encoder
    {
        CFbsBitmapDevice* dev = CFbsBitmapDevice::NewL(iOut);
        CleanupStack::PushL(dev);
        CFbsBitGc* gc = NULL;
        User::LeaveIfError(dev->CreateContext(gc));
        gc->BitBlt(TPoint(0, 0), iCanvas->Bitmap());
        delete gc;
        CleanupStack::PopAndDestroy(dev);
    }
    iDrawnSig = iSig;
    TFileName path(KHsCardDir);
    path.AppendFormat(_L("card%d.png"), (iSeq + 1) & 1);
    iEnc = CImageEncoder::FileNewL(iFs, path, CImageEncoder::EOptionAlwaysThread, KImageTypePNGUid);
    if (aWait)
        {
        TRequestStatus st;
        iEnc->Convert(&st, *iOut);
        User::WaitForRequest(st);
        delete iEnc;
        iEnc = NULL;
        if (st.Int() == KErrNone) Published();
        return;
        }
    iEnc->Convert(&iStatus, *iOut);
    iStage = EEncode;
    SetActive();
    }

void CHsCard::Closing()
    {
    if (!iOn) return;
    Cancel();
    if (iState == EHsIdle && iSig == iDrawnSig) return;
    iState = EHsIdle;
    iSig++;
    TRAPD(err, RenderL(ETrue));
    if (err != KErrNone) LogF("widget: last card %d", err);
    }

void CHsCard::Published()
    {
    iSeq++;
    TInt err = RProperty::Set(TUid::Uid(KHsCardCat), KHsCardKey, iSeq);
    if (err != KErrNone) LogF("widget: key set %d", err);
    }
