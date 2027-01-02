// gpu_ui: see gpu_ui.h
#include <eikenv.h>
#include <e32math.h>
#include <hal.h>
#include <sensrvchannelfinder.h>
#include <sensrvorientationsensor.h>
#include "gpu_ui.h"
#include "gpu_log.h"
#include "ui_gfx.h"

const TUint32 KWhite = 0xFFFFFF;
const TUint32 KAmber = KUiAcc;
const TReal32 KStep = 105;                  // finger travel for one cover
const TInt KHoldUs = 500000;
const TReal32 KRowH = 46;                   // song rows
const TReal32 KListH = 54;                  // rows with a cover
const TReal32 KMenuH = 50;

class TCut : public TDes16Overflow { void Overflow(TDes16&) {} };

void GpuLogF(MGpuHost& aHost, TRefByValue<const TDesC> aFmt, ...)
    {
    TBuf<240> t;
    VA_LIST l;
    VA_START(l, aFmt);
    TCut cut;
    t.AppendFormatList(aFmt, l, &cut);
    VA_END(l);
    aHost.GpuLog(t);
    }

// critically damped spring: exact for any frame time, so a slow frame never makes it jump about
static TBool Spring(TReal32& aX, TReal32& aV, TReal32 aTo, TReal32 aSpeed, TReal32 aDt, TReal32 aDone)
    {
    if (aX == aTo && aV == 0) return EFalse;
    TReal32 y = aX - aTo;
    TReal e;
    Math::Exp(e, -aSpeed * aDt);
    TReal32 c = aV + aSpeed * y;
    aX = aTo + (y + c * aDt) * (TReal32)e;
    aV = (aV - aSpeed * c * aDt) * (TReal32)e;
    if (Abs(aX - aTo) < aDone && Abs(aV) < aDone * 10) { aX = aTo; aV = 0; }
    return ETrue;
    }

TBool TScroll::Step(TReal32 aDt)
    {
    if (iHeld) return ETrue;
    if (iAnim)
        {
        if (Spring(iPos, iVel, Lim(iTo, 0, iMax), 8, aDt, 0.3f)) return ETrue;
        iAnim = EFalse;
        return EFalse;
        }
    if (iPos < 0) return Spring(iPos, iVel, 0, 14, aDt, 0.3f);
    if (iPos > iMax) return Spring(iPos, iVel, iMax, 14, aDt, 0.3f);
    if (iVel == 0) return EFalse;
    TReal e;
    Math::Exp(e, -2.4 * aDt);
    iPos += iVel * aDt;
    iVel *= (TReal32)e;
    if (Abs(iVel) < 12) iVel = 0;
    return ETrue;
    }

void CFrames::Kick()
    {
    if (IsActive()) return;
    iStatus = KRequestPending;
    SetActive();
    TRequestStatus* s = &iStatus;
    User::RequestComplete(s, KErrNone);
    }

void CFrames::RunL() { if (iUi.Frame()) Kick(); }

// ------------------------------------------------------------------ life
EXPORT_C MGpuUi* GpuUiNewL(MGpuHost& aHost, const TRect& aRect) { return CGpuUi::NewL(aHost, aRect); }

CGpuUi* CGpuUi::NewL(MGpuHost& aHost, const TRect& aRect)
    {
    CGpuUi* s = new (ELeave) CGpuUi(aHost);
    CleanupStack::PushL(s);
    s->ConstructL(aRect);
    CleanupStack::Pop(s);
    return s;
    }

void CGpuUi::ConstructL(const TRect& aRect)
    {
    CreateWindowL();
    Window().SetRequiredDisplayMode(EColor16MU);
    EnableDragEvents();
    // The surface has the whole screen's height. Upright the window starts under the status bar and its
    // last rows lie below the screen; turned it moves up over the bar. So no new surface is needed.
    iTop = aRect.iTl.iY;
    SetExtent(aRect.iTl, TSize(aRect.Width(), aRect.iBr.iY));
    TInt64 t = NowUs();
    iFull = Size();
    iGl = CGl2d::NewL(iHost, Window(), iFull);
    iGl->SetBelow(iTop);
    TInt64 t1 = NowUs();
    iText = CGpuText::NewL(iHost, *this, *iGl);
    iCovers = CCovers::NewL(iHost, *this);
    iFrames = new (ELeave) CFrames(*this);
    iTick = CPeriodic::NewL(CActive::EPriorityLow);
    iVolShow = M().VolumePermille() / 1000.0f;
    iVolSent = -1;
    iPageMins = -1;
    iMoreRow = -1;
    iForce = -1;
    iPvN = iHost.GpuPivots();
    iLine = iLineOld = -1;
    iFg = ETrue;
    MakeVisible(EFalse);
    ActivateL();
    Layout();
    TInt e = 0;
    if (iHost.GpuTurns()) { TRAP(e, StartSensorL()); }
    GpuLogF(iHost, _L("gpu: %dx%d, GL %d ms, all %d ms, turning %d (%d)"), Size().iWidth, Size().iHeight,
            (TInt)(t1 - t) / 1000, (TInt)(NowUs() - t) / 1000, iSensor != NULL, e);
    AlbumsChanged();
    }

CGpuUi::~CGpuUi()
    {
    if (!iVideo.IsEmpty()) M().PlaceVideoBar(TRect());
    if (iReal) iHost.GpuScreen(EFalse);
    if (iSensor) { iSensor->StopDataListening(); iSensor->CloseChannel(); delete iSensor; }
    delete iTick;
    delete iFrames;
    delete iCovers;                         // before the painter: they free their textures
    delete iText;
    delete iGl;
    delete iKeep;
    delete iCurId;
    delete iOldId;
    delete iMenuTitle;
    delete iMenuRows;
    iRel.Close();
    iLines.Close();
    iHots.Close();
    iLev.ResetAndDestroy();                 // the pages themselves belong to the app
    iLev.Close();
    for (TInt i = 0; i < KPivotMax; i++) delete iPvV[i];
    }

void CGpuUi::Kick() { if (iFrames) iFrames->Kick(); }

void CGpuUi::SetTurn(TInt aTurn)
    {
    // The phone's video player shows a picture best that need not be turned: for a full screen video
    // the screen itself goes to landscape. The pages turn by themselves, that is quicker.
    TBool real = WantReal();
    if (real != iReal)
        {
        iReal = real;
        iHost.GpuScreen(real);
        SetExtent(TPoint(0, real ? 0 : iTop), real ? TSize(iFull.iHeight, iFull.iWidth) : iFull);
        TRAPD(e, iGl->ResizeL(Window(), Size()));
        GpuLogF(iHost, _L("gpu: screen turned %d, %dx%d (%d)"), real, Size().iWidth, Size().iHeight, e);
        if (e != KErrNone) { iLost = ETrue; iHost.GpuLost(); return; }
        iGl->SetBelow(real ? 0 : iTop);
        }
    iTurn = aTurn;
    iGl->SetTurn(real ? 0 : aTurn);
    if (!real) SetPosition(TPoint(0, aTurn ? 0 : iTop));
    if (aTurn) Window().SetOrdinalPosition(0);
    for (TInt i = 0; i < iLev.Count(); i++) iLev[i]->iZs = 0;      // the covers they grew out of are elsewhere now
    iCtlOn = ETrue;                         // so that the way back is in sight
    iCtlT = NowUs();
    Layout();
    }

void CGpuUi::Layout()
    {
    TReal32 w = iGl->W();
    iCx = w / 2;
    if (!Land()) { iCy = 197; iSize = 180; iAs = 225; iAx = (w - iAs) / 2; iAy = 21; }
    else { iCy = 180; iSize = 184; iAs = 218; iAx = 40; iAy = 21; }
    iLinesW = 0;
    }

void CGpuUi::ShowFlow()
    {
    iNavTo = 0;
    if (iShown) { LetGo(); ClosePlayer(); return; }
    iNav = iNavVel = 0;
    iIdle = ETrue;
    iP = iPTo = iPVel = 0;
    iShade = 0.3f;
    iShown = ETrue;
    iLast = 0;
    MakeVisible(ETrue);
    ModelChanged(EChgPlayer | EChgQueue | EChgLyrics, -1);
    Kick();
    }

void CGpuUi::ShowPlayer()
    {
    if (!iShown || !M().Current()) return;
    iPTo = 1;
    HideKeys();
    SetTick();
    Kick();
    }

void CGpuUi::Hide()
    {
    if (!iShown) return;
    iShown = EFalse;
    LetGo();
    HideKeys();
    iKb = 0;
    iEqTo = iEqP = 0;
    iP = iPTo = iPVel = 0;
    iL = iLTo = 0;
    MakeVisible(EFalse);
    SetTick();
    }

void CGpuUi::ClosePlayer() { iPTo = 0; Kick(); }

TBool CGpuUi::Back()
    {
    if (!iShown) return EFalse;
    if (iMenuOn) { iHost.GpuSheetDone(-1); return ETrue; }
    if (iKbTo > 0) { HideKeys(); return ETrue; }
    if (iEqTo > 0) { iEqTo = 0; Kick(); return ETrue; }
    if (iPTo > 0)
        {
        if (VideoFull()) Do(AFullExit, 0);
        else if (iLTo > 0) SetList(iKind, EFalse);
        else ClosePlayer();
        return ETrue;
        }
    if (iNavTo > 0) return EFalse;          // the app knows its pages
    if (iOpenTo > 0) { iOpenTo = 0; Kick(); return ETrue; }
    return EFalse;
    }

void CGpuUi::SetForeground(TBool aOn)
    {
    iFg = aOn;
    iLast = 0;
    LetGo();
    SetTick();
    if (aOn) Kick();
    }

// frames that nothing else asks for: the lyrics line moves on between the player's 1 s ticks
void CGpuUi::SetTick()
    {
    TBool want = iShown && iFg && ((iPTo > 0 && iLTo > 0 && iKind == LLyrics && M().PlayState() == EUiPlaying) || iToast.Length() ||
        iGlassT || (iCtlOn && VideoFull() && M().PlayState() == EUiPlaying) ||
        (iPTo > 0 && M().PlayState() == EUiLoading));       // its dots: on a timer, so that waiting work gets its turn
    if (want == iTick->IsActive()) return;
    if (want) iTick->Start(150000, 150000, TCallBack(TickCb, this));
    else iTick->Cancel();
    }

TInt CGpuUi::TickCb(TAny* aSelf)
    {
    static_cast<CGpuUi*>(aSelf)->Kick();
    return 1;
    }

void CGpuUi::Toast(const TDesC& aText)
    {
    iToast.Copy(aText.Left(iToast.MaxLength()));
    iToastEnd = NowUs() + 2500000;
    SetTick();
    Kick();
    }

// ------------------------------------------------------------------ what the app tells
void CGpuUi::AlbumsChanged()
    {
    // the same album stays in the middle, or the same place
    TInt n = iHost.GpuAlbums(), at = -1, src = iHost.GpuHiresOn() ? -1 : iHost.GpuSource();
    TBool same = src == iSrcAt && iAlbN > 0;
    if (iOpenTo > 0 && iKeep && src <= 0)
        {
        TBuf8<32> id;
        TPtrC t;
        TInt s;
        TBool hr;
        for (TInt i = 0; i < n && at < 0; i++) { iHost.GpuSong(i, 0, t, id, s, hr); if (id == *iKeep) at = i; }
        }
    if (at < 0) iOpenTo = 0;
    if (same && n == iAlbN && (at < 0 || at == (TInt)(iTarget + 0.5f))) { Layout(); Kick(); return; }
    if (at < 0) at = Max(0, Min(same ? (TInt)(iTarget + 0.5f) : 5, n - 1));
    iSrcAt = src;
    iAlbN = n;
    iPos = iTarget = at;
    iVel = 0;
    iPage.Reset();
    iPageMins = -1;
    Layout();
    Kick();
    }

void CGpuUi::CoverReady(const TDesC8& aId)
    {
    iCovers->Arrived(aId);
    Kick();
    }

