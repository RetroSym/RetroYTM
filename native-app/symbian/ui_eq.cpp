// ui_eq: see ui_eq.h
#include "ui_eq.h"
#include "../core/aa.h"
#include "ui_view.h"
#include "ui_log.h"

_LIT(KEqTitle, "Equaliser");
_LIT(KEqSound, "Sound");
_LIT(KEqFull, "Full equaliser");
_LIT(KEqReset, "Reset to flat");
_LIT(KEqWaiting, "Changes apply once a song plays");
_LIT(KEqNoBands, "This phone has no equaliser");
_LIT(KEqNotHere, "Not on this phone");
_LIT(KEqOff, "Sound effects are off");

static const TUint32 KSheetBg = 0x161616;
static const TUint32 KTrack = 0x3A3A3A;
static const TUint32 KDimKnob = 0x9A9A9A;
static const TUint32 KSwOff = 0x4A4A4A;

// effects in the order shown: bass boost, wide stereo, loudness
static const TText* const KFxName[3] = { (const TText*)L"Bass boost", (const TText*)L"Wide stereo", (const TText*)L"Loudness" };
static const TText* const KFxSub[3] = { (const TText*)L"Deeper low end", (const TText*)L"Wider sound on headphones", (const TText*)L"Fuller sound when quiet" };
static const TInt KFxBit[3] = { EUiEqBass, EUiEqWide, EUiEqLoud };
static const TInt KWideDefault = 60;

static void FmtDb(TInt aMb, TDes& aOut)
    {
    aOut.Zero();
    TInt a = aMb < 0 ? -aMb : aMb;
    if (aMb > 0) aOut.Append('+');
    else if (aMb < 0) aOut.Append('-');
    aOut.AppendNum(a / 100);
    if (a % 100 >= 50) aOut.Append(_L(".5"));
    }

static void FmtHz(TInt aHz, TDes& aOut)
    {
    aOut.Zero();
    if (aHz >= 1000) { aOut.AppendNum(aHz / 1000); aOut.Append('k'); }
    else aOut.AppendNum(aHz);
    }

void UiEqIcon(TUiPainter& aP, TInt cx, TInt cy, TInt s, TUint32 aCol)
    {
    // three vertical lines with a knob each, at different heights
    TInt h = s / 2, gap = s * 3 / 10, w = Max(1, s / 10), r = Max(2, s / 7);
    static const TInt KKnob[3] = { -3, 3, -1 };        // knob offset in tenths of s
    yt::AaPath shape;
    aP.BeginShape(shape);
    for (TInt i = 0; i < 3; i++)
        {
        TInt x = cx + (i - 1) * gap;
        aP.Pill(x - w / 2, cy - h, x - w / 2 + w, cy + h, aCol);
        aP.Circle(x, cy + KKnob[i] * s / 10, r, aCol);
        }
    aP.EndShape(aCol);
    }

CUiEq* CUiEq::NewL(CUiView& aView, CUiScreen& aUnder)
    {
    CUiEq* self = new (ELeave) CUiEq(aView, aUnder);
    self->iWideMem = KWideDefault;
    self->iNoteY = -1;
    return self;
    }

CUiEq::~CUiEq()
    {
    FreeUnder();
    }

const TDesC& CUiEq::Title() const { return KEqTitle; }

void CUiEq::SetMode(TInt aMode)
    {
    iMode = aMode;
    iDown = EFalse;
    iDragging = EFalse;
    iHit = EHNone;
    if (iMode == EEqSheet)
        {
        if (!iUnderCv)
            {
            TRAPD(err, AllocUnderL());
            if (err != KErrNone) { UiLog(_L("eq: sheet bitmaps failed %d"), err); FreeUnder(); }
            }
        iUnderDirty = ETrue;
        }
    else FreeUnder();                   // the full screen covers everything
    iView.Redraw();
    }

void CUiEq::Activated() { iUnderDirty = ETrue; }

void CUiEq::Deactivated()
    {
    iDown = EFalse;
    iDragging = EFalse;
    iMode = EEqClosed;
    FreeUnder();
    }

void CUiEq::SizeChanged()
    {
    iDown = EFalse;
    iDragging = EFalse;
    iChipX = 0;
    if (iMode == EEqSheet)
        {
        FreeUnder();
        TRAPD(err, AllocUnderL());
        if (err != KErrNone) { UiLog(_L("eq: sheet bitmaps failed %d"), err); FreeUnder(); }
        iUnderDirty = ETrue;
        }
    }

