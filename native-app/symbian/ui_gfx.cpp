// ui_gfx: see ui_gfx.h
#include <coemain.h>
#include <w32std.h>
#include <utf.h>
#include "ui_gfx.h"
#include "../core/aa.h"

using yt::AaPath;
static inline TInt Fx(TInt aPx) { return aPx * yt::kAaOne; }                    // pixel edge
static inline TInt Fc(TInt aPx) { return aPx * yt::kAaOne + yt::kAaOne / 2; }   // pixel centre

// ------------------------------------------------------------------ canvas gc states
static TUiGcState* gUiGcStates = NULL;

static TUiGcState* UiGcFind(const CFbsBitGc* aGc)
    {
    for (TUiGcState* s = gUiGcStates; s; s = s->iNext)
        if (s->iGc == aGc) return s;
    return NULL;
    }

void UiGcReset(CFbsBitGc& aGc)
    {
    aGc.Reset();
    TUiGcState* s = UiGcFind(&aGc);
    if (s) { s->iOrigin = TPoint(0, 0); s->iClipOn = EFalse; }
    }

void UiGcSetOrigin(CFbsBitGc& aGc, const TPoint& aOrigin)
    {
    aGc.SetOrigin(aOrigin);
    TUiGcState* s = UiGcFind(&aGc);
    if (s) s->iOrigin = aOrigin;
    }

void UiGcSetClip(CFbsBitGc& aGc, const TRect& aRect)
    {
    aGc.SetClippingRect(aRect);           // the gc moves it by the current origin
    TUiGcState* s = UiGcFind(&aGc);
    if (s)
        {
        s->iClip = aRect;
        s->iClip.Move(s->iOrigin);
        s->iClipOn = ETrue;
        }
    }

void UiGcNoClip(CFbsBitGc& aGc)
    {
    aGc.CancelClippingRect();
    TUiGcState* s = UiGcFind(&aGc);
    if (s) s->iClipOn = EFalse;
    }

static yt::AaImage UiBmpImage(CFbsBitmap& aBmp)     // call with the heap locked
    {
    yt::AaImage im;
    im.px = NULL; im.w = im.h = im.stride = 0;
    if (aBmp.DisplayMode() != EColor16MU) return im;
    TSize s = aBmp.SizeInPixels();
    im.px = (yt::aa_u32*)aBmp.DataAddress();
    im.w = s.iWidth;
    im.h = s.iHeight;
    im.stride = CFbsBitmap::ScanLineLength(s.iWidth, EColor16MU) / 4;
    return im;
    }

TUint32 UiBlend(TUint32 c1, TUint32 c2, TInt a)
    {
    TUint32 out = 0;
    for (TInt sh = 16; sh >= 0; sh -= 8)
        {
        TInt x = (c1 >> sh) & 255;
        TInt y = (c2 >> sh) & 255;
        TInt v = x + ((y - x) * a + (y >= x ? 500 : -500)) / 1000;
        if (v < 0) v = 0;
        if (v > 255) v = 255;
        out |= ((TUint32)v) << sh;
        }
    return out;
    }

TUint32 UiScale(TUint32 c, TInt f)
    {
    TUint32 out = 0;
    for (TInt sh = 16; sh >= 0; sh -= 8)
        {
        TInt v = (TInt)((c >> sh) & 255) * f / 1000;
        if (v > 255) v = 255;
        out |= ((TUint32)v) << sh;
        }
    return out;
    }

// ------------------------------------------------------------------ fonts
CUiFonts* CUiFonts::NewL(CFbsBitmapDevice* aDevice)
    {
    CUiFonts* self = new (ELeave) CUiFonts;
    self->iDev = aDevice;
    self->iBase = CCoeEnv::Static()->NormalFont()->FontSpecInTwips();
    self->iBase.iFontStyle.SetBitmapType(EAntiAliasedGlyphBitmap);
    return self;
    }

CUiFonts::~CUiFonts()
    {
    for (TInt i = 0; i < iCount; i++)
        iDev->ReleaseFont(iFont[i]);
    }

CFont* CUiFonts::Font(TInt aPx, TBool aBold)
    {
    aBold = aBold ? 1 : 0;
    for (TInt i = 0; i < iCount; i++)
        if (iPx[i] == aPx && iBold[i] == aBold)
            return iFont[i];
    TFontSpec spec = iBase;
    spec.iHeight = aPx;
    spec.iFontStyle.SetStrokeWeight(aBold ? EStrokeWeightBold : EStrokeWeightNormal);
    CFont* f = NULL;
    if (iDev->GetNearestFontToDesignHeightInPixels(f, spec) != KErrNone || !f)
        return const_cast<CFont*>(CCoeEnv::Static()->NormalFont());   // never released (not in the table)
    if (iCount == KMax)
        {
        // table full: drop the oldest
        iDev->ReleaseFont(iFont[0]);
        for (TInt k = 1; k < KMax; k++)
            { iPx[k - 1] = iPx[k]; iBold[k - 1] = iBold[k]; iFont[k - 1] = iFont[k]; }
        iCount--;
        }
    iPx[iCount] = aPx;
    iBold[iCount] = aBold;
    iFont[iCount] = f;
    iCount++;
    return f;
    }

// ------------------------------------------------------------------ painter
TInt gUiUnitBase = 360;
TInt gUiScalePct = 100;