void CGpuUi::ModelChanged(TInt aWhat, TInt aFeed)
    {
    if (!iShown) return;
    if (aWhat & EChgPlayer)
        {
        const CUiItem* it = M().Current();
        TPtrC8 id(it ? TPtrC8(*it->iId) : TPtrC8());
        if (!iCurId || *iCurId != id)
            {
            delete iOldId;
            iOldId = iCurId;
            iCurId = id.Alloc();
            iSong = 0;
            iSeekT = 0;
            iScrub = 0;
            if (iKind == LRelated && iLTo > 0) SetList(LRelated, ETrue);
            iList.iVel = 0;
            if (iKind == LLyrics) iList.Reset();
            iLinesW = 0;
            }
        if (iGrab != GVol && iVolSent < 0) iVolVel = 0;
        }
    if ((aWhat & EChgVolume) && iGrab != GVol && iGrab != GGlass) iGlassT = NowUs();
    if (aWhat & EChgLyrics) iLinesW = 0;
    if ((aWhat & EChgFeed) && (aFeed == EFeedRelated || aFeed < 0)) BuildRelated();
    SetTick();
    Kick();
    }

void CGpuUi::BuildRelated()
    {
    iRel.Reset();
    const RPointerArray<CUiShelf>* sh = NULL;
    if (M().Feed(EFeedRelated, sh) != ELoadOk || !sh) return;
    for (TInt s = 0; s < sh->Count(); s++)
        {
        const CUiShelf& f = *(*sh)[s];
        TRelRow r;
        r.iItem = NULL; r.iHead = f.iTitle;
        if (f.iItems.Count() && f.iTitle) iRel.Append(r);
        for (TInt i = 0; i < f.iItems.Count(); i++) { r.iItem = f.iItems[i]; r.iHead = NULL; iRel.Append(r); }
        }
    }

void CGpuUi::SetList(TInt aKind, TBool aOn)
    {
    if (aOn)
        {
        iKind = aKind;
        iList.Reset();
        iListTouch = 0;
        if (aKind == LRelated)
            {
            iRel.Reset();
            M().Request(EFeedRelated, M().Current(), KNullDesC, 0);
            BuildRelated();
            }
        else if (aKind == LQueue)
            {
            // open at the song that plays
            const RPointerArray<CUiItem>* q = NULL;
            TInt i = M().Queue(q);
            iList.iMax = 1000000;           // the real end is known once it is drawn
            iList.iPos = Max((TReal32)0, (i - 1) * KListH);
            }
        else iLinesW = 0;
        }
    iLTo = aOn ? 1 : 0;
    SetTick();
    Kick();
    }

// ------------------------------------------------------------------ pieces
void CGpuUi::Hot(TInt aAct, TInt aArg, TReal32 x, TReal32 y, TReal32 w, TReal32 h)
    {
    if (!iHotOn || w <= 0 || h <= 0) return;
    THot t = { aAct, aArg, x + iGl->Shift(), y, w, h };
    iHots.Append(t);
    }

void CGpuUi::Btn(TInt aIcon, TInt aSize, TReal32 aCx, TReal32 aCy, TUint32 aRgb, TReal32 aAlpha, TInt aAct, TReal32 aHw, TReal32 aHh)
    {
    TBool p = iDown && iHot.iAct == aAct && !iMoved;
    iText->Icon(aIcon, aSize, aCx, aCy, aRgb, aAlpha * (p ? 1 - 0.35f * iPress : 1), p ? 1 - 0.14f * iPress : 1);
    if (aAlpha > 0.5f) Hot(aAct, 0, aCx - aHw, aCy - aHh, aHw * 2, aHh * 2);
    }

CCover* CGpuUi::AlbumCover(TInt aAlbum, TBool aWant)
    {
    TPtrC8 id;
    for (TInt k = 0; iHost.GpuAlbumCover(aAlbum, k, id); k++)       // the first song that has a picture
        {
        CCover* c = iCovers->Get(id, aWant);
        if (!c || c->iState != CCover::EFailed) return c;
        }
    return NULL;
    }

CCover* CGpuUi::ItemCover(const CUiItem* aItem, TBool aWant)
    {
    if (!aItem || !aItem->iThumb) return NULL;
    CCover* c = iCovers->Get(*aItem->iThumb, aWant);
    return c && c->iState != CCover::EFailed ? c : NULL;
    }

void CGpuUi::Art(const CCover* aC, TReal32 x, TReal32 y, TReal32 s, TReal32 aR, TReal32 aAlpha, TBool aSmall)
    {
    TReal32 fade = aC && aC->iTex ? aC->iFade : 0;
    if (fade < 1)
        {
        iGl->Rect(iGl->White(), x, y, s, s, 0x36363A, 0x36363A, aAlpha, aR, 1.4f);
        if (!aC || !aC->iTex) iText->Icon(EIcNote, 64, x + s / 2, y + s / 2, 0x77777C, aAlpha, s * 0.42f / 64);
        }
    if (fade <= 0) return;
    iGl->Rect(aSmall ? aC->iSmall : aC->iTex, x, y, s, s, KWhite, KWhite, fade * aAlpha, aR, 1.4f);
    }

// one cover face (or its reflection) as a quad whose left and right edges have their own depth
void CGpuUi::Face(const CCover* aC, const TReal32* aX, const TReal32* aSc, TReal32 aTop, TReal32 aBottom, TReal32 aLight, TBool aMirror)
    {
    TReal32 fade = aC && aC->iTex ? aC->iFade : 0;
    for (TInt pass = fade >= 1 ? 1 : 0; pass < 2; pass++)
        {
        // pass 0: the grey card under a picture that is still fading in
        if (pass == 1 && fade <= 0) break;
        TReal32 lum = pass ? aLight * fade : aLight * 0.21f, al = pass ? fade : 1;
        if (pass)
            iGl->Crop(1, aMirror ? -1 : 1, 0, aMirror ? 1 : 0);
        else iGl->Crop(1, 1, 0, 0);
        TGlVtx v[4];
        for (TInt i = 0; i < 4; i++)
            {
            TInt rx = i & 1, by = i >> 1;
            TReal32 c = aMirror ? (by ? 0 : lum * 0.34f) : lum;
            v[i].x = aX[rx];
            v[i].y = iCy + (by ? aBottom : aTop) * aSc[rx];
            v[i].w = 1 / aSc[rx];
            v[i].u = rx; v[i].v = by;
            v[i].r = v[i].g = v[i].b = c;
            v[i].a = al;
            }
        iGl->Quad(pass ? aC->iTex : iGl->White(), v, iSize, aBottom - aTop, 0, 1.4f);
        }
    }

// a cover aD places from the centre. The numbers are read off Overflow: side covers turn 65 degrees,
// their inner edge meets the centre cover, the next ones follow 42 px apart (for a 180 px cover).
void CGpuUi::SideCover(TInt aI, TReal32 aD, TReal32 aOpen)
    {
    TReal32 k = iSize / 180, t = Lim(aD, -1, 1), at = Abs(t);
    TReal32 xc = (t * 142 + (aD - t) * 42) * k, zc = at * 136 * k;
    TReal sn, cs;
    Math::Sin(sn, t * 1.134);
    Math::Cos(cs, t * 1.134);
    TReal32 half = iSize / 2, x[2], sc[2];
    for (TInt i = 0; i < 2; i++)
        {
        TReal32 u = i ? half : -half;
        sc[i] = 1356 * k / (1356 * k + zc - u * (TReal32)sn);
        x[i] = iCx + (xc + u * (TReal32)cs) * sc[i];
        }
    if (x[1] < -4 || x[0] > iGl->W() + 4) return;
    TReal32 far = Abs(aD) - 1;
    TReal32 light = 1 - 0.42f * at - (far > 0 ? Min(far * 0.05f, (TReal32)0.35) : 0);
    light *= 1 - aOpen;
    if (at < 0.5f && Pressed(AFlow, 0)) light *= 1 - 0.18f * iPress;
    CCover* c = AlbumCover(aI, EFalse);
    Face(c, x, sc, half + 1, half + 1 + iSize * 0.42f, light, ETrue);
    Face(c, x, sc, -half, half, light, EFalse);
    if (!c && at < 0.6f) iText->Icon(EIcNote, 64, iCx + xc, iCy, 0x77777C, light * (1 - at / 0.6f), 1.2f);
    }

TInt CGpuUi::Near() const
    {
    return Max(0, Min(iHost.GpuAlbums() - 1, (TInt)(iPos + 0.5f)));
    }

TReal32 CGpuUi::BarH() const { return M().Current() && !Land() ? 68 : 0; }

void GpuTime(TInt aMs, TDes& aOut)
    {
    TInt s = Max(0, aMs / 1000);
    if (s >= 3600) aOut.AppendFormat(_L("%d:%02d:%02d"), s / 3600, s / 60 % 60, s % 60);
    else aOut.AppendFormat(_L("%d:%02d"), s / 60, s % 60);
    }