void CUiEq::ModelChanged(TInt aWhat, TInt /*aFeed*/)
    {
    // the player under the sheet changes with the song; of the equaliser it only shows the
    // button's colour, so a slider moving does not paint the whole player again
    if (aWhat & EChgPlayer) iUnderDirty = ETrue;
    if (aWhat & EChgEq)
        {
        TUiEq e;
        if (iView.Model().Eq(e) && e.iOn != iUnderOn) { iUnderOn = e.iOn; iUnderDirty = ETrue; }
        }
    }

void CUiEq::AllocUnderL()
    {
    TSize full(iView.W(), iView.H());
    TInt sh = iView.U(80);
    iUnderCv = CUiCanvas::NewL(full, iView.Mode());
    iBlack = CUiCanvas::NewL(TSize(full.iWidth, sh), iView.Mode());
    iBlack->Gc().SetBrushColor(KRgbBlack);
    iBlack->Gc().Clear();
    iDimMask = CUiCanvas::NewL(TSize(full.iWidth, sh), EGray256);
    iDimMask->Gc().SetBrushColor(TRgb::Gray256(0xA0));    // about 63% black over the player
    iDimMask->Gc().Clear();
    }

void CUiEq::FreeUnder()
    {
    delete iUnderCv; iUnderCv = NULL;
    delete iBlack; iBlack = NULL;
    delete iDimMask; iDimMask = NULL;
    }

// the player, dimmed, into iUnderCv (painted again only when the player changes)
void CUiEq::DrawUnder()
    {
    if (!iUnderCv || !iBlack || !iDimMask) return;
    iUnderDirty = EFalse;
    CFbsBitGc& gc = iUnderCv->Gc();
    UiGcReset(gc);
    TUiPainter up(gc, iView.Fonts(), iView.W());
    iUnder.Draw(up, TRect(iUnderCv->Size()));
    TInt w = iView.W(), h = iView.H(), sh = iBlack->Size().iHeight;
    for (TInt y = 0; y < h; y += sh)
        gc.BitBltMasked(TPoint(0, y), iBlack->Bitmap(), TRect(0, 0, w, Min(sh, h - y)), iDimMask->Bitmap(), EFalse);
    }