TUiPainter::TUiPainter(CFbsBitGc& aGc, CUiFonts& aFonts, TInt aW)
    : iGc(aGc), iFonts(aFonts), iW(aW), iBatch(NULL)
    {
    iState = UiGcFind(&aGc);
    }

TBool TUiPainter::Smooth() const
    {
    return iState && iState->iBmp && iState->iBmp->DisplayMode() == EColor16MU;
    }

TBool TUiPainter::Fill(AaPath& aPath, TUint32 aCol, TInt aAlpha)
    {
    if (!Smooth() || !aPath.ok()) return EFalse;
    if (!aPath.edges()) return ETrue;
    if (iBatch) { iBatch->append(aPath); return ETrue; }
    CFbsBitmap& bmp = *iState->iBmp;
    bmp.LockHeap();
    yt::AaImage im = UiBmpImage(bmp);
    if (im.px)
        {
        yt::AaClip c;
        if (iState->iClipOn)
            { c.x1 = iState->iClip.iTl.iX; c.y1 = iState->iClip.iTl.iY; c.x2 = iState->iClip.iBr.iX; c.y2 = iState->iClip.iBr.iY; }
        else
            { c.x1 = 0; c.y1 = 0; c.x2 = im.w; c.y2 = im.h; }
        yt::aaFill(aPath, im, aCol & 0xFFFFFF, aAlpha, c, iState->iOrigin.iX, iState->iOrigin.iY);
        }
    bmp.UnlockHeap();
    return im.px != NULL;
    }

void TUiPainter::EndShape(TUint32 aCol)
    {
    if (!iBatch) return;
    AaPath* b = iBatch;
    iBatch = NULL;
    Fill(*b, aCol);
    }

void TUiPainter::Rect(TInt x1, TInt y1, TInt x2, TInt y2, TUint32 aCol)
    {
    if (x2 <= x1 || y2 <= y1) return;
    iGc.SetPenStyle(CGraphicsContext::ENullPen);
    iGc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    iGc.SetBrushColor(UiRgb(aCol));
    iGc.DrawRect(TRect(x1, y1, x2, y2));
    }

// the four round corners of a box as quarter discs (straight parts are left
// to the gc's fast rectangles, which have no stair steps)
static void AddCorners(AaPath& aPath, TInt x1, TInt y1, TInt x2, TInt y2, TInt r)
    {
    TInt R = Fx(r);
    TInt cx[4] = { Fx(x1 + r), Fx(x2 - r), Fx(x2 - r), Fx(x1 + r) };
    TInt cy[4] = { Fx(y1 + r), Fx(y1 + r), Fx(y2 - r), Fx(y2 - r) };
    TInt step = r < 3 ? 16 : (r < 10 ? 8 : (r < 40 ? 4 : 2));
    for (TInt k = 0; k < 4; k++)
        {
        TInt q = (k + 2) & 3;          // top-left starts at the left (quarter 2)
        aPath.moveTo(cx[k], cy[k]);
        for (TInt a = q * 64; a <= q * 64 + 64; a += step)
            aPath.lineTo(cx[k] + (TInt)(((TInt64)R * yt::aaCos(a) + 32768) >> 16),
                         cy[k] + (TInt)(((TInt64)R * yt::aaSin(a) + 32768) >> 16));
        aPath.close(1);
        }
    }

void TUiPainter::RRect(TInt x1, TInt y1, TInt x2, TInt y2, TInt r, TUint32 aCol)
    {
    if (x2 <= x1 || y2 <= y1) return;
    TInt m = Min((x2 - x1) / 2, (y2 - y1) / 2);
    if (r > m) r = m;
    if (r < 1) { Rect(x1, y1, x2, y2, aCol); return; }
    if (Smooth())
        {
        Rect(x1 + r, y1, x2 - r, y2, aCol);
        Rect(x1, y1 + r, x1 + r, y2 - r, aCol);
        Rect(x2 - r, y1 + r, x2, y2 - r, aCol);
        AaPath path;
        AddCorners(path, x1, y1, x2, y2, r);
        if (Fill(path, aCol)) return;
        }
    iGc.SetPenStyle(CGraphicsContext::ESolidPen);
    iGc.SetPenSize(TSize(1, 1));
    iGc.SetPenColor(UiRgb(aCol));
    iGc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    iGc.SetBrushColor(UiRgb(aCol));
    iGc.DrawRoundRect(TRect(x1, y1, x2, y2), TSize(r, r));
    }

void TUiPainter::RFrame(TInt x1, TInt y1, TInt x2, TInt y2, TInt r, TUint32 aCol, TInt aW)
    {
    if (x2 <= x1 || y2 <= y1) return;
    if (aW < 1) aW = 1;
    TInt m = Min((x2 - x1) / 2, (y2 - y1) / 2);
    if (r > m) r = m;
    if (Smooth())
        {
        AaPath path;
        path.addRoundRect(Fx(x1), Fx(y1), Fx(x2), Fx(y2), Fx(r));
        if (x2 - x1 > 2 * aW && y2 - y1 > 2 * aW)
            path.addRoundRect(Fx(x1 + aW), Fx(y1 + aW), Fx(x2 - aW), Fx(y2 - aW), Fx(Max(0, r - aW)), ETrue);
        if (Fill(path, aCol)) return;
        }
    iGc.SetPenStyle(CGraphicsContext::ESolidPen);
    iGc.SetPenSize(TSize(1, 1));
    iGc.SetPenColor(UiRgb(aCol));
    iGc.SetBrushStyle(CGraphicsContext::ENullBrush);
    for (TInt k = 0; k < aW; k++)
        {
        TRect b(x1 + k, y1 + k, x2 - k, y2 - k);
        if (r - k > 1) iGc.DrawRoundRect(b, TSize(r - k, r - k));
        else iGc.DrawRect(b);
        }
    }