// ------------------------------------------------------------------ flow and album page
void CGpuUi::DrawFlow(TReal32 /*aDt*/, TReal32 aOpen)
    {
    TInt n = iHost.GpuAlbums(), mid = Near();
    TReal32 w = iGl->W(), h = iGl->H();
    TBool land = Land();
    if (!n && !M().Setting(ESetOfflineMode))
        {
        // online: YouTube Music's home page is on its way, or why it is not here
        const RPointerArray<CUiShelf>* sh = NULL;
        TInt st = M().Feed(EFeedHome, sh);
        TReal32 a = Clamp01(1 - aOpen * 2.2f), y = h / 2 - 30;
        if (st == ELoadBusy || st == ELoadNone) iText->Draw(EFTitle, _L("Loading YouTube Music..."), w / 2, y, KWhite, a, w - 30, CGpuText::ECentre);
        else
            {
            iText->Draw(EFTitle, _L("YouTube Music is not here yet"), w / 2, y, KWhite, a, w - 30, CGpuText::ECentre);
            TPtrC why(st == ELoadError ? TPtrC(M().FeedError(EFeedHome)) : TPtrC(_L("It sent nothing to show")));
            for (TInt k = 0; k < 3 && why.Length(); k++)
                {
                TInt cut = iText->Break(EFSub, why, w - 50);
                iText->Draw(EFSub, why.Left(cut), w / 2, y + 28 + k * 20, 0x9C9C9C, a, w - 40, CGpuText::ECentre);
                why.Set(why.Mid(cut));
                }
            }
        }
    else if (!n)
        {
        iText->Draw(EFTitle, _L("No music on this phone yet"), w / 2, h / 2 - 12, KWhite, 1, w - 30, CGpuText::ECentre);
        iText->Draw(EFSub, _L("Add folders in Settings, or go online"), w / 2, h / 2 + 14, 0x9C9C9C, 1, w - 30, CGpuText::ECentre);
        }
    if (aOpen < 1) Hot(AFlow, 1, 0, 80, w, h - 80);
    // back to front: the far covers first, the centre one last
    for (TInt r = 9; r >= 0; r--)
        for (TInt s = -1; s <= 1; s += 2)
            {
            TInt i = mid + r * s;
            if ((r == 0 && (s > 0 || aOpen > 0)) || i < 0 || i >= n) continue;      // open: drawn by DrawAlbum
            SideCover(i, i - iPos, aOpen);
            }
    TReal32 show = Clamp01(1 - aOpen * 2.2f);
    // the top row: where the music comes from, search and the library. The row under it is the source's own
    TReal32 by = land ? 26 : 34, cy = land ? 50 : 66;
    TInt ns = iHost.GpuSources();
    if (show > 0)
        {
        TInt on = !M().Setting(ESetOfflineMode);
        TopRow(by, show, EFalse);
        if (!on && iHost.GpuHires())
            {
            // only the hi-res songs: files of this phone, so not on the online home
            TBool hi = iHost.GpuHiresOn();
            TUint32 bg = hi ? 0xE9C46A : 0x2E2E32;
            iGl->Rect(iGl->White(), 14, cy, 76, 32, bg, bg, show * (Pressed(AHires, 0) ? 1 - 0.3f * iPress : 1), 16, 1.4f);
            iText->Draw(EFSub, _L("Hi-Res"), 52, cy + 16, hi ? 0x221A00 : 0xEDEDED, show, 0, CGpuText::ECentre);
            if (show > 0.8f) Hot(AHires, 0, 9, cy - 5, 90, 40);
            }
        }
    if (!n && show > 0.8f && !M().Setting(ESetOfflineMode))
        {
        const RPointerArray<CUiShelf>* sh = NULL;
        TInt st = M().Feed(EFeedHome, sh);
        if (st != ELoadBusy && st != ELoadNone) Chip(_L("Try again"), w / 2 - 52, h / 2 + 70, 104, ETrue, show, AHomeAgain, 0);
        }
    if (ns > 0 && show > 0)
        {
        // the rows of YouTube Music's home page
        TReal32 x = 14 - iSrc.iPos, all = 28;
        if (show > 0.8f) Hot(ASrcStrip, 0, 0, cy - 4, w, 40);
        for (TInt i = 1; i <= ns; i++)
            {
            TReal32 tw = Min(iText->Width(EFSub, iHost.GpuSourceName(i)), (TReal32)190) + 28;
            Chip(iHost.GpuSourceName(i), x, cy, tw, i == iHost.GpuSource(), show, ASource, i);
            x += tw + 8;
            all += tw + 8;
            }
        iSrc.iMax = Max((TReal32)0, all - 8 - w);
        iHomeMore = iSrc.iPos > iSrc.iMax - 80 && M().CanMore(EFeedHome);      // asked for after the frame
        }
    if (!n) return;
    if (aOpen < 0.5f) Hot(AFlow, 0, iCx - iSize / 2, iCy - iSize / 2, iSize, iSize);
    show *= Clamp01(1 - Abs(iPos - mid) * 2.4f);        // names and songs fade out between two covers
    TGpuAlbum a;
    iHost.GpuAlbum(mid, a);
    if (land)
        {
        iText->Draw(EFTitle, a.iTitle, w / 2, 306, KWhite, show, 420, CGpuText::ECentre);
        iText->Draw(EFSub, a.iArtist, w / 2, 329, 0x9C9C9C, show, 420, CGpuText::ECentre);
        return;
        }
    iText->Draw(EFTitle, a.iTitle, w / 2, iCy + 118, KWhite, show, w - 40, CGpuText::ECentre);
    iText->Draw(EFSub, a.iArtist, w / 2, iCy + 141, 0xB4B4B8, show, w - 40, CGpuText::ECentre);
    TReal32 top = iCy + 160;
    if (a.iItem)
        {
        // YouTube Music: what comes next in this row
        for (TInt i = mid + 1; i < n; i++)
            {
            TReal32 y = top + (i - mid - 1) * KListH;
            if (y > h - BarH() - 12) break;
            TGpuAlbum b;
            iHost.GpuAlbum(i, b);
            if (Pressed(AFlowNext, i)) iGl->Rect(iGl->White(), 8, y, w - 16, KListH - 1, KWhite, KWhite, 0.09f * iPress * show, 6);
            Art(AlbumCover(i, EFalse), 16, y + 6, 42, 4, show, ETrue);
            iText->Draw(EFRow, b.iTitle, 70, y + 18, 0xF2F2F2, show, w - 88);
            iText->Draw(EFTiny, b.iArtist, 70, y + 38, 0x8C8C90, show, w - 88);
            if (show > 0.8f) Hot(AFlowNext, i, 0, y, w, KListH);
            }
        return;
        }
    const CUiItem* cur = M().Current();
    TBuf8<32> id;
    TPtrC t;
    TInt secs;
    for (TInt i = 0; i < a.iSongs; i++)
        {
        TReal32 y = top + i * KRowH;
        if (y > h - BarH() - 12) break;
        TBool hr;
        iHost.GpuSong(mid, i, t, id, secs, hr);
        TBool on = cur && *cur->iId == id;
        if (Pressed(AFlowRow, i)) iGl->Rect(iGl->White(), 8, y, w - 16, KRowH - 1, KWhite, KWhite, 0.09f * iPress * show, 6);
        TBuf<12> num;
        num.Num(i + 1);
        iText->Draw(EFSub, num, 18, y + 23, on ? KAmber : 0x787878, show);
        TReal32 room = w - 66;
        if (secs)
            {
            TBuf<12> d;
            GpuTime(secs * 1000, d);
            iText->Draw(EFTiny, d, w - 18, y + 23, 0x787878, show, 0, CGpuText::ERight);
            room -= 40;
            }
        if (hr) room -= Badge(48 + room, y + 23, show);
        iText->Draw(on ? EFRowB : EFRow, t, 48, y + 23, on ? KAmber : 0xF2F2F2, show, room);
        iGl->Rect(iGl->White(), 14, y + KRowH - 1, w - 28, 1, 0x242424, 0x242424, show, 0, 0.01f);
        if (show > 0.8f) Hot(AFlowRow, i, 0, y, w, KRowH);
        }
    }

void CGpuUi::DrawAlbum(TReal32 aOpen)
    {
    TInt mid = Near();
    if (aOpen <= 0 || !iHost.GpuAlbums()) return;
    TReal32 w = iGl->W(), h = iGl->H();
    TBool land = Land();
    CCover* c = AlbumCover(mid, ETrue);
    TGpuAlbum a;
    iHost.GpuAlbum(mid, a);
    // the cover's own colour from the top, fading to black
    iGl->Rect(iGl->White(), 0, 0, w, h, 0, 0, aOpen, 0, 0.01f);
    iGl->Rect(iGl->White(), 0, 0, w, h * 0.72f, c ? c->iTint : 0x2A2A2E, 0, aOpen, 0, 0.01f);
    TReal32 up = iPage.iPos * aOpen, show = Clamp01(aOpen * 1.8f - 0.8f), dy = 18 * (1 - aOpen);
    if (aOpen > 0.5f) Hot(APage, 0, 0, 0, w, h);
    TReal32 s = Mix(iSize, iAs, aOpen), x = Mix(iCx - iSize / 2, iAx, aOpen), y = Mix(iCy - iSize / 2, iAy, aOpen) - (land ? 0 : up);
    iGl->Shadow(x, y + 5 * aOpen, s, s, 22, 0.62f * aOpen);
    Art(c, x, y, s, 9 * aOpen, 1, EFalse);
    TBuf<48> sub;
    sub.Format(a.iSongs == 1 ? _L("%d song") : _L("%d songs"), a.iSongs);
    if (iPageMins < 0)
        {
        TInt sum = 0;
        for (TInt i = 0; i < a.iSongs && sum >= 0; i++)
            {
            TPtrC t; TBuf8<32> id; TInt secs = 0;
            TBool hr;
            iHost.GpuSong(mid, i, t, id, secs, hr);
            sum = secs ? sum + secs : -1;
            }
        iPageMins = sum > 0 ? Max(1, (sum + 30) / 60) : 0;
        }
    if (iPageMins) sub.AppendFormat(_L(" \x00B7 %d min"), iPageMins);
    TReal32 rx = 0, rw = w, ry, nx = land ? iAx + iAs / 2 : w / 2, ny = land ? 270 : 270 - up;
    TReal32 nw = land ? 250 : w - 40;
    // a long name takes two lines
    TInt cut = iText->Break(EFTitle, a.iTitle, nw);
    ny += dy;
    if (cut < a.iTitle.Length())
        {
        iText->Draw(EFTitle, a.iTitle.Left(cut), nx, ny, KWhite, show, nw, CGpuText::ECentre);
        ny += 23;
        iText->Draw(EFTitle, a.iTitle.Mid(cut), nx, ny, KWhite, show, nw, CGpuText::ECentre);
        }
    else iText->Draw(EFTitle, a.iTitle, nx, ny, KWhite, show, nw, CGpuText::ECentre);
    iText->Draw(EFRow, a.iArtist, nx, ny + 24, KAmber, Pressed(AAlbArtist, 0) ? show * (1 - 0.4f * iPress) : show, nw, CGpuText::ECentre);
    if (show > 0.8f) Hot(AAlbArtist, 0, nx - 90, ny + 10, 180, 28);
    iText->Draw(EFSub, sub, nx, ny + 46, 0x9C9C9C, show, nw, CGpuText::ECentre);
    if (land) { rx = 290; rw = w - 290; ry = 14 + dy - iPage.iPos; }
    else ry = ny + 68;
    TReal32 bar = M().Current() ? 68 : 0, end = h - bar;
    TReal32 all = a.iSongs * KRowH + (land ? 14 : ry + up - dy);
    iPage.iMax = Max((TReal32)0, all - end + 10);
    const CUiItem* cur = M().Current();
    for (TInt i = Max(0, (TInt)((-ry) / KRowH)); i < a.iSongs; i++)
        {
        TReal32 yy = ry + i * KRowH;
        if (yy > end) break;
        TPtrC t; TBuf8<32> id; TInt secs = 0;
        TBool hr;
        iHost.GpuSong(mid, i, t, id, secs, hr);
        TBool on = cur && *cur->iId == id;
        if (Pressed(AAlbRow, i)) iGl->Rect(iGl->White(), rx + 8, yy, rw - 16, KRowH - 1, KWhite, KWhite, 0.09f * iPress, 6);
        TBuf<12> num;
        num.Num(i + 1);
        iText->Draw(EFSub, num, rx + 18, yy + 23, on ? KAmber : 0x8A8A8A, show);
        TReal32 room = rw - 66;
        if (secs)
            {
            TBuf<12> d;
            GpuTime(secs * 1000, d);
            iText->Draw(EFTiny, d, rx + rw - 18, yy + 23, 0x8A8A8A, show, 0, CGpuText::ERight);
            room -= 40;
            }
        if (hr) room -= Badge(rx + 48 + room, yy + 23, show);
        iText->Draw(on ? EFRowB : EFRow, t, rx + 48, yy + 23, on ? KAmber : 0xF2F2F2, show, room);
        iGl->Rect(iGl->White(), rx + 14, yy + KRowH - 1, rw - 28, 1, KWhite, KWhite, 0.1f * show, 0, 0.01f);
        if (show > 0.8f) Hot(AAlbRow, i, rx, yy, rw, KRowH);
        }
    Btn(EIcBack, 22, 24, 35, KWhite, show, ABack);
    Btn(EIcShuffle, 22, land ? 274 : w - 26, 35, KWhite, show, AAlbShuffle);
    }

// ------------------------------------------------------------------ bottom bar
void CGpuUi::DrawBar()
    {
    const CUiItem* it = M().Current();
    if (!it) return;
    TBool land = Land();
    TReal32 a = 1, x0 = 0, w = iGl->W(), y = iGl->H() - 68;
    if (land)
        {
        // turned: not under the flow; beside a page's cover, under its rows
        a = Max(Clamp01(iOpen), Clamp01(iNav));
        x0 = iBarX;
        w -= x0;
        y += 68 * (1 - a);
        }
    iBarX = x0;
    iBarShows = a >= 1;
    if (a <= 0) return;
    iGl->Rect(iGl->White(), x0, y, w, 68, 0x232326, 0x1A1A1C, 1, 0, 0.01f);
    TInt dur = Max(1, M().DurationMs());
    iGl->Rect(iGl->White(), x0, y, w, 2, 0x39393C, 0x39393C, 1, 0, 0.01f);
    iGl->Rect(iGl->White(), x0, y, w * Lim((TReal32)PosMs() / dur, 0, 1), 2, KAmber, KAmber, 1, 0, 0.01f);
    Hot(ABar, 0, x0, y, w, 68);
    if (Pressed(ABar, 0)) iGl->Rect(iGl->White(), x0, y + 2, w, 66, KWhite, KWhite, 0.07f * iPress, 0, 0.01f);
    TBool vid = M().VideoBar();
    if (vid) Picture(x0 + 6, y + 12, 78, 44);
    else Art(ItemCover(it, ETrue), x0 + 11, y + 12, 46, 4, 1, ETrue);
    TReal32 tx = x0 + (vid ? 94 : 69);
    TReal32 r = x0 + w;
    TInt st = M().PlayState();
    TPtrC sub(it->iArtist && it->iArtist->Length() ? *it->iArtist : *it->iSub);
    TUint32 sc = 0x9C9C9C;
    TBuf<24> msg;
    if (st == EUiError) { msg = _L("Cannot play"); sub.Set(msg); sc = KUiErr; }
    else if (st == EUiLoading) { msg = _L("Loading..."); sub.Set(msg); }
    iText->Draw(EFRow, *it->iTitle, tx, y + 25, KWhite, 1, r - 162 - tx);
    TReal32 bw = it->iHires && sc != KUiErr ? iText->Width(EFTiny, _L("Hi-Res")) + 20 : 0;
    if (bw) Badge(tx + bw - 8, y + 47, 1);
    iText->Draw(EFTiny, sub, tx + bw, y + 47, sc, 1, r - 162 - tx - bw);
    Btn(EIcShuffle, 18, r - 141, y + 35, M().Shuffle() ? KAmber : 0x77777A, 1, AShuffle, 18, 32);
    Btn(st == EUiPlaying || st == EUiLoading ? EIcPause : EIcPlay, 26, r - 100, y + 35, KWhite, 1, AToggle, 21, 32);
    Btn(EIcFf, 25, r - 59, y + 35, KWhite, 1, ANext, 20, 32);
    TInt rep = M().Repeat();
    Btn(rep == EUiRepeatOne ? EIcRepeat1 : EIcRepeat, 18, r - 22, y + 35, rep ? KAmber : 0x77777A, 1, ARepeat, 19, 32);
    }