// ------------------------------------------------------------------ layout
void CUiEq::Layout()
    {
    TInt w = iView.W(), h = iView.H();
    TBool land = iView.Land();
    iNoteY = -1;
    if (iMode == EEqSheet)
        {
        TInt pw = land ? Min(w, iView.U(440)) : w;
        TInt ph = Min(h - iView.U(8), iView.U(352));
        TInt x0 = (w - pw) / 2, y0 = h - ph;
        iPanel = TRect(x0, y0, x0 + pw, h);
        iSwitch = TRect(x0 + pw - iView.U(64), y0 + iView.U(20), x0 + pw - iView.U(20), y0 + iView.U(44));
        iBackBox = TRect();
        iChipRow = TRect(x0, y0 + iView.U(56), x0 + pw, y0 + iView.U(88));
        iBandX1 = x0 + iView.U(12);
        iBandX2 = x0 + pw - iView.U(12);
        iTrackT = y0 + iView.U(112);
        iTrackB = y0 + iView.U(200);
        iDbY = -1;
        iHzY = y0 + iView.U(210);
        TInt py1 = y0 + iView.U(238), py2 = y0 + iView.U(272);
        TInt m = iView.U(16), g = iView.U(8);
        TInt pillW = (pw - 2 * m - 2 * g) / 3;
        for (TInt i = 0; i < 3; i++)
            {
            TInt px = x0 + m + i * (pillW + g);
            iFx[i] = TRect(px, py1, px + pillW, py2);
            iFxSw[i] = TRect();
            }
        iWideY = -1;
        iLink = TRect(x0 + pw / 2 - iView.U(100), y0 + iView.U(288), x0 + pw / 2 + iView.U(100), Min(h, y0 + iView.U(336)));
        iReset = TRect();
        return;
        }
    // the full screen
    iPanel = TRect(0, 0, w, h);
    iBackBox = TRect(0, 0, iView.U(60), iView.U(56));
    iSwitch = TRect(w - iView.U(64), iView.U(16), w - iView.U(20), iView.U(40));
    iLink = TRect();
    TInt cardX1, cardX2, cardY;
    if (!land)
        {
        iChipRow = TRect(0, iView.U(62), w, iView.U(94));
        iBandX1 = iView.U(12);
        iBandX2 = w - iView.U(12);
        iDbY = iView.U(110);
        iTrackT = iView.U(140);
        iTrackB = iView.U(328);
        iHzY = iView.U(340);
        cardX1 = iView.U(12); cardX2 = w - iView.U(12); cardY = iView.U(372);
        TInt ry = Max(cardY + iView.U(3 * 56 + 16), h - iView.U(64));
        iReset = TRect(w / 2 - iView.U(90), ry, w / 2 + iView.U(90), ry + iView.U(44));
        iNoteY = cardY + iView.U(3 * 56 + 2);
        }
    else
        {
        TInt col = iView.U(232);
        iChipRow = TRect(0, iView.U(58), w, iView.U(90));
        iBandX1 = iView.U(8);
        iBandX2 = w - col - iView.U(8);
        iDbY = iView.U(100);
        iTrackT = iView.U(126);
        iTrackB = h - iView.U(44);
        iHzY = h - iView.U(34);
        cardX1 = w - col + iView.U(4); cardX2 = w - iView.U(12); cardY = iView.U(98);
        TInt ry = cardY + iView.U(3 * 56 + 10);
        iReset = TRect((cardX1 + cardX2) / 2 - iView.U(80), ry, (cardX1 + cardX2) / 2 + iView.U(80), ry + iView.U(40));
        iNoteY = ry + iView.U(48);
        if (iNoteY > h - iView.U(18)) iNoteY = -1;
        }
    for (TInt i = 0; i < 3; i++)
        {
        TInt y = cardY + i * iView.U(56);
        iFx[i] = TRect(cardX1, y, cardX2, y + iView.U(56));
        iFxSw[i] = TRect(cardX2 - iView.U(60), y + iView.U(16), cardX2 - iView.U(16), y + iView.U(40));
        }
    iWideX1 = cardX1 + iView.U(16);
    iWideX2 = cardX2 - iView.U(80);
    iWideY = iFx[1].iTl.iY + iView.U(44);
    }

TInt CUiEq::YOf(TInt aMb) const
    {
    TInt span = iEq.iMaxMb - iEq.iMinMb;
    if (span <= 0) return (iTrackT + iTrackB) / 2;
    TInt mb = Max(iEq.iMinMb, Min(iEq.iMaxMb, aMb));
    return iTrackB - (TInt)((TInt64)(mb - iEq.iMinMb) * (iTrackB - iTrackT) / span);
    }

TInt CUiEq::LevelAt(TInt aY) const
    {
    TInt y = Max(iTrackT, Min(iTrackB, aY));
    TInt span = iEq.iMaxMb - iEq.iMinMb;
    if (iTrackB <= iTrackT) return 0;
    TInt mb = iEq.iMinMb + (TInt)((TInt64)(iTrackB - y) * span / (iTrackB - iTrackT));
    // round to half a dB, and snap to 0 dB when close (easy to get back to flat)
    mb = (mb >= 0 ? mb + 25 : mb - 25) / 50 * 50;
    if (mb > -75 && mb < 75) mb = 0;
    return mb;
    }

TBool CUiEq::FxOffered(TInt aFx) const
    {
    return iEq.iHas < 0 || (iEq.iHas & KFxBit[aFx]) != 0;      // not known yet: show it as usable
    }

TBool CUiEq::FxOn(TInt aFx) const
    {
    if (aFx == 0) return iEq.iBass;
    if (aFx == 1) return iEq.iWide > 0;
    return iEq.iLoud;
    }

// ------------------------------------------------------------------ drawing
void CUiEq::DrawSwitch(TUiPainter& aP, const TRect& aBox, TBool aOn)
    {
    TInt r = aBox.Height() / 2;
    aP.RRect(aBox.iTl.iX, aBox.iTl.iY, aBox.iBr.iX, aBox.iBr.iY, r, aOn ? KUiAcc : KSwOff);
    TInt kx = aOn ? aBox.iBr.iX - r : aBox.iTl.iX + r;
    aP.Circle(kx, aBox.iTl.iY + r, r - iView.U(3), aOn ? KUiFg : 0xCCCCCC);
    }