void TUiPainter::Wash(TInt x1, TInt y1, TInt x2, TInt y2, TInt r, TUint32 aCol, TInt aAlpha)
    {
    if (x2 <= x1 || y2 <= y1 || aAlpha <= 0) return;
    TInt m = Min((x2 - x1) / 2, (y2 - y1) / 2);
    if (r > m) r = m;
    if (r < 0) r = 0;
    AaPath path;
    if (r) path.addRoundRect(Fx(x1), Fx(y1), Fx(x2), Fx(y2), Fx(r));
    else path.addRect(Fx(x1), Fx(y1), Fx(x2), Fx(y2));
    if (Fill(path, aCol, aAlpha)) return;
    // no smooth target: a plain blend is not possible with the gc, so a solid
    // fill at the blended colour over black is the closest
    Rect(x1, y1, x2, y2, UiBlend(0, aCol, aAlpha * 1000 / 255));
    }

void TUiPainter::ImageRound(const CFbsBitmap* aBmp, TInt x, TInt y, TInt r)
    {
    if (!aBmp) return;
    if (r >= 1 && Smooth() && aBmp->DisplayMode() == EColor16MU)
        {
        CFbsBitmap& dst = *iState->iBmp;
        // one heap lock covers both bitmaps (as in RetroGallery's scaler)
        dst.LockHeap();
        yt::AaImage d = UiBmpImage(dst);
        yt::AaImage s = UiBmpImage(*const_cast<CFbsBitmap*>(aBmp));
        TBool done = EFalse;
        if (d.px && s.px)
            {
            yt::AaClip c;
            if (iState->iClipOn)
                { c.x1 = iState->iClip.iTl.iX; c.y1 = iState->iClip.iTl.iY; c.x2 = iState->iClip.iBr.iX; c.y2 = iState->iClip.iBr.iY; }
            else
                { c.x1 = 0; c.y1 = 0; c.x2 = d.w; c.y2 = d.h; }
            done = yt::aaBlitRound(s, d, x + iState->iOrigin.iX, y + iState->iOrigin.iY, r, c);
            }
        dst.UnlockHeap();
        if (done) return;
        }
    iGc.BitBlt(TPoint(x, y), aBmp);
    }

void TUiPainter::Frame(TInt x1, TInt y1, TInt x2, TInt y2, TUint32 aCol)
    {
    iGc.SetPenStyle(CGraphicsContext::ESolidPen);
    iGc.SetPenSize(TSize(1, 1));
    iGc.SetPenColor(UiRgb(aCol));
    iGc.SetBrushStyle(CGraphicsContext::ENullBrush);
    iGc.DrawRect(TRect(x1, y1, x2, y2));
    }

void TUiPainter::Circle(TInt cx, TInt cy, TInt r, TUint32 aCol)
    {
    if (r < 1) r = 1;
    if (Smooth())
        {
        // same box as the gc's ellipse: 2r+1 pixels across, centred on the pixel
        AaPath path;
        path.addCircle(Fc(cx), Fc(cy), Fx(r) + yt::kAaOne / 2);
        if (Fill(path, aCol)) return;
        }
    iGc.SetPenStyle(CGraphicsContext::ESolidPen);
    iGc.SetPenSize(TSize(1, 1));
    iGc.SetPenColor(UiRgb(aCol));
    iGc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    iGc.SetBrushColor(UiRgb(aCol));
    iGc.DrawEllipse(TRect(cx - r, cy - r, cx + r + 1, cy + r + 1));
    }

void TUiPainter::Ring(TInt cx, TInt cy, TInt r, TUint32 aCol, TInt aW)
    {
    if (aW < 1) aW = 1;
    if (Smooth())
        {
        // the gc's pen sits across the circle's edge: half in, half out
        AaPath path;
        path.addRing(Fc(cx), Fc(cy), Fx(r) + yt::kAaOne / 2 + Fx(aW) / 2, Fx(aW));
        if (Fill(path, aCol)) return;
        }
    iGc.SetPenStyle(CGraphicsContext::ESolidPen);
    iGc.SetPenSize(TSize(aW, aW));
    iGc.SetPenColor(UiRgb(aCol));
    iGc.SetBrushStyle(CGraphicsContext::ENullBrush);
    iGc.DrawEllipse(TRect(cx - r, cy - r, cx + r + 1, cy + r + 1));
    iGc.SetPenSize(TSize(1, 1));
    }