// ------------------------------------------------------------------ player
TInt CGpuUi::PosMs()
    {
    if (iScrub) return (TInt)iScrubMs;
    if (iGrab == GSeek) return iSeekMs;
    TInt p = M().PositionMs();
    if (iSeekT)
        {
        // after a seek the player needs a moment: no jump back to the old place
        if (NowUs() > iSeekT || Abs(p - iSeekMs) < 1500) iSeekT = 0;
        else return iSeekMs;
        }
    return p;
    }

void CGpuUi::Slider(TReal32 x1, TReal32 x2, TReal32 y, TReal32 aAt, TReal32 aAvail, TReal32 aGrow)
    {
    TReal32 h = 4 + 5 * aGrow, x = x1 - 3 * aGrow, w = x2 - x1 + 6 * aGrow;
    iGl->Rect(iGl->White(), x, y - h / 2, w, h, KWhite, KWhite, 0.26f, h / 2);
    if (aAvail > 0.004f) iGl->Rect(iGl->White(), x, y - h / 2, Max(h, w * Clamp01(aAvail)), h, KWhite, KWhite, 0.16f, h / 2);
    iGl->Rect(iGl->White(), x, y - h / 2, Max(h, w * Clamp01(aAt)), h, KWhite, KWhite, 0.92f, h / 2);
    }

void CGpuUi::DrawControls(TReal32 aCx, TReal32 aX1, TReal32 aX2, TReal32 aSeekY, TReal32 aCtlY, TReal32 aVolY, TReal32 aRowY, TReal32 aOy)
    {
    MUiModel& m = M();
    TInt dur = m.DurationMs(), pos = Max(0, dur > 0 ? Min(PosMs(), dur) : 0), d = Max(1, dur);
    iSeekX1 = aX1; iSeekX2 = aX2;
    Slider(aX1, aX2, aOy + aSeekY, (TReal32)pos / d, (TReal32)Min(m.AvailableMs(), d) / d, iSeekGrow);
    Hot(ASeek, 0, aX1 - 18, aOy + aSeekY - 20, aX2 - aX1 + 36, 38);
    TBuf<40> t;
    GpuTime(pos, t);
    TReal32 ta = 0.62f + 0.38f * iSeekGrow, ty = aOy + aSeekY + 17 + 3 * iSeekGrow;
    iText->Draw(EFTiny, t, aX1, ty, KWhite, ta);
    t = _L("-");
    GpuTime(dur - pos, t);
    if (dur > 0) iText->Draw(EFTiny, t, aX2, ty, KWhite, ta, 0, CGpuText::ERight);
    // between the times: what is wrong, or the sound's quality and where it comes from
    TInt st = m.PlayState();
    TBuf<100> f;
    TUint32 dot = 0;
    if (st == EUiError) f = _L("Cannot play");
    else if (st == EUiLoading)
        {
        TInt b = m.BufferingPercent();
        if (b >= 0) f.Format(_L("Loading %d%%"), b);
        else f = _L("Loading...");
        }
    else
        {
        TBuf<64> q;
        TInt k = m.PlayerFormat(q);
        f = q;
        dot = k == 2 ? 0x4FC3F7 : (k == 3 ? 0xFFB74D : (k ? 0x7BD88F : 0));
        }
    TReal32 fw = iText->Width(EFTiny, f), room = aX2 - aX1 - 100;
    if (fw > room) fw = room;
    if (dot && f.Length()) iGl->Rect(iGl->White(), aCx - fw / 2 - 11, ty - 3, 6, 6, dot, dot, 0.9f, 3);
    iText->Draw(EFTiny, f, aCx - fw / 2, ty, st == EUiError ? KUiErr : KWhite, 0.62f, room);

    TReal32 cy = aOy + aCtlY;
    Btn(EIcRew, 34, aCx - 84, cy, KWhite, 1, APrev, 38, 34);
    if (st == EUiLoading)
        {
        // three dots, one after another
        TInt ph = (TInt)(NowUs() / 200000 % 3);
        for (TInt k = -1; k <= 1; k++)
            iGl->Rect(iGl->White(), aCx + k * 14 - 4, cy - 4, 8, 8, KWhite, KWhite, k + 1 == ph ? 1 : 0.4f, 4);
        Hot(AToggle, 0, aCx - 42, cy - 36, 84, 72);
        }
    else Btn(st == EUiPlaying ? EIcPause : EIcPlay, 40, aCx, cy, KWhite, 1, AToggle, 42, 36);
    Btn(EIcFf, 34, aCx + 84, cy, KWhite, 1, ANext, 38, 34);

    TReal32 vy = aOy + aVolY;
    iVolX1 = aX1 + 26; iVolX2 = aX2 - 26;
    // a speaker, small and loud
    for (TInt k = 0; k < 2; k++) Btn(k ? EIcVolHi : EIcVolLo, 20, k ? aX2 - 4 : aX1 + 4, vy, KWhite, 0.7f, k ? AVolUp : AVolDown, 18, 20);
    Slider(iVolX1, iVolX2, vy, iVolShow, 0, iVolGrow);
    Hot(AVol, 0, iVolX1 - 6, vy - 20, iVolX2 - iVolX1 + 12, 40);

    TReal32 ry = aOy + aRowY, x1 = aX1 + 6, step = (aX2 - aX1 - 12) / 5;
    TUiEq eq;
    TBool haveEq = m.Eq(eq);
    TBool ly = iLTo > 0 && iKind == LLyrics, qu = iLTo > 0 && iKind != LLyrics;
    TInt rep = m.Repeat();
    const CUiItem* cur = m.Current();
    TBool like = cur && m.Liked(*cur);
    Btn(EIcLyrics, 22, x1, ry, ly ? KAmber : KWhite, ly ? 1 : 0.7f, ALyrics, step / 2, 24);
    Btn(EIcShuffle, 22, x1 + step, ry, m.Shuffle() ? KAmber : KWhite, m.Shuffle() ? 1 : 0.7f, AShuffle, step / 2, 24);
    Btn(like ? EIcHeartOn : EIcHeart, 22, x1 + 2 * step, ry, like ? KAmber : KWhite, like ? 1 : 0.7f, ALike, step / 2, 24);
    if (haveEq) Btn(EIcEq, 22, x1 + 3 * step, ry, eq.iOn ? KAmber : KWhite, eq.iOn ? 1 : 0.7f, AEq, step / 2, 24);
    Btn(rep == EUiRepeatOne ? EIcRepeat1 : EIcRepeat, 22, x1 + 4 * step, ry, rep ? KAmber : KWhite, rep ? 1 : 0.7f, ARepeat, step / 2, 24);
    Btn(EIcQueue, 22, x1 + 5 * step, ry, qu ? KAmber : KWhite, qu ? 1 : 0.7f, AQueue, step / 2, 24);
    }

void CGpuUi::DrawPlayer()
    {
    const CUiItem* it = M().Current();
    if (iP <= 0 || !it) return;
    TReal32 w = iGl->W(), h = iGl->H(), oy = (1 - iP) * h, l = Clamp01(iL);
    TBool land = Land();
    TBool vid = M().VideoBar();
    // what is behind steps back into the dark
    iGl->Rect(iGl->White(), 0, 0, w, h, 0, 0, 0.6f * Clamp01(iP), 0, 0.01f);
    if (vid && land) { DrawVideoLand(oy); return; }
    Hot(ASheet, 0, 0, oy, w, h);
    CCover* c = ItemCover(it, ETrue);
    CCover* old = iSong < 1 && iOldId ? iCovers->Get(*iOldId, EFalse) : NULL;
    TReal32 now = old ? iSong : 1;
    TReal32 r = 10 * Clamp01((1 - iP) * 12);
    iGl->Rect(iGl->White(), 0, oy, w, h + 20, 0x3A3A40, 0x202024, 1, r, 1.4f);
    if (old && old->iBack) iGl->Rect(old->iBack, 0, oy, w, h + 20, KWhite, KWhite, 1, r, 1.4f);
    if (c && c->iBack) iGl->Rect(c->iBack, 0, oy, w, h + 20, KWhite, KWhite, c->iFade * now, r, 1.4f);
    iGl->Rect(iGl->White(), w / 2 - 16, oy + 11, 32, 4, KWhite, KWhite, 0.9f, 2);

    // the cover, at home or shrunk into the corner beside a list
    TReal32 s, x, y, sx, sy, ss = 54, top, lx, lw, bottom;
    if (land)
        {
        s = Min((TReal32)257, h - 100); x = 21; y = (h - s) / 2 + 4;
        sx = 21; sy = 24; lx = 8; lw = 300; top = sy + ss + 12; bottom = h;
        }
    else
        {
        s = Min(w - 60, h - 360); x = (w - s) / 2; y = 61;
        sx = 24; sy = 60; lx = 10; lw = w - 20; top = sy + ss + 10; bottom = h - 236;
        }
    TReal32 cs = Mix(s, ss, l), cx = Mix(x, sx, l) + iCoverDx * (1 - l), cy = oy + Mix(y, sy, l);
    TReal32 press = Pressed(ACover, 0) ? 1 - 0.02f * iPress : 1;
    cx += cs * (1 - press) / 2; cy += cs * (1 - press) / 2; cs *= press;
    if (vid)
        {
        // the picture's place; its window lies over it while nothing moves (PlaceVideo)
        TReal32 vw = Mix(w, 70, l), vx = Mix(0, 16, l) + iCoverDx * (1 - l), vy = oy + Mix(VideoTop(), 72, l);
        Picture(vx, vy, vw, vw * 9 / 16);
        TBuf<80> t;
        M().VideoText(t);
        if (t.Length() && l < 0.5f) iText->Draw(EFRow, t, vx + vw / 2, vy + vw * 9 / 32, KWhite, 0.75f, vw - 40, CGpuText::ECentre);
        TReal32 vh = vw * 9 / 16, on = Clamp01(1 - 3 * l) * (iP >= 1 ? 1 : 0);
        Hot(l < 0.5f ? AVideo : ACover, 0, vx, vy, vw, vh);
        DrawSkip(vx, vy, vw, vh);
        if (on > 0 && Abs(iCoverDx) < 0.5f)
            {
            QualityPill(12, vy + vh - 40, on);
            DlPill(80, vy + vh - 40, on);
            iGl->Rect(iGl->White(), w - 46, vy + vh - 42, 34, 34, 0, 0, 0.5f * on, 17, 1.4f);
            Btn(EIcFull, 18, w - 29, vy + vh - 25, KWhite, on, AFull, 27, 27);
            }
        }
    else
        {
        iGl->Shadow(cx, cy + 7, cs, cs, 24 * (1 - 0.6f * l), 0.5f);
        if (old) Art(old, cx, cy, cs, Mix(9, 5, l), 1, l > 0.95f);
        Art(c, cx, cy, cs, Mix(9, 5, l), now, l > 0.95f);
        Hot(ACover, 0, cx, cy, cs, cs);
        }

    TPtrC artist(it->iArtist && it->iArtist->Length() ? *it->iArtist : *it->iSub);
    TReal32 full = Clamp01(1 - 2 * l) * now, small = Clamp01(2 * l - 1) * now;
    if (land)
        {
        TReal32 mx = 470, tw = 300;
        iText->Draw(EFTitle, *it->iTitle, mx, oy + 71, KWhite, now, tw, CGpuText::ECentre);
        ArtistLine(*it, artist, mx, oy + 95, now, tw);
        Hot(APlArtist, 0, mx - 100, oy + 82, 200, 26);
        if (it->iAlbum) iText->Draw(EFSub, *it->iAlbum, mx, oy + 117, KWhite, 0.42f * now, tw, CGpuText::ECentre);
        DrawControls(mx, 326, 613, 155, 219, 272, 321, oy);
        }
    else
        {
        iText->Draw(EFTitle, *it->iTitle, w / 2, oy + h - 268, KWhite, full, w - 50, CGpuText::ECentre);
        ArtistLine(*it, artist, w / 2, oy + h - 244, full, w - 50);
        if (full > 0.5f) Hot(APlArtist, 0, w / 2 - 100, oy + h - 257, 200, 24);
        DrawControls(w / 2, 32, w - 32, h - 214, h - 142, h - 84, h - 33, oy);
        }
    TReal32 smw = land ? 210 : w - 140;
    iText->Draw(EFRowB, *it->iTitle, sx + ss + 14, oy + sy + 17, KWhite, small, smw);
    iText->Draw(EFSub, artist, sx + ss + 14, oy + sy + 39, KWhite, 0.62f * small, smw);
    Btn(EIcMore, 20, w - 24, oy + 22, KWhite, 0.8f, AMore, 24, 21);
    TInt av = M().AvMode();
    if (av >= 0) Seg(land ? 396 : w / 2 - 74, oy + (land ? 14 : 22), _L("Song"), _L("Video"), av != 0, 1, AAv);
    if (l > 0.02f)
        {
        TReal32 la = Clamp01(l * 1.6f - 0.6f), dy = 26 * (1 - l);
        if (iKind == LLyrics) DrawLyrics(lx, top + dy, lw, bottom, oy, la);
        else DrawList(lx, top + dy, lw, bottom, oy, la);
        }
    }