void CUiEq::DrawChips(TUiPainter& aP)
    {
    const RPointerArray<HBufC>* names = NULL;
    TInt sel = iView.Model().Strings(EStrEqPresets, names);
    iChipCount = 0;
    if (!names) return;
    // positions in row coordinates (before the sideways scroll)
    TInt x = iView.U(16);
    for (TInt i = 0; i < names->Count() && i < KMaxChips; i++)
        {
        TInt cw = aP.Width(*(*names)[i], iView.U(13), i == sel) + iView.U(28);
        iChipL[i] = x;
        iChipR[i] = x + cw;
        x += cw + iView.U(8);
        iChipCount++;
        }
    TInt maxX = Max(0, x + iView.U(8) - iChipRow.Width());
    iChipX = Max(0, Min(maxX, iChipX));
    CFbsBitGc& gc = aP.Gc();
    UiGcSetClip(gc, iChipRow);
    TInt ox = iChipRow.iTl.iX - iChipX;
    TInt y1 = iChipRow.iTl.iY, y2 = iChipRow.iBr.iY;
    for (TInt i = 0; i < iChipCount; i++)
        {
        TInt cx1 = ox + iChipL[i], cx2 = ox + iChipR[i];
        if (cx2 <= iChipRow.iTl.iX || cx1 >= iChipRow.iBr.iX) continue;
        TBool on = i == sel;
        aP.RRect(cx1, y1, cx2, y2, (y2 - y1) / 2, on ? KUiFg : KUiChip);
        aP.TextCentre((cx1 + cx2) / 2, y1 + (y2 - y1 - iView.U(16)) / 2, *(*names)[i], on ? 0x111111 : KUiFg, iView.U(13), on);
        }
    UiGcNoClip(gc);
    }

void CUiEq::DrawBands(TUiPainter& aP, TBool aBig)
    {
    TBool bands = iEq.iHas < 0 || (iEq.iHas & EUiEqBands);
    TBool live = iEq.iOn && bands;
    TInt colW = (iBandX2 - iBandX1) / KUiEqBands;
    TInt zy = YOf(0);
    // the 0 dB line across the bands
    aP.Rect(iBandX1 + colW / 4, zy, iBandX2 - colW / 4, zy + 1, 0x2A2A2A);
    TInt tw = Max(2, iView.U(aBig ? 4 : 3));
    TInt kr = iView.U(aBig ? 10 : 7);
    TBuf<8> t;
    for (TInt i = 0; i < KUiEqBands; i++)
        {
        TInt cx = iBandX1 + colW * i + colW / 2;
        aP.RRect(cx - tw / 2, iTrackT, cx - tw / 2 + tw, iTrackB, tw / 2, KTrack);
        TInt ly = YOf(iEq.iLevel[i]);
        TInt fy1 = Min(ly, zy), fy2 = Max(ly, zy);
        if (fy2 > fy1) aP.Pill(cx - tw / 2, fy1, cx - tw / 2 + tw, fy2, live ? KUiAcc : KUiDim);
        TBool grabbed = iDown && iHit == EHBand && iHitArg == i;
        if (grabbed) aP.Circle(cx, ly, kr + iView.U(5), UiBlend(KUiBg, KUiAcc, 300));
        aP.Circle(cx, ly, kr, live ? KUiFg : KDimKnob);
        if (aBig)
            {
            FmtDb(iEq.iLevel[i], t);
            aP.TextCentre(cx, iDbY, t, grabbed ? KUiAcc : (live ? KUiFg : KUiDim), iView.U(12), grabbed);
            }
        FmtHz(iEq.iHz[i], t);
        aP.TextCentre(cx, iHzY, t, KUiSub, iView.U(aBig ? 12 : 11));
        }
    }

void CUiEq::DrawFxPills(TUiPainter& aP)
    {
    for (TInt i = 0; i < 3; i++)
        {
        const TRect& b = iFx[i];
        TBool ok = FxOffered(i);
        TBool on = ok && FxOn(i) && iEq.iOn;
        TUint32 bg = !ok ? KUiCard : (on ? KUiAcc : KUiChip);
        TUint32 fg = !ok ? KUiDim : (on ? 0x111111 : KUiFg);
        aP.RRect(b.iTl.iX, b.iTl.iY, b.iBr.iX, b.iBr.iY, b.Height() / 2, bg);
        TPtrC name(KFxName[i]);
        TBuf<32> fit;
        aP.Fit(name, iView.U(13), b.Width() - iView.U(12), on, fit);
        aP.TextCentre((b.iTl.iX + b.iBr.iX) / 2, b.iTl.iY + (b.Height() - iView.U(16)) / 2, fit, fg, iView.U(13), on);
        }
    }