void TUiPainter::Poly(const TPoint* aPts, TInt aN, TUint32 aCol)
    {
    if (aN < 3) return;
    if (Smooth() && aN <= 16)
        {
        AaPath path;
        path.moveTo(Fc(aPts[0].iX), Fc(aPts[0].iY));
        for (TInt i = 1; i < aN; i++) path.lineTo(Fc(aPts[i].iX), Fc(aPts[i].iY));
        path.close(0);
        if (Fill(path, aCol)) return;
        }
    iGc.SetPenStyle(CGraphicsContext::ESolidPen);
    iGc.SetPenSize(TSize(1, 1));
    iGc.SetPenColor(UiRgb(aCol));
    iGc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    iGc.SetBrushColor(UiRgb(aCol));
    iGc.DrawPolygon(aPts, aN, CGraphicsContext::EWinding);
    }

void TUiPainter::Lines(const TPoint* aPts, TInt aN, TUint32 aCol, TInt aW)
    {
    if (aN < 1) return;
    if (Smooth() && aN <= 16)
        {
        TInt xy[32];
        for (TInt i = 0; i < aN; i++) { xy[2 * i] = Fc(aPts[i].iX); xy[2 * i + 1] = Fc(aPts[i].iY); }
        AaPath path;
        path.addStroke(xy, aN, Fx(Max(1, aW)));
        if (Fill(path, aCol)) return;
        }
    iGc.SetPenStyle(CGraphicsContext::ESolidPen);
    iGc.SetPenSize(TSize(aW, aW));
    iGc.SetPenColor(UiRgb(aCol));
    iGc.SetBrushStyle(CGraphicsContext::ENullBrush);
    iGc.DrawPolyLine(aPts, aN);
    iGc.SetPenSize(TSize(1, 1));
    }

TInt TUiPainter::Width(const TDesC& aText, TInt aSize, TBool aBold)
    {
    return iFonts.Font(aSize, aBold)->TextWidthInPixels(aText);
    }

void TUiPainter::Text(TInt x, TInt y, const TDesC& aText, TUint32 aCol, TInt aSize, TBool aBold)
    {
    if (aText.Length() == 0) return;
    CFont* f = iFonts.Font(aSize, aBold);
    iGc.UseFont(f);
    iGc.SetPenStyle(CGraphicsContext::ESolidPen);
    iGc.SetPenColor(UiRgb(aCol));
    iGc.SetBrushStyle(CGraphicsContext::ENullBrush);
    // the python painter puts the baseline at y + 0.82*size
    iGc.DrawText(aText, TPoint(x, y + (aSize * 82) / 100));
    iGc.DiscardFont();
    }

void TUiPainter::Fit(const TDesC& aText, TInt aSize, TInt aMaxW, TBool aBold, TDes& aOut)
    {
    aOut.Zero();
    if (aMaxW <= 0) return;
    CFont* f = iFonts.Font(aSize, aBold);
    TPtrC t = aText.Left(aOut.MaxLength());
    if (f->TextWidthInPixels(t) <= aMaxW && t.Length() == aText.Length())
        { aOut.Copy(t); return; }
    _LIT(KDots, "..");
    TInt n = f->TextCount(t, aMaxW - f->TextWidthInPixels(KDots));
    if (n > aOut.MaxLength() - 2) n = aOut.MaxLength() - 2;
    if (n < 0) n = 0;
    aOut.Copy(t.Left(n));
    aOut.TrimRight();
    aOut.Append(KDots);
    }

void TUiPainter::TextFit(TInt x, TInt y, const TDesC& aText, TUint32 aCol, TInt aSize, TInt aMaxW, TBool aBold)
    {
    TBuf<160> b;
    Fit(aText, aSize, aMaxW, aBold, b);
    Text(x, y, b, aCol, aSize, aBold);
    }

void TUiPainter::TextCentre(TInt cx, TInt y, const TDesC& aText, TUint32 aCol, TInt aSize, TBool aBold)
    {
    Text(cx - Width(aText, aSize, aBold) / 2, y, aText, aCol, aSize, aBold);
    }

TInt TUiPainter::Wrap(const TDesC& aText, TInt x, TInt y, TInt aMaxW, TInt aSize, TUint32 aCol,
                      TInt aMaxLines, TBool aBold, TInt aStep, TBool aDraw)
    {
    CFont* f = iFonts.Font(aSize, aBold);
    if (aStep <= 0) aStep = aSize * 135 / 100;
    TInt n = 0;
    TInt pos = 0;
    TInt len = aText.Length();
    while (pos < len && n < aMaxLines)
        {
        while (pos < len && aText[pos] == ' ') pos++;
        if (pos >= len) break;
        TPtrC rest = aText.Mid(pos);
        TInt fit = f->TextCount(rest, aMaxW);
        if (fit <= 0) fit = 1;
        TInt take = fit;
        if (fit < rest.Length())
            {
            // break at the last space that fits
            TInt sp = fit;
            while (sp > 0 && rest[sp] != ' ') sp--;
            if (sp > 0) take = sp;
            }
        TPtrC line = rest.Left(take);
        if (aDraw)
            {
            if (n == aMaxLines - 1 && pos + take < len)
                TextFit(x, y, rest, aCol, aSize, aMaxW, aBold);
            else
                Text(x, y, line, aCol, aSize, aBold);
            }
        pos += take;
        y += aStep;
        n++;
        }
    return n;
    }