// the player's second line, a hi-res file with its badge before the artist
void CGpuUi::ArtistLine(const CUiItem& it, const TDesC& aArtist, TReal32 aMid, TReal32 aY, TReal32 aAlpha, TReal32 aRoom)
    {
    TReal32 bw = it.iHires ? iText->Width(EFTiny, _L("Hi-Res")) + 20 : 0, room = aRoom - bw;
    TReal32 aw = Min(iText->Width(EFRow, aArtist), room), x = aMid - (aw + bw) / 2;
    if (bw) Badge(x + bw - 8, aY, aAlpha);
    iText->Draw(EFRow, aArtist, x + bw, aY, KWhite, (Pressed(APlArtist, 0) ? 0.9f : 0.62f) * aAlpha, room);
    }

void CGpuUi::DrawList(TReal32 x, TReal32 aTop, TReal32 w, TReal32 aBottom, TReal32 aOy, TReal32 aAlpha)
    {
    TBool rel = iKind == LRelated;
    TReal32 hy = aOy + aTop + 14, qw = iText->Width(EFRowB, _L("Up next"));
    iText->Draw(EFRowB, _L("Up next"), x + 14, hy, KWhite, aAlpha * (rel ? 0.45f : 1));
    TBool offline = M().Setting(ESetOfflineMode);          // nothing to look up then
    if (!offline) iText->Draw(EFRowB, _L("Related"), x + 34 + qw, hy, KWhite, aAlpha * (rel ? 1 : 0.45f));
    aTop += 32;
    TReal32 y0 = aOy + aTop, vh = aBottom - aTop;
    if (aAlpha > 0.6f) Hot(AList, 0, x, y0, w, vh);
    const RPointerArray<CUiItem>* q = NULL;
    TInt cur = M().Queue(q), n = rel ? iRel.Count() : (q ? q->Count() : 0);
    iList.iMax = Max((TReal32)0, n * KListH - vh + 8);
    if (!iList.iHeld && iList.iPos > iList.iMax && iList.iPos > iList.iMax + vh) iList.iPos = iList.iMax;
    if (!n)
        {
        const RPointerArray<CUiShelf>* sh = NULL;
        TInt st = rel ? M().Feed(EFeedRelated, sh) : ELoadOk;
        TPtrC t(!rel ? _L("Nothing up next") : (st == ELoadBusy ? _L("Loading...") : _L("Nothing related")));
        iText->Draw(EFRow, t, x + w / 2, y0 + 50, KWhite, 0.6f * aAlpha, 0, CGpuText::ECentre);
        }
    iGl->Clip(x, y0, w, vh);
    for (TInt i = Max(0, (TInt)(iList.iPos / KListH)); i < n; i++)
        {
        TReal32 y = y0 + i * KListH - iList.iPos;
        if (y > y0 + vh) break;
        const CUiItem* it = rel ? iRel[i].iItem : (*q)[i];
        if (!it) { iText->Draw(EFRowB, *iRel[i].iHead, x + 14, y + 32, KWhite, aAlpha, w - 28); continue; }
        TBool on = !rel && i == cur;
        if (Pressed(ARow, i)) iGl->Rect(iGl->White(), x + 4, y + 1, w - 8, KListH - 2, KWhite, KWhite, 0.12f * iPress, 6);
        // covers of rows that only fly past are not loaded
        Art(ItemCover(it, Abs(iList.iVel) < 900), x + 14, y + 6, 42, 4, aAlpha, ETrue);
        iText->Draw(on ? EFRowB : EFRow, *it->iTitle, x + 68, y + 18, on ? KAmber : KWhite, aAlpha, w - 108);
        TPtrC a(it->iArtist && it->iArtist->Length() ? *it->iArtist : *it->iSub);
        iText->Draw(EFTiny, a, x + 68, y + 38, KWhite, 0.6f * aAlpha, w - 108);
        iText->Icon(EIcMore, 16, x + w - 18, y + 27, KWhite, 0.55f * aAlpha);
        if (aAlpha > 0.6f)
            {
            TReal32 a1 = Max(y, y0), a2 = Min(y + KListH, y0 + vh);
            Hot(ARow, i, x, a1, w - 42, a2 - a1);
            Hot(ARowMore, i, x + w - 42, a1, 42, a2 - a1);
            }
        }
    iGl->NoClip();
    if (aAlpha > 0.6f)
        {
        Hot(AQueue, 1, x, hy - 18, qw + 24, 34);
        if (!offline) Hot(ARelated, 1, x + 24 + qw, hy - 18, 90, 34);
        }
    }

void CGpuUi::BuildLyrics(TReal32 aW)
    {
    iLines.Reset();
    iLinesW = aW;
    iLinesGen = iText->Gen();
    const CUiLyrics* ly = NULL;
    if (M().Lyrics(ly) != ELoadOk || !ly) return;
    for (TInt i = 0; i < ly->iLines.Count(); i++)
        {
        TPtrC t(*ly->iLines[i]);
        TInt at = 0;
        do  {
            TLine l;
            l.iLine = i; l.iAt = at;
            l.iLen = t.Length() - at > 0 ? iText->Break(EFLyric, t.Mid(at), aW) : 0;
            if (iLines.Append(l) != KErrNone) return;
            at += l.iLen;
            }
        while (at < t.Length());
        }
    }

TInt CGpuUi::LyricLine()
    {
    const CUiLyrics* ly = NULL;
    if (M().Lyrics(ly) != ELoadOk || !ly || !ly->iSynced) return -1;
    TInt pos = PosMs() + 150, i = -1;
    while (i + 1 < ly->iTimes.Count() && ly->iTimes[i + 1] <= pos) i++;
    return i;
    }

void CGpuUi::DrawLyrics(TReal32 x, TReal32 aTop, TReal32 w, TReal32 aBottom, TReal32 aOy, TReal32 aAlpha)
    {
    TReal32 y0 = aOy + aTop, vh = aBottom - aTop, tx = x + 16, tw = w - 32;
    if (aAlpha > 0.6f) Hot(AList, 0, x, y0, w, vh);
    const CUiLyrics* ly = NULL;
    TInt st = M().Lyrics(ly);
    if (st != ELoadOk || !ly || !ly->iLines.Count())
        {
        TPtrC t(st == ELoadBusy ? _L("Loading...") : _L("No lyrics for this song"));
        iText->Draw(EFRow, t, x + w / 2, y0 + 60, KWhite, 0.6f * aAlpha, 0, CGpuText::ECentre);
        return;
        }
    if (iLinesW != tw || (iLinesGen != iText->Gen() && !iText->Missing())) BuildLyrics(tw);
    const TReal32 KH = 31, KGap = 13;
    TInt cur = LyricLine();
    if (cur != iLine) { iLineOld = iLine; iLine = cur; iLineFade = 0; }
    iGl->Clip(x, y0, w, vh);
    TReal32 y = 8, at = -1;
    for (TInt i = 0; i < iLines.Count(); i++)
        {
        const TLine& l = iLines[i];
        if (i && l.iAt == 0) y += KGap;
        if (l.iLine == cur && at < 0) at = y;
        TReal32 yy = y0 + y - iList.iPos;
        if (yy > y0 - KH && yy < y0 + vh)
            {
            TReal32 a = !ly->iSynced ? 0.92f : (l.iLine == cur ? Mix(0.38f, 1, iLineFade) : (l.iLine == iLineOld ? Mix(1, 0.38f, iLineFade) : 0.38f));
            if (Pressed(ALine, l.iLine)) a = Min((TReal32)1, a + 0.3f * iPress);
            // lines leave and arrive softly at both ends
            a *= Clamp01((yy - y0 + KH) / 36) * Clamp01((y0 + vh - yy) / 36);
            if (l.iLen) iText->Draw(EFLyric, ly->iLines[l.iLine]->Mid(l.iAt, l.iLen), tx, yy + KH / 2, KWhite, a * aAlpha, tw + 6);
            if (ly->iSynced && aAlpha > 0.6f) Hot(ALine, l.iLine, x, Max(yy, y0), w, Min(yy + KH, y0 + vh) - Max(yy, y0));
            }
        y += KH;
        }
    iGl->NoClip();
    iList.iMax = Max((TReal32)0, y - vh * (ly->iSynced ? 0.6f : 1) + 10);
    // follows the song, unless a finger looked around less than 4 s ago
    if (at >= 0 && !iList.iHeld && NowUs() - iListTouch > 4000000)
        {
        TReal32 to = Lim(at - vh * 0.3f, 0, iList.iMax);
        if (Abs(to - (iList.iAnim ? iList.iTo : iList.iPos)) > 1) { iList.To(to); Kick(); }
        }
    }

// ------------------------------------------------------------------ menu and toast
void CGpuUi::Sheet(const TDesC& aTitle, const MDesCArray& aRows)
    {
    delete iMenuTitle; iMenuTitle = aTitle.Alloc();
    delete iMenuRows; iMenuRows = NULL;
    TRAPD(e, iMenuRows = new (ELeave) CDesCArrayFlat(8);
             for (TInt i = 0; i < aRows.MdcaCount(); i++) iMenuRows->AppendL(aRows.MdcaPoint(i).Left(120)));
    if (e != KErrNone) { iHost.GpuSheetDone(-1); return; }
    iMenuOn = ETrue;
    iMenuVel = 0;
    iMenuScroll.Reset();
    LetGo();
    Kick();
    }

void CGpuUi::SheetGone()
    {
    iMenuOn = EFalse;
    LetGo();
    Kick();
    }