void CUiEq::DrawFxCard(TUiPainter& aP)
    {
    TRect card(iFx[0].iTl, iFx[2].iBr);
    aP.RRect(card.iTl.iX, card.iTl.iY, card.iBr.iX, card.iBr.iY, iView.U(14), KUiCard);
    for (TInt i = 0; i < 3; i++)
        {
        const TRect& r = iFx[i];
        if (i) aP.Rect(r.iTl.iX + iView.U(16), r.iTl.iY, r.iBr.iX - iView.U(16), r.iTl.iY + 1, KUiLine);
        TBool ok = FxOffered(i);
        TInt tx = r.iTl.iX + iView.U(16), tw = iFxSw[i].iTl.iX - tx - iView.U(8);
        TPtrC name(KFxName[i]);
        aP.TextFit(tx, r.iTl.iY + iView.U(9), name, ok ? KUiFg : KUiDim, iView.U(14), tw, EFalse);
        if (!ok)
            {
            aP.TextFit(tx, r.iTl.iY + iView.U(29), KEqNotHere, KUiDim, iView.U(12), tw);
            continue;
            }
        DrawSwitch(aP, iFxSw[i], FxOn(i) && iEq.iOn);
        if (i == 1 && iEq.iWide > 0)
            {
            // stereo width strength
            TInt y = iWideY;
            TBool live = iEq.iOn;
            aP.RRect(iWideX1, y - iView.U(2), iWideX2, y + iView.U(2), iView.U(2), KTrack);
            TInt kx = iWideX1 + (iWideX2 - iWideX1) * iEq.iWide / 100;
            aP.Pill(iWideX1, y - iView.U(2), kx, y + iView.U(2), live ? KUiAcc : KUiDim);
            aP.Circle(kx, y, iView.U(7), live ? KUiFg : KDimKnob);
            }
        else
            {
            TPtrC sub(KFxSub[i]);
            aP.TextFit(tx, r.iTl.iY + iView.U(29), sub, KUiSub, iView.U(12), tw);
            }
        }
    }

void CUiEq::Draw(TUiPainter& aP, const TRect& /*aArea*/)
    {
    iHaveEq = iView.Model().Eq(iEq);
    Layout();
    CFbsBitGc& gc = aP.Gc();
    TInt w = iView.W(), h = iView.H();
    if (iMode == EEqSheet)
        {
        if (iUnderCv)
            {
            if (iUnderDirty) DrawUnder();
            gc.BitBlt(TPoint(0, 0), iUnderCv->Bitmap());
            }
        else aP.Rect(0, 0, w, h, 0x010101);
        TInt x0 = iPanel.iTl.iX, y0 = iPanel.iTl.iY, x1 = iPanel.iBr.iX;
        TInt r = iView.U(18);
        aP.RRect(x0, y0, x1, h, r, KSheetBg);
        aP.Rect(x0, y0 + r, x1, h, KSheetBg);              // square bottom corners
        TInt cx = (x0 + x1) / 2;
        aP.RRect(cx - iView.U(18), y0 + iView.U(8), cx + iView.U(18), y0 + iView.U(12), iView.U(2), 0x4A4A4A);
        aP.Text(x0 + iView.U(20), y0 + iView.U(22), KEqSound, KUiFg, iView.U(17), ETrue);
        DrawSwitch(aP, iSwitch, iEq.iOn);
        DrawChips(aP);
        DrawBands(aP, EFalse);
        DrawFxPills(aP);
        // link to the full screen, with a chevron
        TInt lw = aP.Width(KEqFull, iView.U(14), ETrue);
        TInt lx = cx - (lw + iView.U(14)) / 2, ly = iLink.iTl.iY + (iLink.Height() - iView.U(18)) / 2;
        aP.Text(lx, ly, KEqFull, KUiAcc, iView.U(14), ETrue);
        TInt chx = lx + lw + iView.U(8), chy = ly + iView.U(9);
        TPoint ch[3] = { TPoint(chx, chy - iView.U(5)), TPoint(chx + iView.U(5), chy), TPoint(chx, chy + iView.U(5)) };
        aP.Lines(ch, 3, KUiAcc, Max(1, iView.U(2)));
        }
    else
        {
        aP.Rect(0, 0, w, h, KUiBg);
        aP.Icon(EIcBack, iView.U(30), iView.U(28), iView.U(24), KUiFg);
        aP.Text(iView.U(60), iView.U(17), KEqTitle, KUiFg, iView.U(18), ETrue);
        DrawSwitch(aP, iSwitch, iEq.iOn);
        DrawChips(aP);
        DrawBands(aP, ETrue);
        DrawFxCard(aP);
        aP.RRect(iReset.iTl.iX, iReset.iTl.iY, iReset.iBr.iX, iReset.iBr.iY, iReset.Height() / 2, KUiChip);
        aP.TextCentre((iReset.iTl.iX + iReset.iBr.iX) / 2, iReset.iTl.iY + (iReset.Height() - iView.U(17)) / 2,
                      KEqReset, KUiFg, iView.U(14));
        if (iNoteY >= 0)
            {
            const TDesC* note = NULL;
            if (iEq.iHas >= 0 && !(iEq.iHas & EUiEqBands)) note = &KEqNoBands();
            else if (!iEq.iOn) note = &KEqOff();
            else if (iEq.iHas < 0) note = &KEqWaiting();
            if (note) aP.TextCentre((iFx[0].iTl.iX + iFx[0].iBr.iX) / 2, iNoteY, *note, KUiDim, iView.U(12));
            }
        }
    // pressed look on taps (not on sliders or while scrolling the chips)
    if (iDown && !iDragging && iHit != EHNone && iHit != EHBand && iHit != EHWide && iHit != EHOutside
        && iHit != EHChipRow && iHit != EHHandle)
        iView.Veil(gc, iHitBox);
    }