// ------------------------------------------------------------------ icons
// Icon shapes in 1/1000 of the half size h, as in pys60/ui.py icon(). On a
// smooth canvas the points keep their sub-pixel positions (1/256 px), so
// small icons keep their true shape instead of snapping to whole pixels.
void TUiPainter::IconPoly(const TInt* aPm, TInt aN, TInt cx, TInt cy, TInt h, TUint32 aCol, TInt aDir)
    {
    if (aN > 12) aN = 12;
    if (Smooth() && aN >= 3)
        {
        AaPath path;
        for (TInt i = 0; i < aN; i++)
            {
            TInt x = Fc(cx) + (TInt)((TInt64)aPm[2 * i] * h * yt::kAaOne / 1000);
            TInt y = Fc(cy) + aDir * (TInt)((TInt64)aPm[2 * i + 1] * h * yt::kAaOne / 1000);
            if (i == 0) path.moveTo(x, y); else path.lineTo(x, y);
            }
        path.close(0);
        if (Fill(path, aCol)) return;
        }
    TPoint pts[12];
    for (TInt i = 0; i < aN; i++)
        pts[i] = TPoint(cx + aPm[2 * i] * h / 1000, cy + aDir * aPm[2 * i + 1] * h / 1000);
    Poly(pts, aN, aCol);
    }

void TUiPainter::IconLines(const TInt* aPm, TInt aN, TInt cx, TInt cy, TInt h, TUint32 aCol, TInt aW, TInt aDir)
    {
    if (aN > 12) aN = 12;
    if (Smooth() && aN >= 1)
        {
        TInt xy[24];
        for (TInt i = 0; i < aN; i++)
            {
            xy[2 * i] = Fc(cx) + (TInt)((TInt64)aPm[2 * i] * h * yt::kAaOne / 1000);
            xy[2 * i + 1] = Fc(cy) + aDir * (TInt)((TInt64)aPm[2 * i + 1] * h * yt::kAaOne / 1000);
            }
        AaPath path;
        path.addStroke(xy, aN, Fx(Max(1, aW)));
        if (Fill(path, aCol)) return;
        }
    TPoint pts[12];
    for (TInt i = 0; i < aN; i++)
        pts[i] = TPoint(cx + aPm[2 * i] * h / 1000, cy + aDir * aPm[2 * i + 1] * h / 1000);
    Lines(pts, aN, aCol, aW);
    }

void TUiPainter::IconRect(TInt x1, TInt y1, TInt x2, TInt y2, TInt cx, TInt cy, TInt h, TUint32 aCol)
    {
    Rect(cx + x1 * h / 1000, cy + y1 * h / 1000, cx + x2 * h / 1000, cy + y2 * h / 1000, aCol);
    }

void TUiPainter::Icon(TInt aIcon, TInt cx, TInt cy, TInt s, TUint32 aCol)
    {
    if (Smooth() && !iBatch && aIcon != EIcLogo)
        {
        // one smooth fill for the whole icon (its parts overlap)
        AaPath batch;
        iBatch = &batch;
        IconParts(aIcon, cx, cy, s, aCol);
        iBatch = NULL;
        if (Fill(batch, aCol)) return;
        }
    IconParts(aIcon, cx, cy, s, aCol);
    }