void CGpuUi::DrawMenu()
    {
    if (iMenu <= 0 || !iMenuRows) return;
    TReal32 w = iGl->W(), h = iGl->H(), m = Clamp01(iMenu);
    TInt n = iMenuRows->MdcaCount();
    iGl->Rect(iGl->White(), 0, 0, w, h, 0, 0, 0.62f * m, 0, 0.01f);
    TReal32 sw = Min(w, (TReal32)400), x = (w - sw) / 2, head = 58;
    TReal32 vh = Min(n * KMenuH, h - 72 - head), sh = head + vh + 12, y = h - sh * m;
    iMenuScroll.iMax = Max((TReal32)0, n * KMenuH - vh);
    if (iMenuOn) { Hot(AMenuOut, 0, 0, 0, w, h); Hot(AMenu, 0, x, y, sw, sh); }
    iGl->Shadow(x, y, sw, sh, 24, 0.5f);
    iGl->Rect(iGl->White(), x, y, sw, sh + 20, 0x26262A, 0x1C1C1E, 1, 14, 1.4f);
    if (iMenuTitle) iText->Draw(EFRowB, *iMenuTitle, x + 22, y + 32, KWhite, 1, sw - 44);
    TReal32 y0 = y + head;
    iGl->Clip(x, y0, sw, vh);
    for (TInt i = 0; i < n; i++)
        {
        TReal32 yy = y0 + i * KMenuH - iMenuScroll.iPos;
        if (yy < y0 - KMenuH || yy > y0 + vh) continue;
        if (Pressed(AMenuRow, i)) iGl->Rect(iGl->White(), x + 8, yy, sw - 16, KMenuH, KWhite, KWhite, 0.12f * iPress, 8);
        TPtrC t(iMenuRows->MdcaPoint(i)), val;
        if (t.Length() && t[0] == '\n')      // a heading: nothing to tap
            {
            iText->Draw(EFTiny, t.Mid(1), x + 22, yy + KMenuH - 13, 0x8C8C90, 1, sw - 44);
            continue;
            }
        TInt tab = t.Locate('\t');           // "Name<tab>value"
        if (tab >= 0) { val.Set(t.Mid(tab + 1)); t.Set(t.Left(tab)); }
        TReal32 vw = val.Length() ? iText->Width(EFRow, val) : 0;
        if (vw > sw * 0.55f)
            {
            iText->Draw(EFTiny, t, x + 22, yy + 14, 0x8C8C90, 1, sw - 44);
            iText->Draw(EFSub, val, x + 22, yy + 33, 0xF2F2F2, 1, sw - 44);
            t.Set(KNullDesC);
            vw = 0;
            }
        iText->Draw(EFRow, t, x + 22, yy + KMenuH / 2, 0xF2F2F2, 1, sw - 56 - vw);
        if (vw) iText->Draw(EFRow, val, x + sw - 22 - vw, yy + KMenuH / 2, KAmber, 1, vw + 1);
        if (iMenuOn) Hot(AMenuRow, i, x, Max(yy, y0), sw, Min(yy + KMenuH, y0 + vh) - Max(yy, y0));
        }
    iGl->NoClip();
    }

void CGpuUi::DrawToast(TInt64 aNow)
    {
    if (!iToast.Length()) return;
    if (aNow > iToastEnd) { iToast.Zero(); SetTick(); return; }
    TReal32 a = Clamp01((TReal32)(TInt)(iToastEnd - aNow) / 250000);
    TReal32 w = iGl->W(), tw = Min(iText->Width(EFSub, iToast), w - 60), y = iGl->H() - (iP > 0.5f ? 60 : 118);
    iGl->Rect(iGl->White(), w / 2 - tw / 2 - 16, y, tw + 32, 36, 0x3A3A3E, 0x303034, 0.96f * a, 18, 1.4f);
    iText->Draw(EFSub, iToast, w / 2, y + 18, KWhite, a, tw, CGpuText::ECentre);
    }

// ------------------------------------------------------------------ a frame
void CGpuUi::Ahead()
    {
    // the nearest covers first; while moving only what the screen would show empty
    TInt n = iHost.GpuAlbums();
    TBool fast = iGrab == GFlow || Abs(iVel) > 0.6f;
    TInt mid = fast && iGrab != GFlow ? Max(0, Min(n - 1, (TInt)(iTarget + 0.5f))) : Near();
    for (TInt r = 0; r <= (fast ? 3 : 10); r++)
        for (TInt s = -1; s <= 1; s += 2)
            {
            TInt i = mid + r * s;
            if (i >= 0 && i < n && (r || s < 0)) AlbumCover(i, ETrue);
            }
    }

TBool CGpuUi::Frame()
    {
    if (!iShown || !iFg || iLost) { iLast = 0; return EFalse; }
    TInt64 now = NowUs();
    TReal32 dt = iLast ? (TReal32)(TInt)(now - iLast) / 1000000 : 0.016f;
    if (dt > 0.05f) dt = 0.05f;             // after a pause: no leap
    iLast = now;
    if (iDown && !iMoved && !iHeld && iGrab == GNone && now - iDownT > KHoldUs)
        {
        iHeld = ETrue;
        TInt act = iHot.iAct, arg = iHot.iArg;
        Hold(act, arg);                     // may bring up the menu and wait for it
        if (!iShown) return EFalse;
        now = NowUs();
        iStN = 0;                           // that wait is no stutter
        }
    TBool moving = iDown;
    if (iGrab != GFlow && Spring(iPos, iVel, iTarget, 9.5f, dt, 0.0008f)) moving = ETrue;
    if (Spring(iOpen, iOpenVel, iOpenTo, 13, dt, 0.0015f)) moving = ETrue;
    if (iGrab != GSheet && Spring(iP, iPVel, iPTo, 13, dt, 0.0012f)) moving = ETrue;
    if (Spring(iL, iLVel, iLTo, 13, dt, 0.0015f)) moving = ETrue;
    if (Spring(iNav, iNavVel, iNavTo, 13, dt, 0.0012f)) moving = ETrue;
    else if (iLev.Count() > iNavTo) Purge();
    if (iGrab != GPivot && Spring(iPv, iPvVel, iPvTo, 13, dt, 0.0012f)) moving = ETrue;
    if (Spring(iKb, iKbVel, iKbTo, 16, dt, 0.002f)) moving = ETrue;
    StepKeys(now);
    if (Spring(iEqP, iEqVel, iEqTo, 13, dt, 0.0012f)) moving = ETrue;
    if (StepPages(dt)) moving = ETrue;
    if (iEqChips.Step(dt)) moving = ETrue;
    if (iSrc.Step(dt)) moving = ETrue;
    TReal32 side = 0;
    if (Land())
        {
        TGpuHead hd;
        hd.iFlags = EGfHead;
        if (iNavTo > 0) { hd.iFlags = 0; CPageView* v = TopView(); if (v && v->iPage) v->iPage->GpuHead(hd); }
        if (hd.iFlags & EGfHead) side = 290;
        }
    if (!Land() || (iOpen <= 0.01f && iNav <= 0.01f)) iBarX = side;
    else if (Ease(iBarX, side, 14, dt)) moving = ETrue;
    if (Spring(iMenu, iMenuVel, iMenuOn ? 1 : 0, 16, dt, 0.002f)) moving = ETrue;
    if (iGrab != GCover && Spring(iCoverDx, iCoverVel, 0, 14, dt, 0.3f)) moving = ETrue;
    if (Ease(iPress, iDown && !iMoved ? 1 : 0, 18, dt)) moving = ETrue;
    if (Ease(iSeekGrow, iGrab == GSeek || iScrub ? 1 : 0, 16, dt)) moving = ETrue;
    if (Ease(iVolGrow, iGrab == GVol ? 1 : 0, 16, dt)) moving = ETrue;
    if (iSong < 1) { iSong = Min((TReal32)1, iSong + dt * 4); moving = ETrue; }
    if (iLineFade < 1) { iLineFade = Min((TReal32)1, iLineFade + dt * 5); moving = ETrue; }
    if (StepVideo(now, dt)) moving = ETrue;
    if (iGrab != GVol && iGrab != GGlass && Ease(iVolShow, M().VolumePermille() / 1000.0f, 14, dt)) moving = ETrue;
    if (iPage.Step(dt)) moving = ETrue;
    if (iList.Step(dt)) moving = ETrue;
    if (iMenuScroll.Step(dt)) moving = ETrue;
    if (iCovers->Step(dt)) moving = ETrue;
    if (iScrub)
        {
        // held next / previous: the longer, the faster
        iScrubS += dt;
        iScrubMs = Lim(iScrubMs + iScrub * dt * 1000 * Min((TReal32)50, 8 + 9 * iScrubS), 0, (TReal32)Max(0, M().DurationMs() - 500));
        moving = ETrue;
        }
    if (iWantTurn != iTurn || WantReal() != iReal)
        {
        iShade -= dt * 9;                   // out, turn, in
        if (iShade <= 0) { iShade = 0; SetTurn(iWantTurn); if (iLost) return EFalse; }
        moving = ETrue;
        }
    else if (iShade < 1) { iShade = Min((TReal32)1, iShade + dt * 5); moving = ETrue; }

    iHots.Reset();
    iHotOn = iWantCovers = ETrue;
    iMoreRow = -1;
    if (iP > 0.5f) ItemCover(M().Current(), ETrue);     // what is on the screen loads first
    if (iP < 1 && iNav < 1) Ahead();
    PlaceVideo();                           // first: the frame leaves a hole for it
    TBool bar = iBarShows;
    iGl->Begin();
    if (iP < 1 && iEqP < 1)
        {
        DrawLevels(dt);
        DrawBar();
        }
    if (iEqP < 1) DrawPlayer();
    DrawEq();
    DrawKeys();
    DrawMenu();
    DrawToast(now);
    DrawGlass();
    if (iShade < 1) iGl->Rect(iGl->White(), 0, 0, iGl->W(), iGl->H(), 0, 0, 1 - iShade, 0, 0.01f);
    TInt64 drawn = NowUs() - now;
    TInt e = iGl->End();
    if (e != KErrNone)
        {
        GpuLogF(iHost, _L("gpu: swap failed 0x%x"), e);
        iLost = ETrue;
        iHost.GpuLost();
        return EFalse;
        }
    TBool vid = M().VideoBar();
    iCovers->Pump(now, vid);
    if (vid != iVidMem) { iVidMem = vid; GpuMemLog(iHost); }
    iText->Pump();
    if (iBarShows != bar) moving = ETrue;
    if (moving) iHost.GpuMoving();
    else if (iHomeMore && iNav < 0.5f) { iHomeMore = EFalse; M().More(EFeedHome); }
    Stats(now, drawn, moving);
    CPageView* top = TopView();
    if (iMoreRow >= 0 && now > iMoreT && top && top->iPage && iP <= 0)
        {
        iMoreT = now + 3000000;             // it failed: not again at once
        top->iPage->GpuAct(EGaRow, iMoreRow, 0);
        }
    if (moving) return ETrue;
    iLast = 0;
    if (!iIdle) return EFalse;
    iIdle = iHost.GpuIdle();                // lists that are made ahead, one at a time
    return iIdle;
    }

// a line per movement that stuttered, and for every 20th of the others
void CGpuUi::Stats(TInt64 aNow, TInt64 aDrawUs, TBool aMoving)
    {
    if (iStN) { TInt64 gap = aNow - iStLast; if (gap > iStWorst) iStWorst = gap; if (gap > 25000) iStSlow++; }
    else { iStStart = aNow; iStWorst = iStDraw = 0; iStSlow = 0; }
    iStLast = aNow;
    iStN++;
    iStDraw += aDrawUs;
    if (aMoving && iStN < 600) return;
    TInt ms = (TInt)((aNow - iStStart) / 1000);
    if (iStN > 10 && (iStWorst > 34000 || iStRuns++ % 20 == 0))
        GpuLogF(iHost, _L("gpu: %d frames in %d ms = %d fps, worst gap %d ms, over 25 ms %d, draw avg %d us, player %d album %d"),
            iStN, ms, ms ? (iStN - 1) * 1000 / ms : 0, (TInt)(iStWorst / 1000), iStSlow, (TInt)(iStDraw / iStN), iP > 0, iOpen > 0);
    iStN = 0;
    }

// ------------------------------------------------------------------ touch
void CGpuUi::Velocity(TInt64 aNow, TReal32& aVx, TReal32& aVy) const
    {
    // speed over the last 120 ms; a finger that rested before lifting throws nothing
    aVx = aVy = 0;
    TInt i = 0;
    while (i < iTrail && aNow - iTrailT[i] > 120000) i++;
    if (i >= iTrail - 1) return;
    TInt us = (TInt)(iTrailT[iTrail - 1] - iTrailT[i]);
    if (us <= 0) return;
    aVx = (iTrailP[iTrail - 1].iX - iTrailP[i].iX) * 1000000.0f / us;
    aVy = (iTrailP[iTrail - 1].iY - iTrailP[i].iY) * 1000000.0f / us;
    }

void CGpuUi::SeekTo(TReal32 aX)
    {
    iSeekMs = (TInt)(Clamp01((aX - iSeekX1) / (iSeekX2 - iSeekX1)) * M().DurationMs());
    }

void CGpuUi::VolTo(const TPoint& aP, TBool aEnd)
    {
    iVolShow = Clamp01(iVolUpright ? 1 - (aP.iY - iGlY) / iGlH : (aP.iX - iVolX1) / (iVolX2 - iVolX1));
    TInt pm = (TInt)(iVolShow * 1000 + 0.5f);
    // the sound follows in steps of 1%
    if (!aEnd && Abs(pm - iVolSent) < 10) return;
    iVolSent = aEnd ? -1 : pm;
    M().Command(ECmdVolumeFine, NULL, aEnd ? pm | 0x10000 : pm);
    }