// ------------------------------------------------------------------ touch
TInt CUiEq::Hit(const TPoint& aPt, TInt& aArg, TRect& aBox)
    {
    aArg = 0;
    aBox = TRect();
    TInt x = aPt.iX, y = aPt.iY;
    if (iMode == EEqSheet && !iPanel.Contains(aPt)) return EHOutside;
    if (iBackBox.Contains(aPt)) { aBox = iBackBox; return EHBack; }
    TRect sw = iSwitch;
    sw.Grow(iView.U(10), iView.U(10));
    if (sw.Contains(aPt)) { aBox = sw; return EHSwitch; }
    if (iChipRow.Contains(aPt))
        {
        // which chip, in the positions the last frame drew (-1: between chips)
        TInt cx = x - iChipRow.iTl.iX + iChipX;
        aArg = -1;
        for (TInt i = 0; i < iChipCount; i++)
            if (cx >= iChipL[i] && cx < iChipR[i])
                {
                aArg = i;
                aBox = TRect(iChipRow.iTl.iX + iChipL[i] - iChipX, iChipRow.iTl.iY,
                             iChipRow.iTl.iX + iChipR[i] - iChipX, iChipRow.iBr.iY);
                aBox.Intersection(iChipRow);
                }
        return EHChipRow;
        }
    if (iMode == EEqSheet && iLink.Contains(aPt)) { aBox = iLink; return EHLink; }
    if (iMode == EEqFull && iReset.Contains(aPt)) { aBox = iReset; return EHReset; }
    TInt colW = (iBandX2 - iBandX1) / KUiEqBands;
    if (colW > 0 && x >= iBandX1 && x < iBandX1 + colW * KUiEqBands
        && y >= iTrackT - iView.U(18) && y < iTrackB + iView.U(18))
        {
        aArg = (x - iBandX1) / colW;
        return EHBand;
        }
    for (TInt i = 0; i < 3; i++)
        {
        if (iMode == EEqFull && i == 1 && iEq.iWide > 0 && FxOffered(1)
            && x >= iWideX1 - iView.U(12) && x < iWideX2 + iView.U(12)
            && y >= iWideY - iView.U(14) && y < iFx[1].iBr.iY)
            return EHWide;
        if (iFx[i].Contains(aPt)) { aArg = i; aBox = iFx[i]; return EHFx; }
        }
    if (iMode == EEqSheet && y < iPanel.iTl.iY + iView.U(52)) return EHHandle;
    return EHNone;
    }