void TUiPainter::IconParts(TInt aIcon, TInt cx, TInt cy, TInt s, TUint32 aCol)
    {
    TInt h = s / 2;
    if (h < 1) h = 1;
    TInt w9 = Max(2, s / 9), w10 = Max(2, s / 10), w11 = Max(2, s / 11), w12 = Max(2, s / 12);
    switch (aIcon)
        {
    case EIcPlay:
        { static const TInt p[] = {-600, -800, 850, 0, -600, 800}; IconPoly(p, 3, cx, cy, h, aCol, 1); break; }
    case EIcPause:
        {
        TInt bw = s * 22 / 100;
        RRect(cx - h * 65 / 100, cy - h * 8 / 10, cx - h * 65 / 100 + bw, cy + h * 8 / 10, bw / 3, aCol);
        RRect(cx + h * 65 / 100 - bw, cy - h * 8 / 10, cx + h * 65 / 100, cy + h * 8 / 10, bw / 3, aCol);
        break;
        }
    case EIcNext:
    case EIcPrev:
        {
        TInt d = aIcon == EIcNext ? 1 : -1;
        TPoint t[3] = { TPoint(cx - d * h * 75 / 100, cy - h * 7 / 10), TPoint(cx + d * h * 4 / 10, cy),
                        TPoint(cx - d * h * 75 / 100, cy + h * 7 / 10) };
        Poly(t, 3, aCol);
        TInt bx = cx + d * h * 45 / 100;
        TInt bx2 = bx + d * s * 16 / 100;
        Rect(Min(bx, bx2), cy - h * 7 / 10, Max(bx, bx2), cy + h * 7 / 10, aCol);
        break;
        }
    case EIcSearch:
        {
        TInt r = s * 3 / 10;
        Ring(cx - s * 8 / 100, cy - s * 8 / 100, r, aCol, w10);
        TPoint l[2] = { TPoint(cx + r * 55 / 100, cy + r * 55 / 100), TPoint(cx + h * 9 / 10, cy + h * 9 / 10) };
        Lines(l, 2, aCol, Max(2, s / 8));
        break;
        }
    case EIcBack:
        {
        static const TInt a[] = {700, 0, -700, 0};
        static const TInt b[] = {-50, -650, -700, 0, -50, 650};
        IconLines(a, 2, cx, cy, h, aCol, w9, 1);
        IconLines(b, 3, cx, cy, h, aCol, w9, 1);
        break;
        }
    case EIcDown:
        { static const TInt a[] = {-700, -300, 0, 350, 700, -300}; IconLines(a, 3, cx, cy, h, aCol, w9, 1); break; }
    case EIcGear:
        Ring(cx, cy, h * 62 / 100, aCol, Max(2, s / 8));
        Circle(cx, cy, h * 2 / 10, aCol);
        Circle(cx, cy - h * 82 / 100, Max(1, h * 16 / 100), aCol);
        Circle(cx, cy + h * 82 / 100, Max(1, h * 16 / 100), aCol);
        Circle(cx - h * 82 / 100, cy, Max(1, h * 16 / 100), aCol);
        Circle(cx + h * 82 / 100, cy, Max(1, h * 16 / 100), aCol);
        break;
    case EIcPerson:
        Circle(cx, cy - h * 35 / 100, h * 38 / 100, aCol);
        RRect(cx - h * 75 / 100, cy + h * 15 / 100, cx + h * 75 / 100, cy + h * 9 / 10, h * 35 / 100, aCol);
        break;
    case EIcMore:
        for (TInt k = -1; k <= 1; k++)
            Circle(cx, cy + k * s * 3 / 10, Max(2, s * 8 / 100), aCol);
        break;
    case EIcHomeO:
        {
        static const TInt a[] = {-800, -100, 0, -800, 800, -100, 800, 800, 250, 800, 250, 250,
                                 -250, 250, -250, 800, -800, 800, -800, -100};
        IconLines(a, 10, cx, cy, h, aCol, w11, 1);
        break;
        }
    case EIcExploreO:
        {
        Ring(cx, cy, h * 82 / 100, aCol, w11);
        static const TInt a[] = {320, -320, 120, 120, -320, 320, -120, -120, 320, -320};
        IconLines(a, 5, cx, cy, h, aCol, w11, 1);
        break;
        }
    case EIcLibraryO:
        {
        static const TInt a[] = {-700, -800, -700, 800};
        static const TInt b[] = {-200, -800, -200, 800};
        static const TInt c[] = {250, -800, 800, 800};
        IconLines(a, 2, cx, cy, h, aCol, w11, 1);
        IconLines(b, 2, cx, cy, h, aCol, w11, 1);
        IconLines(c, 2, cx, cy, h, aCol, w11, 1);
        break;
        }
    case EIcLibrary:
        {
        for (TInt k = 0; k < 3; k++)
            {
            TInt x = -750 + k * 420;
            IconRect(x, -800 + (k == 2 ? 150 : 0), x + 260, 800, cx, cy, h, aCol);
            }
        static const TInt p[] = {350, -650, 600, -720, 950, 720, 700, 800};
        IconPoly(p, 4, cx, cy, h, aCol, 1);
        break;
        }
    case EIcHeart:
    case EIcHeartOn:
        {
        TInt r = s * 24 / 100;
        if (aIcon == EIcHeartOn)
            {
            Circle(cx - r * 9 / 10, cy - r * 4 / 10, r, aCol);
            Circle(cx + r * 9 / 10, cy - r * 4 / 10, r, aCol);
            TPoint t[3] = { TPoint(cx - r * 185 / 100, cy - r * 15 / 100), TPoint(cx + r * 185 / 100, cy - r * 15 / 100),
                            TPoint(cx, cy + r * 2) };
            Poly(t, 3, aCol);
            }
        else
            {
            static const TInt a[] = {0, -430, -170, -640, -420, -730, -680, -640, -830, -400, -810, -110, -620, 170, 0, 800,
                                     620, 170, 810, -110, 830, -400, 680, -640, 420, -730, 170, -640, 0, -430};
            IconLines(a, 15, cx, cy, h, aCol, w11, 1);
            }
        break;
        }
    case EIcQueue:
        {
        for (TInt k = 0; k < 3; k++)
            {
            TInt y = cy - h * 6 / 10 + k * h * 55 / 100;
            Pill(cx - h * 8 / 10, y, cx + h * 3 / 10, y + Max(2, s * 9 / 100), aCol);
            }
        static const TInt p[] = {450, 50, 950, 400, 450, 750};
        IconPoly(p, 3, cx, cy, h, aCol, 1);
        break;
        }
    case EIcShuffle:
        {
        static const TInt a[] = {-800, -500, -300, -500, 300, 500, 700, 500};
        static const TInt b[] = {-800, 500, -300, 500, 300, -500, 700, -500};
        static const TInt p1[] = {600, -800, 950, -500, 600, -200};
        static const TInt p2[] = {600, 200, 950, 500, 600, 800};
        IconLines(a, 4, cx, cy, h, aCol, w10, 1);
        IconLines(b, 4, cx, cy, h, aCol, w10, 1);
        IconPoly(p1, 3, cx, cy, h, aCol, 1);
        IconPoly(p2, 3, cx, cy, h, aCol, 1);
        break;
        }
    case EIcPlus:
    case EIcMinus:
        {
        TInt w = Max(2, s * 12 / 100);
        Pill(cx - h * 75 / 100, cy - w / 2, cx + h * 75 / 100, cy + w - w / 2, aCol);
        if (aIcon == EIcPlus)
            Pill(cx - w / 2, cy - h * 75 / 100, cx + w - w / 2, cy + h * 75 / 100, aCol);
        break;
        }
    case EIcRepeat:
    case EIcRepeat1:
        {
        static const TInt a[] = {-750, 100, -750, -450, 600, -450};
        static const TInt p1[] = {450, -750, 850, -450, 450, -150};
        static const TInt b[] = {750, -100, 750, 450, -600, 450};
        static const TInt p2[] = {-450, 150, -850, 450, -450, 750};
        IconLines(a, 3, cx, cy, h, aCol, w11, 1);
        IconPoly(p1, 3, cx, cy, h, aCol, 1);
        IconLines(b, 3, cx, cy, h, aCol, w11, 1);
        IconPoly(p2, 3, cx, cy, h, aCol, 1);
        if (aIcon == EIcRepeat1)
            IconRect(-60, -300, 100, 300, cx, cy, h, aCol);
        break;
        }
    case EIcThumbUp:
    case EIcThumbUpOn:
    case EIcThumbDown:
        {
        TInt d = aIcon == EIcThumbDown ? -1 : 1;
        static const TInt hand[] = {-450, -50, -100, -850, 50, -850, 120, -700, 0, -220,
                                    700, -220, 850, -50, 650, 750, 500, 850, -450, 850, -450, -50};
        static const TInt cuff[] = {-850, -50, -550, -50, -550, 850, -850, 850, -850, -50};
        if (aIcon == EIcThumbUpOn)
            {
            IconPoly(hand, 10, cx, cy, h, aCol, d);
            IconPoly(cuff, 4, cx, cy, h, aCol, d);
            }
        else
            {
            IconLines(hand, 11, cx, cy, h, aCol, w12, d);
            IconLines(cuff, 5, cx, cy, h, aCol, w12, d);
            }
        break;
        }
    case EIcClose:
        {
        static const TInt a[] = {-600, -600, 600, 600};
        static const TInt b[] = {600, -600, -600, 600};
        IconLines(a, 2, cx, cy, h, aCol, w9, 1);
        IconLines(b, 2, cx, cy, h, aCol, w9, 1);
        break;
        }
    case EIcLogo:
        Circle(cx, cy, h, KUiAcc);
        Circle(cx, cy, h * 3 / 10, KUiBg);
        break;
    case EIcNote:
        {
        Circle(cx - h * 3 / 10, cy + h * 45 / 100, h * 32 / 100, aCol);
        IconRect(-20, -800, 140, 450, cx, cy, h, aCol);
        static const TInt p[] = {140, -800, 700, -450, 140, -300};
        IconPoly(p, 3, cx, cy, h, aCol, 1);
        break;
        }
    case EIcDl:
        {
        static const TInt a[] = {0, -800, 0, 360};
        static const TInt b[] = {-440, -40, 0, 400, 440, -40};
        static const TInt c[] = {-560, 680, 560, 680};
        IconLines(a, 2, cx, cy, h, aCol, Max(1, s / 9), 1);
        IconLines(b, 3, cx, cy, h, aCol, Max(1, s / 9), 1);
        IconLines(c, 2, cx, cy, h, aCol, Max(1, s / 9), 1);
        break;
        }
    case EIcRadio:
        // a dot inside two rings (a broadcast)
        Circle(cx, cy, Max(2, h * 22 / 100), aCol);
        Ring(cx, cy, h * 56 / 100, aCol, w12);
        Ring(cx, cy, h * 92 / 100, aCol, w12);
        break;
    case EIcClock:
        {
        Ring(cx, cy, h * 85 / 100, aCol, w11);
        static const TInt a[] = {0, -520, 0, 0, 380, 220};
        IconLines(a, 3, cx, cy, h, aCol, w11, 1);
        break;
        }
    case EIcRewind:
        {
        // two triangles pointing left (back 10 s)
        static const TInt a[] = {-50, 0, 750, -650, 750, 650};
        static const TInt b[] = {-850, 0, -50, -650, -50, 650};
        IconPoly(a, 3, cx, cy, h, aCol, 1);
        IconPoly(b, 3, cx, cy, h, aCol, 1);
        break;
        }
    case EIcFull:
    case EIcFullExit:
        {
        // four corners, pointing out (full screen) or in (leave it)
        for (TInt sx = -1; sx <= 1; sx += 2)
            for (TInt sy = -1; sy <= 1; sy += 2)
                {
                TInt ox = aIcon == EIcFull ? 800 : 250, ix = aIcon == EIcFull ? 350 : 800;
                TInt in[] = {sx * ox, sy * ix, sx * ox, sy * ox, sx * ix, sy * ox};
                if (aIcon == EIcFullExit)
                    { in[0] = sx * ix; in[1] = sy * ox; in[2] = sx * ox; in[3] = sy * ox; in[4] = sx * ox; in[5] = sy * ix; }
                IconLines(in, 3, cx, cy, h, aCol, w10, 1);
                }
        break;
        }
    case EIcHeadphones:
        {
        // the band (an arch) and two ear cups
        static const TInt a[] = {-700, 150, -680, -200, -520, -520, -270, -700, 0, -760, 270, -700,
                                 520, -520, 680, -200, 700, 150};
        IconLines(a, 9, cx, cy, h, aCol, w10, 1);
        IconRect(-860, 120, -480, 820, cx, cy, h, aCol);
        IconRect(480, 120, 860, 820, cx, cy, h, aCol);
        break;
        }
    case EIcVideoBox:
        {
        // a screen outline with a play mark in it
        static const TInt a[] = {-880, -660, 880, -660, 880, 660, -880, 660, -880, -660};
        IconLines(a, 5, cx, cy, h, aCol, w11, 1);
        static const TInt p[] = {-260, -340, 380, 0, -260, 340};
        IconPoly(p, 3, cx, cy, h, aCol, 1);
        break;
        }
    case EIcLyrics:
        {
        // a speech bubble with two lines of text
        static const TInt a[] = {-850, -700, 850, -700, 850, 420, -100, 420, -480, 800, -480, 420, -850, 420, -850, -700};
        IconLines(a, 8, cx, cy, h, aCol, w11, 1);
        IconRect(-480, -390, 480, -260, cx, cy, h, aCol);
        IconRect(-480, -30, 180, 100, cx, cy, h, aCol);
        break;
        }
    case EIcFf:
    case EIcRew:
        {
        // two triangles, one behind the other
        static const TInt a[] = {-920, -620, 20, 0, -920, 620, 920, -620, -20, 0, 920, 620};
        static const TInt b[] = {-20, -620, 920, 0, -20, 620, 20, -620, -920, 0, 20, 620};
        TInt k = aIcon == EIcFf ? 0 : 6;
        IconPoly(a + k, 3, cx, cy, h, aCol, 1);
        IconPoly(b + k, 3, cx, cy, h, aCol, 1);
        break;
        }
    case EIcList:
        for (TInt k = -1; k <= 1; k++)
            {
            IconRect(-860, k * 560 - 110, -620, k * 560 + 110, cx, cy, h, aCol);
            IconRect(-380, k * 560 - 110, 860, k * 560 + 110, cx, cy, h, aCol);
            }
        break;
    case EIcVolLo:
    case EIcVolHi:
        {
        static const TInt a[] = {-850, -280, -480, -280, -60, -680, -60, 680, -480, 280, -850, 280};
        IconPoly(a, 6, cx, cy, h, aCol, 1);
        static const TInt w1[] = {180, -300, 300, -160, 340, 0, 300, 160, 180, 300};
        static const TInt w2[] = {420, -560, 620, -300, 690, 0, 620, 300, 420, 560};
        if (aIcon == EIcVolHi) { IconLines(w1, 5, cx, cy, h, aCol, w11, 1); IconLines(w2, 5, cx, cy, h, aCol, w11, 1); }
        break;
        }
    default:
        break;
        }
    }