void CGpuUi::HandlePointerEventL(const TPointerEvent& aEvent)
    {
    if (!iShown) return;
    TPoint p = iGl->ToLayout(aEvent.iPosition);
    TInt64 now = NowUs();
    iCtlT = now;
    switch (aEvent.iType)
        {
    case TPointerEvent::EButton1Down:
        {
        iDown = ETrue;
        iMoved = iHeld = EFalse;
        iGrab = GNone;
        iDownPt = iLastPt = p;
        iDownT = now;
        iTrail = 0;
        iPress = 0.25f;                     // answers in the very next frame
        iHot.iAct = ANone;
        iZoomS = 0;
        for (TInt i = iHots.Count() - 1; i >= 0; i--)
            {
            const THot& h = iHots[i];
            if (p.iX >= h.x && p.iX < h.x + h.w && p.iY >= h.y && p.iY < h.y + h.h) { iHot = h; break; }
            }
        TInt a = iHot.iAct;
        // a finger stops what glides under it; that touch is no tap
        CPageView* top = TopView();
        TBool page = a == APage || a == AAlbRow || a == APRow || a == APStrip || a == APArtist;
        TScroll* s = a == AMenu || a == AMenuRow ? &iMenuScroll : (a == AList || a == ARow || a == ARowMore || a == ALine ? &iList : (page ? PageScroll() : NULL));
        if (s && (Abs(s->iVel) > 30 && !s->iAnim)) { s->iVel = 0; iHot.iAct = page ? APage : (s == &iList ? AList : AMenu); iHot.iArg = 0; }
        if (s) s->iAnim = EFalse;
        TInt row = iHot.iArg >> 6;
        s = (a == APRow || a == APStrip) && top && top->iSideRow == row ? &top->iSideS : (a == ASource || a == ASrcStrip ? &iSrc : (a == AEqPreset || a == AEqStrip ? &iEqChips : NULL));
        if (s && Abs(s->iVel) > 30) { s->iVel = 0; iHot.iAct = a == APRow ? APStrip : (a == ASource ? ASrcStrip : (a == AEqPreset ? AEqStrip : a)); }
        if ((a == AFlow || a == AFlowRow || a == AFlowNext) && iOpenTo == 0 && (Abs(iVel) > 0.4f)) { iVel = 0; iTarget = iPos; iHot.iAct = AFlow; iHot.iArg = 2; }
        if (a == ASeek) { iGrab = GSeek; iSeekT = 0; SeekTo(p.iX); }
        else if (a == AVol || a == AGlass) { iVolUpright = a == AGlass; iGrab = iVolUpright ? GGlass : GVol; iVolSent = -1000; VolTo(p, EFalse); }
        else if (a == AKey) { iGrab = GKey; KeyDown(iHot.iArg); }
        else if (a == AEqBand || a == AEqWide) { iGrab = a == AEqBand ? GEqBand : GEqWide; iEqBand = iHot.iArg; EqDrag(p); }
        else if (a == APFast && top) { iGrab = GFast; iDownAt = top->iScroll.iPos; top->iScroll.iVel = 0; }
        break;
        }
    case TPointerEvent::EDrag:
        if (!iDown) break;
        if (iTrail == 6) { for (TInt i = 1; i < 6; i++) { iTrailT[i - 1] = iTrailT[i]; iTrailP[i - 1] = iTrailP[i]; } iTrail = 5; }
        iTrailT[iTrail] = now;
        iTrailP[iTrail++] = p;
        DragTo(p, now);
        break;
    case TPointerEvent::EButton1Up:
        if (!iDown) break;
        iDown = EFalse;
        Kick();
        Drop(p, now);                       // last: it may open a menu and wait for it
        break;
    default:
        break;
        }
    Kick();
    }

// a tile or a button of a top row: a tap even when the finger slid on it
TBool CGpuUi::IsButton(TInt aAct)
    {
    switch (aAct)
        {
    case ATile: case AFlowAgain: case ALibrary: case AMode: case ASearch: case AAppMenu: case AHires: case AHomeAgain:
    case APBack: case APHires: case APShuffle:
        return ETrue;
    default: return EFalse;
        }
    }

void CGpuUi::DragTo(const TPoint& p, TInt64 aNow)
    {
    TInt a = iHot.iAct;
    if (iGrab == GNone && !iHeld)
        {
        TInt dx = p.iX - iDownPt.iX, dy = p.iY - iDownPt.iY;
        if (Abs(dx) < 12 && Abs(dy) < 12) return;       // a finger never keeps still
        if (IsButton(a)) return;                        // nothing to drag there: Drop looks where it was lifted
        iMoved = ETrue;
        TBool side = Abs(dx) > Abs(dy);
        iDownPt = p;                        // no jump when it starts to move
        CPageView* top = TopView();
        if (a == ADead || a == AKbOut || (iEqTo > 0 && !iMenuOn))
            {
            iGrab = GDead;
            if (side && (a == AEqStrip || a == AEqPreset)) { iGrab = GSide; iHS = &iEqChips; }
            }
        else if (a == AMenu || a == AMenuRow) { iGrab = GMenu; iDownAt = iMenuScroll.iPos; iMenuScroll.iHeld = ETrue; }
        else if (a == AMenuOut) iGrab = GDead;
        else if (a == AList || a == ARow || a == ARowMore || a == ALine) { iGrab = GList; iDownAt = iList.iPos; iList.iHeld = ETrue; iList.iAnim = EFalse; }
        else if (iP > 0.5f)
            {
            if (VideoFull()) iGrab = GDead;
            else if (side && (a == ACover || a == AVideo) && iL < 0.5f) { iGrab = GCover; iDownAt = iCoverDx; }
            else if (!side) { iGrab = GSheet; iDownAt = iP; }
            else iGrab = GDead;
            }
        else if (iP > 0) iGrab = GDead;
        else if (a == ABar || a == AToggle || a == ANext || a == AShuffle || a == ARepeat)
            { if (!side && dy < 0) { iGrab = GSheet; iDownAt = iP; } else iGrab = GDead; }
        else if (iNavTo > 0)
            {
            iGrab = GDead;
            TInt row = iHot.iArg >> 6;
            if (side && top && top->iPage && (a == APRow || a == APStrip) && row < top->iSide.Count())
                {
                TGpuRow r;
                top->iPage->GpuRow(row, r);
                if (r.iKind == EGrCards || r.iKind == EGrChips)
                    {
                    if (top->iSideRow != row)
                        {
                        if (top->iSideRow >= 0) top->iSide[top->iSideRow] = Lim(top->iSideS.iPos, 0, top->iSideS.iMax);
                        top->iSideS.Reset();
                        top->iSideRow = row;
                        top->iSideS.iPos = top->iSide[row];
                        }
                    top->iSideS.iMax = SideMax(r, *top);
                    iGrab = GSide;
                    iHS = &top->iSideS;
                    }
                }
            if (!side && top && a != APBulk) { iGrab = GPage; iVS = &top->iScroll; iDownAt = iVS->iPos; iVS->iHeld = ETrue; iVS->iAnim = EFalse; HideKeys(); }
            }
        else if (a == ASource || a == ASrcStrip) { iGrab = side ? GSide : GDead; if (side) iHS = &iSrc; }
        else if (iOpenTo > 0)
            {
            if (side) iGrab = GDead;
            else { iGrab = GPage; iVS = &iPage; iDownAt = iPage.iPos; iPage.iHeld = ETrue; }
            }
        else if (side || a == AFlow) { iGrab = GFlow; iDownAt = iPos; iVel = 0; }
        else iGrab = GDead;
        if (iGrab == GSide) { iDownAt = iHS->iPos; iHS->iHeld = ETrue; iHS->iAnim = EFalse; }
        }
    iLastPt = p;
    switch (iGrab)
        {
    case GFlow:
        {
        TReal32 v = iDownAt - (p.iX - iDownPt.iX) / KStep, mx = Max(0, iHost.GpuAlbums() - 1);
        if (v < 0) v *= 0.35f;              // rubber band at the ends
        if (v > mx) v = mx + (v - mx) * 0.35f;
        iPos = v;
        break;
        }
    case GPage: case GList: case GMenu:
        {
        if (iGrab == GPage && !iVS) break;
        TScroll& s = iGrab == GPage ? *iVS : (iGrab == GList ? iList : iMenuScroll);
        TReal32 v = iDownAt - (p.iY - iDownPt.iY);
        if (v < 0) v *= 0.35f;
        if (v > s.iMax) v = s.iMax + (v - s.iMax) * 0.35f;
        s.iPos = v;
        if (iGrab == GList) iListTouch = aNow;
        break;
        }
    case GSheet:
        iP = Lim(iDownAt - (TReal32)(p.iY - iDownPt.iY) / iGl->H(), 0, 1);
        break;
    case GCover: iCoverDx = iDownAt + p.iX - iDownPt.iX; break;
    case GSide:
        {
        if (!iHS) break;
        TReal32 v = iDownAt - (p.iX - iDownPt.iX);
        if (v < 0) v *= 0.35f;
        if (v > iHS->iMax) v = iHS->iMax + (v - iHS->iMax) * 0.35f;
        iHS->iPos = v;
        break;
        }
    case GPivot: iPv = iDownAt - (TReal32)(p.iX - iDownPt.iX) / iGl->W(); break;
    case GFast:
        {
        CPageView* v = TopView();
        if (!v) break;
        TReal32 room = iGl->H() - 260;
        iMoved = ETrue;
        v->iScroll.iPos = Lim(iDownAt + (p.iY - iDownPt.iY) * v->iScroll.iMax / Max((TReal32)60, room), 0, v->iScroll.iMax);
        break;
        }
    case GEqBand: case GEqWide: EqDrag(p); break;
    case GSeek: SeekTo(p.iX); M().Command(ECmdScrubMs, NULL, iSeekMs); break;   // a video: its frame there
    case GVol: case GGlass: VolTo(p, EFalse); break;
    default: break;
        }
    }

void CGpuUi::Drop(const TPoint& p, TInt64 aNow)
    {
    TInt grab = iGrab, act = iHot.iAct, arg = iHot.iArg;
    iGrab = GNone;
    TReal32 vx, vy;
    Velocity(aNow, vx, vy);
    if (iScrub)
        {
        iScrub = 0;
        iSeekMs = (TInt)iScrubMs;
        iSeekT = aNow + 2500000;
        M().Command(ECmdSeekMs, NULL, iSeekMs);
        return;
        }
    switch (grab)
        {
    case GFlow:
        {
        TReal32 mx = Max(0, iHost.GpuAlbums() - 1);
        iVel = -vx / KStep;
        iTarget = (TReal32)(TInt)(Lim(iPos + iVel * 0.30f, 0, mx) + 0.5f);
        return;
        }
    case GPage: if (iVS) { iVS->iHeld = EFalse; iVS->iVel = -vy; } iVS = NULL; return;
    case GSide: if (iHS) { iHS->iHeld = EFalse; iHS->iVel = -vx; } iHS = NULL; return;
    case GPivot:
        {
        // one header further at most, also with a quick flick
        TReal32 v = -vx / iGl->W(), to = iPv + v * 0.22f, at = iPvTo;
        iPvVel = v;
        PivotTo(to > at + 0.5f ? at + 1 : (to < at - 0.5f ? at - 1 : at));
        return;
        }
    case GFast: return;
    case GKey: KeyUp(); return;
    case GEqBand: M().SetEq(EEqCommit, 0, 0); return;
    case GEqWide: M().SetEq(EEqSetWide, 0, (TInt)(iEqVal * 100 + 0.5f)); return;
    case GList: iList.iHeld = EFalse; iList.iVel = -vy; iListTouch = aNow; return;
    case GMenu: iMenuScroll.iHeld = EFalse; iMenuScroll.iVel = -vy; return;
    case GSheet:
        iPVel = -vy / iGl->H();
        iPTo = Abs(vy) > 350 ? (vy < 0 ? 1 : 0) : (iP > 0.5f ? 1 : 0);
        SetTick();
        return;
    case GCover:
        {
        // a sideways swipe on the cover: left = next song, right = previous
        TReal32 d = iCoverDx + vx * 0.12f;
        iCoverVel = vx;
        // nothing after this song: the cover springs back and the song goes on
        const RPointerArray<CUiItem>* q = NULL;
        TInt at = M().Queue(q);
        if (d < 0 && M().Repeat() != EUiRepeatAll && (!q || at + 1 >= q->Count())) return;
        if (Abs(d) > 80) M().Command(d < 0 ? ECmdNext : ECmdPrev, NULL, 0);
        return;
        }
    case GSeek:
        SeekTo(p.iX);
        iSeekT = aNow + 2500000;
        M().Command(ECmdScrubMs, NULL, -1);
        M().Command(ECmdSeekMs, NULL, iSeekMs);
        return;
    case GVol: VolTo(p, ETrue); return;
    case GGlass: VolTo(p, ETrue); iGlassT = aNow; return;
    case GDead: return;
    default: break;
        }
    if (iHeld || iMoved) return;
    if (IsButton(act) && (p.iX < iHot.x - 10 || p.iX > iHot.x + iHot.w + 10 || p.iY < iHot.y - 10 || p.iY > iHot.y + iHot.h + 10)) return;
    Do(act, arg);
    }