void CUiEq::PointerDown(const TPoint& aPt, TInt64 /*aT*/)
    {
    iDown = ETrue;
    iDownPt = aPt;
    iDragging = EFalse;
    iChipDownX = iChipX;
    iHit = Hit(aPt, iHitArg, iHitBox);
    if (iHit == EHBand)
        {
        if (iEq.iHas >= 0 && !(iEq.iHas & EUiEqBands)) { iView.Toast(KEqNoBands); iHit = EHNone; }
        else { iLastMb = KMinTInt; BandTo(iHitArg, aPt.iY); }
        }
    else if (iHit == EHWide) { iLastMb = KMinTInt; WideTo(aPt.iX); }
    iView.Redraw();
    }

void CUiEq::PointerDrag(const TPoint& aPt, TInt64 /*aT*/)
    {
    if (!iDown) return;
    if (iHit == EHBand) { BandTo(iHitArg, aPt.iY); return; }
    if (iHit == EHWide) { WideTo(aPt.iX); return; }
    if (!iDragging)
        {
        if (Abs(aPt.iX - iDownPt.iX) < iView.U(10) && Abs(aPt.iY - iDownPt.iY) < iView.U(10)) return;
        iDragging = ETrue;
        }
    if (iHit == EHChipRow) iChipX = iChipDownX - (aPt.iX - iDownPt.iX);
    iView.Redraw();
    }

void CUiEq::PointerUp(const TPoint& aPt, TInt64 /*aT*/)
    {
    if (!iDown) return;
    iDown = EFalse;
    MUiModel& m = iView.Model();
    TInt hit = iHit;
    iHit = EHNone;
    if (hit == EHBand || hit == EHWide)
        {
        m.SetEq(EEqCommit, 0, 0);       // saved once the finger lifts
        iView.Redraw();
        return;
        }
    if (iDragging)
        {
        iDragging = EFalse;
        // the sheet: a swipe down closes it (not on the chips, which scroll sideways)
        if (iMode == EEqSheet && hit != EHChipRow && aPt.iY - iDownPt.iY > iView.U(80)
            && Abs(aPt.iX - iDownPt.iX) < iView.U(80))
            Close();
        iView.Redraw();
        return;
        }
    switch (hit)
        {
    case EHOutside: Close(); break;
    case EHBack:
        {
        TUiAction a;
        a.iType = EActBack;
        iView.DoAction(a);
        break;
        }
    case EHSwitch: m.SetEq(EEqSetOn, 0, iEq.iOn ? 0 : 1); break;
    case EHChipRow: if (iHitArg >= 0) m.SetEq(EEqSetPreset, 0, iHitArg); break;
    case EHFx: TapFx(iHitArg); break;
    case EHLink:
        {
        TUiAction a;
        a.iType = EActEq;
        a.iArg = EEqFull;
        iView.DoAction(a);
        break;
        }
    case EHReset: m.SetEq(EEqSetReset, 0, 0); iView.Toast(KEqReset); break;
    default: break;
        }
    iView.Redraw();
    }

// ------------------------------------------------------------------ keypad
TBool CUiEq::Probe(const TPoint& aPt, TUiAction& aAct)
    {
    aAct = TUiAction();
    TInt arg;
    TRect box;
    TInt hit = Hit(aPt, arg, box);
    switch (hit)
        {
    case EHNone:
    case EHOutside:
    case EHHandle:
        return EFalse;
    case EHChipRow:
        if (arg < 0) return EFalse;
        break;
    case EHBand:
        {
        TInt colW = (iBandX2 - iBandX1) / KUiEqBands;
        box = TRect(iBandX1 + colW * arg, iTrackT - iView.U(18), iBandX1 + colW * (arg + 1), iTrackB + iView.U(18));
        break;
        }
    case EHWide:
        box = TRect(iWideX1 - iView.U(12), iWideY - iView.U(14), iWideX2 + iView.U(12), iFx[1].iBr.iY);
        break;
    default:
        break;
        }
    if (box.IsEmpty()) return EFalse;
    aAct.iType = EActNop;
    aAct.iArg = hit * 100 + arg + 1;
    aAct.iBox = box;
    return ETrue;
    }