// ------------------------------------------------------------------ canvas
CUiCanvas* CUiCanvas::NewL(const TSize& aSize, TDisplayMode aMode, TBool aWs)
    {
    CUiCanvas* self = new (ELeave) CUiCanvas;
    CleanupStack::PushL(self);
    if (aWs) self->iBmp = new (ELeave) CWsBitmap(CCoeEnv::Static()->WsSession());
    else self->iBmp = new (ELeave) CFbsBitmap;
    User::LeaveIfError(self->iBmp->Create(aSize, aMode));
    self->iDev = CFbsBitmapDevice::NewL(self->iBmp);
    User::LeaveIfError(self->iDev->CreateContext(self->iGc));
    // known to the painters drawing into it (smooth shapes)
    self->iState.iGc = self->iGc;
    self->iState.iBmp = self->iBmp;
    self->iState.iOrigin = TPoint(0, 0);
    self->iState.iClipOn = EFalse;
    self->iState.iNext = gUiGcStates;
    gUiGcStates = &self->iState;
    self->iListed = ETrue;
    CleanupStack::Pop(self);
    return self;
    }

CUiCanvas::~CUiCanvas()
    {
    if (iListed)
        {
        for (TUiGcState** p = &gUiGcStates; *p; p = &(*p)->iNext)
            if (*p == &iState) { *p = iState.iNext; break; }
        }
    delete iGc;
    delete iDev;
    delete iBmp;
    }