void CGpuUi::Hold(TInt aAct, TInt aArg)
    {
    // a held song opens its menu; held next / previous move through the song
    const RPointerArray<CUiItem>* q = NULL;
    switch (aAct)
        {
    case ANext: case APrev:
        if (M().DurationMs() <= 0) return;
        iScrubMs = PosMs();
        iScrub = aAct == ANext ? 1 : -1;
        iScrubS = 0;
        break;
    case AFlowRow: case AAlbRow: iDown = EFalse; iHost.GpuSongMenu(Near(), aArg); break;
    case ARow: iDown = EFalse; Do(ARowMore, aArg); break;
    case APRow:
        {
        CPageView* v = TopView();
        iDown = EFalse;
        if (v && v->iPage) v->iPage->GpuAct(EGaMenu, aArg >> 6, aArg & 63);
        break;
        }
    case ACover: case ABar: case AVideo: iDown = EFalse; M().Queue(q); M().Command(ECmdPlayerMenu, M().Current(), 0); break;
    default: iHeld = EFalse; iDownT = NowUs(); break;       // not for this one: it stays a tap
        }
    }

void CGpuUi::Do(TInt aAct, TInt aArg)
    {
    CPageView* top = TopView();
    MGpuPage* page = top ? top->iPage : NULL;
    TUiEq eq;
    switch (aAct)
        {
    case AFlow:
        {
        if (iOpenTo > 0 || aArg == 2) { iTarget = Near(); break; }     // it stopped a glide
        TInt n = iHost.GpuAlbums(), mid = Near();
        iTarget = mid;
        TReal32 dx = iDownPt.iX - iCx;
        if (!n || Abs(iDownPt.iY - iCy) > iSize / 2) break;
        if (Abs(dx) < iSize / 2)
            {
            TGpuAlbum al;
            iHost.GpuAlbum(mid, al);
            if (al.iItem)
                {
                iZoomX = iCx - iSize / 2; iZoomY = iCy - iSize / 2; iZoomS = iSize;
                iHost.GpuDo(EGpuOpenAlbum, mid, NULL);
                break;
                }
            TPtrC t; TBuf8<32> id; TInt s;
            TBool hr;
            iHost.GpuSong(mid, 0, t, id, s, hr);
            delete iKeep;
            iKeep = id.Alloc();
            iPage.Reset();
            iPageMins = -1;
            iOpenTo = 1;
            }
        else
            {
            TInt k = Max(1, 1 + (TInt)((Abs(dx) - iSize / 2 - 80) / 39 + 0.99f));
            iTarget = Max(0, Min(n - 1, mid + (dx > 0 ? k : -k)));
            }
        break;
        }
    case AFlowRow: case AAlbRow: if (Abs(iPos - iTarget) < 0.3f) iHost.GpuPlayAlbum(Near(), aArg, EFalse); break;
    case AAlbShuffle: iHost.GpuPlayAlbum(Near(), 0, ETrue); break;
    case ABack: iOpenTo = 0; break;
    case ASearch: iHost.GpuDo(EGpuSearch, 0, NULL); break;
    case ALibrary: iHost.GpuDo(EGpuLibrary, 0, NULL); break;
    case ABar: iPTo = 1; SetTick(); break;
    case AToggle: M().Command(ECmdToggle, NULL, 0); break;
    case ANext: M().Command(ECmdNext, NULL, 0); break;
    case APrev: M().Command(ECmdPrev, NULL, 0); break;
    case AShuffle: M().Command(ECmdShuffle, NULL, 0); break;
    case ARepeat: M().Command(ECmdRepeat, NULL, 0); break;
    case ALike: M().Command(ECmdLike, M().Current(), 0); break;
    case AFlowNext: iTarget = aArg; break;
    case ASource: iHost.GpuSetSource(aArg); break;
    case AHires: iHost.GpuDo(EGpuHires, 0, NULL); break;
    case ATile: iHost.GpuDo(EGpuTile, aArg, NULL); break;
    case AFlowAgain: iHost.GpuDo(EGpuBack, 0, NULL); break;
    case AHomeAgain: M().Request(EFeedHome, NULL, KNullDesC, 0); break;
    case AMode: if (aArg == !!M().Setting(ESetOfflineMode)) iHost.GpuDo(EGpuMode, 0, NULL); break;
    case AAppMenu: iHost.GpuDo(EGpuAppMenu, 0, NULL); break;
    case AKbOut: HideKeys(); break;
    case AKbClear: iKbText.Zero(); Typed(); break;
    case APBack: HideKeys(); iHost.GpuDo(EGpuBack, 0, NULL); break;
    case APivot: PivotTo(aArg); break;
    case APRow: HideKeys(); if (page) page->GpuAct(EGaRow, aArg >> 6, aArg & 63); break;
    case APBulk: if (page) page->GpuAct(EGaBulk, aArg, 0); break;
    case APSelAll: if (page) page->GpuAct(EGaSelAll, 0, 0); break;
    case APShuffle: if (page) page->GpuAct(EGaShuffle, 0, 0); break;
    case APSort: if (page) page->GpuAct(EGaSort, 0, 0); break;
    case APQuery: if (page) page->GpuAct(EGaQuery, 0, 0); break;
    case APHires: if (page) { top->iScroll.Reset(); page->GpuAct(EGaHires, aArg, 0); } break;
    case APArtist: case AAlbArtist: case APlArtist: OpenArtist(aAct); break;
    case ASheetDown: iPTo = 0; SetTick(); break;
    case AVideo: VideoTap(); break;
    case AFull: iForce = 1; Turn(); break;
    case AFullExit: iForce = iSens ? 0 : -1; Turn(); break;
    case AQuality: iHost.GpuDo(EGpuAv, 2, NULL); break;
    case AVidDl: iHost.GpuDo(EGpuAv, 3, NULL); break;
    case AEqBack: iEqTo = 0; break;
    case AEqOn: if (M().Eq(eq)) M().SetEq(EEqSetOn, 0, !eq.iOn); break;
    case AEqPreset: M().SetEq(EEqSetPreset, 0, aArg); break;
    case AEqBass: if (M().Eq(eq)) M().SetEq(EEqSetBass, 0, !eq.iBass); break;
    case AEqLoud: if (M().Eq(eq)) M().SetEq(EEqSetLoud, 0, !eq.iLoud); break;
    case AEqReset: M().SetEq(EEqSetReset, 0, 0); break;
    case AEq: ShowEq(); break;
    case AAv: if (aArg != (M().AvMode() != 0)) iHost.GpuDo(EGpuAv, aArg, NULL); break;
    case AMore: M().Command(ECmdPlayerMenu, M().Current(), 0); break;
    case AQueue: if (aArg) { if (iKind != LQueue) SetList(LQueue, ETrue); } else SetList(LQueue, !(iLTo > 0 && iKind != LLyrics)); break;
    case ARelated: if (iKind != LRelated) SetList(LRelated, ETrue); break;
    case ALyrics: SetList(LLyrics, !(iLTo > 0 && iKind == LLyrics)); break;
    case ACover: if (iLTo > 0) SetList(iKind, EFalse); break;
    case AVolDown: case AVolUp: M().Command(ECmdVolume, NULL, aAct == AVolUp ? 1 : -1); break;
    case ARow: case ARowMore:
        if (iKind == LQueue) M().Command(aAct == ARow ? ECmdJump : ECmdQueueMenu, NULL, aArg);
        else if (aArg < iRel.Count() && iRel[aArg].iItem)
            {
            if (aAct == ARow) iHost.GpuDo(EGpuOpen, 0, iRel[aArg].iItem);
            else M().Command(ECmdItemMenu, iRel[aArg].iItem, 0);
            }
        break;
    case ALine:
        {
        const CUiLyrics* ly = NULL;
        if (M().Lyrics(ly) != ELoadOk || !ly || aArg >= ly->iTimes.Count()) break;
        iSeekMs = ly->iTimes[aArg];
        iSeekT = NowUs() + 2500000;
        iListTouch = 0;
        M().Command(ECmdSeekMs, NULL, iSeekMs);
        break;
        }
    case AMenuOut: iHost.GpuSheetDone(-1); break;
    case AMenuRow: iHost.GpuSheetDone(aArg); break;
    default: break;
        }
    Kick();
    }

// the artist's page: of the song that plays, of the open album (its first song), or of a page's songs
void CGpuUi::OpenArtist(TInt aAct)
    {
    const CUiItem* it = NULL;
    CUiItem* own = NULL;
    if (aAct == APlArtist) it = M().Current();
    else if (aAct == AAlbArtist)
        {
        TPtrC t; TBuf8<32> id; TInt s;
        TBool hr;
        iHost.GpuSong(Near(), 0, t, id, s, hr);
        TRAP_IGNORE(own = M().LocalSongL(id));
        it = own;
        }
    else
        {
        CPageView* v = TopView();
        TGpuRow r;
        for (TInt i = 0; v && v->iPage && i < v->iPage->GpuRows() && !it; i++)
            {
            v->iPage->GpuRow(i, r);
            if (r.iKind == EGrItem && r.iItem && r.iItem->IsTrack() && r.iItem->iArtist->Length()) it = r.iItem;
            }
        }
    if (it) iHost.GpuDo(EGpuArtist, 0, it);
    delete own;
    }

// ------------------------------------------------------------------ turning
void CGpuUi::StartSensorL()
    {
    CSensrvChannelFinder* f = CSensrvChannelFinder::NewLC();
    RSensrvChannelInfoList list;
    CleanupClosePushL(list);
    TSensrvChannelInfo want;
    want.iChannelType = KSensrvChannelTypeIdOrientationData;
    f->FindChannelsL(list, want);
    if (!list.Count()) User::Leave(KErrNotFound);
    iSensor = CSensrvChannel::NewL(list[0]);
    iSensor->OpenChannelL();
    iSensor->StartDataListeningL(this, 1, 1, 0);
    CleanupStack::PopAndDestroy(2);
    }

void CGpuUi::DataReceived(CSensrvChannel& aChannel, TInt aCount, TInt)
    {
    TInt turn = iSens;
    for (TInt i = 0; i < aCount; i++)
        {
        TSensrvOrientationData d;
        TPckg<TSensrvOrientationData> p(d);
        if (aChannel.GetData(p) != KErrNone) break;
        // lying flat says nothing about how it is held: the screen stays as it is
        if (d.iDeviceOrientation == TSensrvOrientationData::EOrientationDisplayUp) turn = 0;
        else if (d.iDeviceOrientation == TSensrvOrientationData::EOrientationDisplayRightUp) turn = 1;
        else if (d.iDeviceOrientation == TSensrvOrientationData::EOrientationDisplayLeftUp) turn = 2;
        }
    if (turn == iSens) return;
    iSens = turn;
    if (!iHost.GpuTurnLocked()) iForce = -1;
    Turn();
    }

void CGpuUi::Turn()
    {
    TInt to = iForce >= 0 ? iForce : (iHost.GpuTurnLocked() ? 0 : iSens);
    if (to == iWantTurn) return;
    iWantTurn = to;
    LetGo();
    Kick();
    }