// the centre key: what the lift of a tap there does (PointerUp)
void CUiEq::KeyActivate(const TUiAction& aAct)
    {
    if (aAct.iType != EActNop) return;
    TInt hit = aAct.iArg / 100, arg = aAct.iArg % 100 - 1;
    MUiModel& m = iView.Model();
    switch (hit)
        {
    case EHBack:
        {
        TUiAction a;
        a.iType = EActBack;
        iView.DoAction(a);
        break;
        }
    case EHSwitch: m.SetEq(EEqSetOn, 0, iEq.iOn ? 0 : 1); break;
    case EHChipRow: if (arg >= 0) m.SetEq(EEqSetPreset, 0, arg); break;
    case EHFx: TapFx(arg); break;
    case EHLink:
        {
        TUiAction a;
        a.iType = EActEq;
        a.iArg = EEqFull;
        iView.DoAction(a);
        break;
        }
    case EHReset: m.SetEq(EEqSetReset, 0, 0); iView.Toast(KEqReset); break;
    default: break;
        }
    iView.Redraw();
    }

TBool CUiEq::KeyAdjustable(const TUiAction& aAct) const
    {
    if (aAct.iType != EActNop) return EFalse;
    TInt hit = aAct.iArg / 100;
    return hit == EHBand || hit == EHWide;
    }

// a grabbed band: up / right more, down / left less; the stereo width the same way
void CUiEq::KeyAdjust(const TUiAction& aAct, TInt aDx, TInt aDy)
    {
    TInt hit = aAct.iArg / 100, arg = aAct.iArg % 100 - 1;
    TInt d = aDx - aDy;
    if (d == 0) return;
    MUiModel& m = iView.Model();
    TUiEq e;
    if (!m.Eq(e)) return;
    if (hit == EHBand)
        {
        if (e.iHas >= 0 && !(e.iHas & EUiEqBands)) { iView.Toast(KEqNoBands); return; }
        if (arg < 0 || arg >= KUiEqBands) return;
        TInt step = Max(50, (e.iMaxMb - e.iMinMb) / 24);
        TInt mb = Max(e.iMinMb, Min(e.iMaxMb, e.iLevel[arg] + d * step));
        m.SetEq(EEqSetBand, arg, mb);           // plays at once; the model redraws us
        }
    else if (hit == EHWide)
        m.SetEq(EEqSetWide, 1, Max(5, Min(100, e.iWide + d * 5)));
    iView.Redraw();
    }

void CUiEq::KeyAdjustDone(const TUiAction& /*aAct*/)
    {
    iView.Model().SetEq(EEqCommit, 0, 0);       // saved, as when the finger lifts
    iView.Redraw();
    }

// the preset chips scroll sideways
TBool CUiEq::KeyScroll(const TPoint& aAt, TInt aDx, TInt /*aDy*/)
    {
    if (aDx == 0 || !iChipRow.Contains(aAt)) return EFalse;
    TInt before = iChipX;
    iChipX = Max(0, iChipX + aDx * iView.U(96));     // the next frame clamps the far end
    if (iChipX == before) return EFalse;
    iView.Redraw();
    return ETrue;
    }

void CUiEq::BandTo(TInt aBand, TInt aY)
    {
    TInt mb = LevelAt(aY);
    if (mb == iLastMb) return;
    iLastMb = mb;
    iView.Model().SetEq(EEqSetBand, aBand, mb);     // plays at once; the model redraws us
    }

void CUiEq::WideTo(TInt aX)
    {
    if (iWideX2 <= iWideX1) return;
    TInt v = (aX - iWideX1) * 100 / (iWideX2 - iWideX1);
    v = Max(5, Min(100, v));
    if (v == iLastMb) return;
    iLastMb = v;
    iView.Model().SetEq(EEqSetWide, 1, v);
    }

void CUiEq::TapFx(TInt aFx)
    {
    TPtrC name(KFxName[aFx]);
    if (!FxOffered(aFx))
        {
        TBuf<64> t;
        t.Format(_L("%S isn't on this phone"), &name);
        iView.Toast(t);
        return;
        }
    TBool on = !(FxOn(aFx) && iEq.iOn);
    MUiModel& m = iView.Model();
    if (aFx == 0) m.SetEq(EEqSetBass, 0, on);
    else if (aFx == 2) m.SetEq(EEqSetLoud, 0, on);
    else
        {
        if (!on && iEq.iWide > 0) iWideMem = iEq.iWide;
        if (on && iEq.iWide > 0) m.SetEq(EEqSetOn, 0, 1);   // it was on under the master switch
        else m.SetEq(EEqSetWide, 0, on ? iWideMem : 0);
        }
    }

void CUiEq::Close()
    {
    TUiAction a;
    a.iType = EActEq;
    a.iArg = EEqClosed;
    iView.DoAction(a);
    }