// ------------------------------------------------------------------ text helpers
HBufC* UiFromUtf8L(const TDesC8& aUtf8)
    {
    HBufC* b = HBufC::NewL(aUtf8.Length() + 1);
    TPtr p = b->Des();
    if (CnvUtfConverter::ConvertToUnicodeFromUtf8(p, aUtf8) < 0)
        p.Copy(aUtf8);    // not UTF-8: take the bytes as Latin-1
    // drop control characters the fonts cannot draw (pys60 clean())
    TInt j = 0;
    for (TInt i = 0; i < p.Length(); i++)
        {
        TUint c = p[i];
        if (c < 32 || (c >= 0xD800 && c <= 0xDFFF)) continue;
        p[j++] = (TUint16)c;
        }
    p.SetLength(j);
    p.Trim();
    return b;
    }

HBufC* UiFromUtf8L(const char* aUtf8)
    {
    if (!aUtf8) return HBufC::NewL(0);
    return UiFromUtf8L(TPtrC8((const TUint8*)aUtf8, User::StringLength((const TUint8*)aUtf8)));
    }

void UiFmtTime(TInt aSecs, TDes& aOut)
    {
    if (aSecs < 0) aSecs = 0;
    _LIT(KFmt, "%d:%02d");
    aOut.Format(KFmt, aSecs / 60, aSecs % 60);
    }
