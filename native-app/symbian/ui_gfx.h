// ui_gfx: theme colours, font cache, painter over CFbsBitGc, vector icons.
// Port of the Painter/icon() parts of ../pys60/ui.py. Font sizes in pixels,
// y = top of the text line (like the Python painter).
#ifndef UI_GFX_H
#define UI_GFX_H
#include <e32base.h>
#include <gdi.h>
#include <fbs.h>
#include <bitdev.h>
#include <bitstd.h>

// ---- theme (0xRRGGBB). 0.3 "polished" look: one accent (amber), softer greys,
// rounder shapes. Everything that is "on" or chosen uses KUiAcc.
const TUint32 KUiBg      = 0x0A0A0A;
const TUint32 KUiBar     = 0x0A0A0A;
const TUint32 KUiChip    = 0x1C1C1C;   // chips, pills, tiles
const TUint32 KUiChipLine= 0x2A2A2A;   // 1 px edge of a chip that is off
const TUint32 KUiMini    = 0x1E1E1E;   // mini player card when the song has no colour
const TUint32 KUiCard    = 0x171717;
const TUint32 KUiCard2   = 0x262626;
const TUint32 KUiLine    = 0x1C1C1C;
const TUint32 KUiFg      = 0xF5F5F5;
const TUint32 KUiSub     = 0xA8A8A8;
const TUint32 KUiDim     = 0x8C8C8C;
const TUint32 KUiAcc     = 0xF0A030;
const TUint32 KUiAccInk  = 0x1A1000;   // text and icons on an amber fill
const TUint32 KUiAccTint = 0x3A2A10;   // amber-tinted fill (Liked tile, chosen rows)
const TUint32 KUiSheet   = 0x1A1A1A;   // bottom sheets (menus)
const TUint32 KUiErr     = 0xFF7A7A;
const TUint32 KUiTint    = 0x4A3A30;

inline TRgb UiRgb(TUint32 c) { return TRgb((c >> 16) & 255, (c >> 8) & 255, c & 255); }
TUint32 UiBlend(TUint32 c1, TUint32 c2, TInt aPermille);   // c1*(1-a)+c2*a, a in 1/1000
TUint32 UiScale(TUint32 c, TInt aPermille);

enum TUiIcon
    {
    EIcNone = 0, EIcPlay, EIcPause, EIcNext, EIcPrev, EIcSearch, EIcBack, EIcDown,
    EIcGear, EIcPerson, EIcMore, EIcHomeO, EIcExploreO, EIcLibraryO, EIcHeart, EIcHeartOn,
    EIcQueue, EIcShuffle, EIcPlus, EIcMinus, EIcRepeat, EIcRepeat1, EIcThumbUp, EIcThumbUpOn,
    EIcThumbDown, EIcClose, EIcLogo, EIcNote, EIcLibrary, EIcDl, EIcRadio, EIcClock
    };

// Fonts by (pixel size, bold), fetched once from a bitmap device.
class CUiFonts : public CBase
    {
public:
    static CUiFonts* NewL(CFbsBitmapDevice* aDevice);
    ~CUiFonts();
    CFont* Font(TInt aPx, TBool aBold);
private:
    enum { KMax = 24 };
    CFbsBitmapDevice* iDev;     // not owned (must outlive fonts)
    TFontSpec iBase;
    TInt iCount;
    TInt iPx[KMax];
    TBool iBold[KMax];
    CFont* iFont[KMax];
    };

// layout unit base in pixels: the SHORTER screen side (set by the view). A unit is
// 1/360 of it: 360x640 portrait = 1 px, 640x480 (Nokia E6) = 4/3 px. aW is not used.
extern TInt gUiUnitBase;

class TUiPainter
    {
public:
    TUiPainter(CFbsBitGc& aGc, CUiFonts& aFonts, TInt aW);
    TInt U(TInt v) const { return v * gUiUnitBase / 360; }
    void Rect(TInt x1, TInt y1, TInt x2, TInt y2, TUint32 aCol);
    void RRect(TInt x1, TInt y1, TInt x2, TInt y2, TInt r, TUint32 aCol);
    void Frame(TInt x1, TInt y1, TInt x2, TInt y2, TUint32 aCol);
    void Circle(TInt cx, TInt cy, TInt r, TUint32 aCol);
    void Ring(TInt cx, TInt cy, TInt r, TUint32 aCol, TInt aW);
    void Poly(const TPoint* aPts, TInt aN, TUint32 aCol);
    void Lines(const TPoint* aPts, TInt aN, TUint32 aCol, TInt aW);
    void Text(TInt x, TInt y, const TDesC& aText, TUint32 aCol, TInt aSize, TBool aBold = EFalse);
    // text cut to maxw with ".." (pys60 fit)
    void TextFit(TInt x, TInt y, const TDesC& aText, TUint32 aCol, TInt aSize, TInt aMaxW, TBool aBold = EFalse);
    void TextCentre(TInt cx, TInt y, const TDesC& aText, TUint32 aCol, TInt aSize, TBool aBold = EFalse);
    TInt Width(const TDesC& aText, TInt aSize, TBool aBold = EFalse);
    void Fit(const TDesC& aText, TInt aSize, TInt aMaxW, TBool aBold, TDes& aOut);
    // word wrap; draws when aDraw; returns the lines used
    TInt Wrap(const TDesC& aText, TInt x, TInt y, TInt aMaxW, TInt aSize, TUint32 aCol,
              TInt aMaxLines, TBool aBold, TInt aStep, TBool aDraw);
    void Icon(TInt aIcon, TInt cx, TInt cy, TInt s, TUint32 aCol);
    void Image(const CFbsBitmap* aBmp, TInt x, TInt y) { iGc.BitBlt(TPoint(x, y), aBmp); }
    CFbsBitGc& Gc() { return iGc; }
private:
    void IconPoly(const TInt* aPm, TInt aN, TInt cx, TInt cy, TInt h, TUint32 aCol, TInt aDir);
    void IconLines(const TInt* aPm, TInt aN, TInt cx, TInt cy, TInt h, TUint32 aCol, TInt aW, TInt aDir);
    void IconRect(TInt x1, TInt y1, TInt x2, TInt y2, TInt cx, TInt cy, TInt h, TUint32 aCol);
    CFbsBitGc& iGc;
    CUiFonts& iFonts;
    TInt iW;
    };

// An offscreen bitmap with its device and gc.
class CUiCanvas : public CBase
    {
public:
    // aWs: a CWsBitmap (window server knows it: cheapest blit to a window)
    static CUiCanvas* NewL(const TSize& aSize, TDisplayMode aMode, TBool aWs = EFalse);
    ~CUiCanvas();
    CFbsBitmap* Bitmap() { return iBmp; }
    CFbsBitmapDevice* Device() { return iDev; }
    CFbsBitGc& Gc() { return *iGc; }
    TSize Size() const { return iBmp->SizeInPixels(); }
private:
    CFbsBitmap* iBmp;
    CFbsBitmapDevice* iDev;
    CFbsBitGc* iGc;
    };

// UTF-8 -> UTF-16 into a new HBufC (NULL-safe: empty text for NULL)
HBufC* UiFromUtf8L(const char* aUtf8);
HBufC* UiFromUtf8L(const TDesC8& aUtf8);
// "m:ss"
void UiFmtTime(TInt aSecs, TDes& aOut);
#endif
