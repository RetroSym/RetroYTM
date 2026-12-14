// Just enough of the Symbian (S60 3rd edition) API for host tests of the
// painter in symbian/ui_gfx.cpp: plain types, descriptors, an in-memory
// 32-bit bitmap and a gc that fills rectangles. Not the real API: only what
// ui_gfx.cpp uses, simplified. The gc counts the shapes it was asked for, so a
// test can tell whether the painter drew smooth (its own fill) or fell back to
// the gc's stair-stepped shapes.
#ifndef SYMBIAN_MOCK_H
#define SYMBIAN_MOCK_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <new>

typedef int TInt;
typedef unsigned int TUint;
typedef unsigned int TUint32;
typedef unsigned char TUint8;
typedef unsigned short TUint16;
typedef long long TInt64;
typedef int TBool;
enum { EFalse = 0, ETrue = 1 };
enum { KErrNone = 0, KErrNoMemory = -4, KErrNotSupported = -5 };

template <class T> inline T Min(T a, T b) { return a < b ? a : b; }
template <class T> inline T Max(T a, T b) { return a > b ? a : b; }
template <class T> inline T Abs(T a) { return a < 0 ? -a : a; }

enum TLeave { ELeave };
inline void* operator new(size_t aSize, TLeave)
    {
    void* p = ::operator new(aSize);
    memset(p, 0, aSize);        // CBase zero-fills
    return p;
    }

class CBase { public: virtual ~CBase() {} };

class User
    {
public:
    static void Leave(TInt aErr) { fprintf(stderr, "mock: leave %d\n", aErr); abort(); }
    static TInt LeaveIfError(TInt aErr) { if (aErr < 0) Leave(aErr); return aErr; }
    static TInt StringLength(const TUint8* s) { return (TInt)strlen((const char*)s); }
    };
class CleanupStack
    {
public:
    static void PushL(void*) {}
    static void Pop(void*) {}
    };

// ---- geometry
class TPoint
    {
public:
    TPoint() : iX(0), iY(0) {}
    TPoint(TInt x, TInt y) : iX(x), iY(y) {}
    TInt iX, iY;
    };
class TSize
    {
public:
    TSize() : iWidth(0), iHeight(0) {}
    TSize(TInt w, TInt h) : iWidth(w), iHeight(h) {}
    TInt iWidth, iHeight;
    };
class TRect
    {
public:
    TRect() {}
    TRect(TInt x1, TInt y1, TInt x2, TInt y2) : iTl(x1, y1), iBr(x2, y2) {}
    TRect(const TPoint& a, const TSize& s) : iTl(a), iBr(a.iX + s.iWidth, a.iY + s.iHeight) {}
    void Move(const TPoint& d) { iTl.iX += d.iX; iTl.iY += d.iY; iBr.iX += d.iX; iBr.iY += d.iY; }
    TInt Width() const { return iBr.iX - iTl.iX; }
    TInt Height() const { return iBr.iY - iTl.iY; }
    TPoint iTl, iBr;
    };
class TRgb
    {
public:
    TRgb() : iV(0) {}
    TRgb(TInt r, TInt g, TInt b) : iV(((TUint32)r << 16) | ((TUint32)g << 8) | (TUint32)b) {}
    TUint32 Value() const { return iV; }
    TUint32 iV;
    };

// ---- descriptors (16-bit text, 8-bit bytes)
class TDesC8
    {
public:
    TInt Length() const { return iLen; }
    const TUint8* Ptr() const { return iPtr; }
    TUint8 operator[](TInt i) const { return iPtr[i]; }
protected:
    TDesC8() : iPtr(0), iLen(0) {}
    const TUint8* iPtr;
    TInt iLen;
    };
class TPtrC8 : public TDesC8
    {
public:
    TPtrC8(const TUint8* p, TInt n) { iPtr = p; iLen = n; }
    };

class TPtrC;
class TDesC
    {
public:
    TInt Length() const { return iLen; }
    const TUint16* Ptr() const { return iPtr; }
    TUint16 operator[](TInt i) const { return iPtr[i]; }
    TPtrC Left(TInt n) const;
    TPtrC Mid(TInt n) const;
protected:
    TDesC() : iPtr(0), iLen(0) {}
    const TUint16* iPtr;
    TInt iLen;
    };
class TPtrC : public TDesC
    {
public:
    TPtrC() {}
    TPtrC(const TUint16* p, TInt n) { iPtr = p; iLen = n; }
    TPtrC(const TDesC& d) { iPtr = d.Ptr(); iLen = d.Length(); }
    };
inline TPtrC TDesC::Left(TInt n) const { return TPtrC(iPtr, n < iLen ? n : iLen); }
inline TPtrC TDesC::Mid(TInt n) const { return TPtrC(iPtr + n, iLen - n); }

// _LIT text: widened once and kept
class TLitMock : public TDesC
    {
public:
    TLitMock(const char* s)
        {
        TInt n = (TInt)strlen(s);
        TUint16* b = (TUint16*)malloc((n + 1) * 2);
        for (TInt i = 0; i < n; i++) b[i] = (TUint8)s[i];
        iPtr = b; iLen = n;
        }
    };
#define _LIT(name, s) static const TLitMock name(s)

class TDes : public TDesC
    {
public:
    TInt MaxLength() const { return iMax; }
    TUint16& operator[](TInt i) { return W()[i]; }
    TUint16 operator[](TInt i) const { return iPtr[i]; }
    void Zero() { SetLength(0); }
    void SetLength(TInt n) { iLen = n; if (iOwnerLen) *iOwnerLen = n; }
    void Copy(const TDesC& d) { Put(0, d.Ptr(), d.Length()); }
    void Copy(const TDesC8& d)
        {
        TInt n = Min(d.Length(), iMax);
        for (TInt i = 0; i < n; i++) W()[i] = d[i];
        SetLength(n);
        }
    void Append(const TDesC& d) { Put(iLen, d.Ptr(), d.Length()); }
    void TrimRight() { TInt n = iLen; while (n > 0 && iPtr[n - 1] == ' ') n--; SetLength(n); }
    void Trim()
        {
        TrimRight();
        TInt k = 0;
        while (k < iLen && iPtr[k] == ' ') k++;
        if (k) { memmove(W(), iPtr + k, (iLen - k) * 2); SetLength(iLen - k); }
        }
    void Format(const TDesC& aFmt, ...)
        {
        char f[64], out[128];
        TInt n = Min(aFmt.Length(), 63);
        for (TInt i = 0; i < n; i++) f[i] = (char)aFmt[i];
        f[n] = 0;
        va_list ap;
        va_start(ap, aFmt);
        vsnprintf(out, sizeof(out), f, ap);
        va_end(ap);
        TInt m = Min((TInt)strlen(out), iMax);
        for (TInt i = 0; i < m; i++) W()[i] = (TUint8)out[i];
        SetLength(m);
        }
protected:
    TDes() : iMax(0), iOwnerLen(0) {}
    TUint16* W() { return const_cast<TUint16*>(iPtr); }
    void Put(TInt at, const TUint16* p, TInt n)
        {
        if (at + n > iMax) n = iMax - at;
        if (n > 0) memmove(W() + at, p, n * 2);
        SetLength(at + (n > 0 ? n : 0));
        }
    TInt iMax;
    TInt* iOwnerLen;
    };
class TPtr : public TDes
    {
public:
    TPtr(TUint16* p, TInt len, TInt max, TInt* owner) { iPtr = p; iLen = len; iMax = max; iOwnerLen = owner; }
    };
template <TInt N> class TBuf : public TDes
    {
public:
    TBuf() { iPtr = iBuf; iMax = N; }
private:
    TUint16 iBuf[N];
    };
class HBufC : public TDesC
    {
public:
    static HBufC* NewL(TInt aMax)
        {
        HBufC* b = new HBufC;
        b->iData = (TUint16*)calloc(aMax + 1, 2);
        b->iPtr = b->iData;
        b->iLen = 0;
        b->iMax = aMax;
        return b;
        }
    ~HBufC() { free(iData); }
    TPtr Des() { return TPtr(iData, iLen, iMax, &iLen); }
private:
    HBufC() : iData(0), iMax(0) {}
    TUint16* iData;
    TInt iMax;
    };

class CnvUtfConverter
    {
public:
    // ASCII only (enough for the tests)
    static TInt ConvertToUnicodeFromUtf8(TDes& aOut, const TDesC8& aIn)
        {
        for (TInt i = 0; i < aIn.Length(); i++) if (aIn[i] >= 0x80) return -1;
        aOut.Copy(aIn);
        return 0;
        }
    };

// ---- fonts: every character is half the font size wide
enum TFontStrokeWeight { EStrokeWeightNormal, EStrokeWeightBold };
enum TGlyphBitmapType { EDefaultGlyphBitmap, EMonochromeGlyphBitmap, EAntiAliasedGlyphBitmap };
class TFontStyle
    {
public:
    TFontStyle() : iWeight(EStrokeWeightNormal), iBitmapType(EDefaultGlyphBitmap) {}
    void SetStrokeWeight(TFontStrokeWeight w) { iWeight = w; }
    void SetBitmapType(TGlyphBitmapType t) { iBitmapType = t; }
    TFontStrokeWeight iWeight;
    TGlyphBitmapType iBitmapType;
    };
class TFontSpec
    {
public:
    TFontSpec() : iHeight(12) {}
    TInt iHeight;
    TFontStyle iFontStyle;
    };
class CFont
    {
public:
    CFont() {}
    TFontSpec FontSpecInTwips() const { return iSpec; }
    TInt CharW() const { return Max(1, iSpec.iHeight / 2); }
    TInt TextWidthInPixels(const TDesC& t) const { return t.Length() * CharW(); }
    TInt TextCount(const TDesC& t, TInt w) const { return Max(0, Min(t.Length(), w / CharW())); }
    TFontSpec iSpec;
    };

// ---- display modes, bitmaps
enum TDisplayMode { ENone, EGray256, EColor4K, EColor64K, EColor16M, EColor16MU };

class CFbsBitmap : public CBase
    {
public:
    CFbsBitmap() : iData(0), iMode(ENone), iLocks(0), iMaxLocks(0) {}
    ~CFbsBitmap() { free(iData); }
    TInt Create(const TSize& s, TDisplayMode m)
        {
        free(iData);
        iSize = s; iMode = m;
        iData = (TUint32*)calloc((size_t)(s.iWidth > 0 ? s.iWidth : 1) * (s.iHeight > 0 ? s.iHeight : 1), 4);
        return iData ? KErrNone : KErrNoMemory;
        }
    TSize SizeInPixels() const { return iSize; }
    TDisplayMode DisplayMode() const { return iMode; }
    TUint32* DataAddress() const { return iData; }
    // pixels are kept 0x00RRGGBB whatever the mode (the mode only says what
    // the painter may assume); 4 bytes a pixel
    static TInt ScanLineLength(TInt w, TDisplayMode) { return w * 4; }
    void LockHeap() const { iLocks++; if (iLocks > iMaxLocks) iMaxLocks = iLocks; }
    void UnlockHeap() const { iLocks--; }
    // test helpers
    TUint32 Px(TInt x, TInt y) const { return iData[y * iSize.iWidth + x] & 0xFFFFFF; }
    void SetPx(TInt x, TInt y, TUint32 c) { iData[y * iSize.iWidth + x] = c; }
    void Clear(TUint32 c) { for (TInt i = 0; i < iSize.iWidth * iSize.iHeight; i++) iData[i] = c; }
    TUint32* iData;
    TSize iSize;
    TDisplayMode iMode;
    mutable TInt iLocks, iMaxLocks;
    };

class RWsSession {};
class CWsBitmap : public CFbsBitmap
    {
public:
    CWsBitmap(RWsSession&) {}
    };

class CGraphicsContext
    {
public:
    enum TPenStyle { ENullPen, ESolidPen };
    enum TBrushStyle { ENullBrush, ESolidBrush };
    enum TFillRule { EAlternate, EWinding };
    };

// counts of what the gc was asked to draw (all gcs together)
struct TMockGcCounts
    {
    TInt iRects, iRoundRects, iEllipses, iPolygons, iPolyLines, iBlits, iTexts;
    };
extern TMockGcCounts gMockGc;

class CFbsBitGc : public CBase
    {
public:
    CFbsBitGc() : iBmp(0) { Reset(); }
    void Reset()
        {
        iOrigin = TPoint(0, 0); iClipOn = EFalse;
        iPen = CGraphicsContext::ESolidPen; iBrush = CGraphicsContext::ENullBrush;
        }
    void SetOrigin(const TPoint& p) { iOrigin = p; }
    void SetClippingRect(const TRect& r) { iClip = r; iClip.Move(iOrigin); iClipOn = ETrue; }
    void CancelClippingRect() { iClipOn = EFalse; }
    void SetPenStyle(CGraphicsContext::TPenStyle s) { iPen = s; }
    void SetPenSize(const TSize&) {}
    void SetPenColor(const TRgb& c) { iPenCol = c.Value(); }
    void SetBrushStyle(CGraphicsContext::TBrushStyle s) { iBrush = s; }
    void SetBrushColor(const TRgb& c) { iBrushCol = c.Value(); }
    void DrawRect(const TRect& r)
        {
        gMockGc.iRects++;
        if (iBrush == CGraphicsContext::ESolidBrush) FillDev(r, iBrushCol);
        }
    // the gc's own round shapes: filled square (stair steps are not modelled)
    void DrawRoundRect(const TRect& r, const TSize&)
        { gMockGc.iRoundRects++; if (iBrush == CGraphicsContext::ESolidBrush) FillDev(r, iBrushCol); }
    void DrawEllipse(const TRect& r)
        { gMockGc.iEllipses++; if (iBrush == CGraphicsContext::ESolidBrush) FillDev(r, iBrushCol); }
    void DrawPolygon(const TPoint*, TInt, CGraphicsContext::TFillRule) { gMockGc.iPolygons++; }
    void DrawPolyLine(const TPoint*, TInt) { gMockGc.iPolyLines++; }
    void BitBlt(const TPoint& p, const CFbsBitmap* b)
        {
        gMockGc.iBlits++;
        if (!iBmp || !b) return;
        for (TInt y = 0; y < b->iSize.iHeight; y++)
            for (TInt x = 0; x < b->iSize.iWidth; x++)
                Plot(p.iX + iOrigin.iX + x, p.iY + iOrigin.iY + y, b->Px(x, y));
        }
    void UseFont(const CFont*) {}
    void DiscardFont() {}
    void DrawText(const TDesC&, const TPoint&) { gMockGc.iTexts++; }

    CFbsBitmap* iBmp;
    TPoint iOrigin;
    TRect iClip;
    TBool iClipOn;
    CGraphicsContext::TPenStyle iPen;
    CGraphicsContext::TBrushStyle iBrush;
    TUint32 iPenCol, iBrushCol;
private:
    void Plot(TInt x, TInt y, TUint32 c)
        {
        if (x < 0 || y < 0 || x >= iBmp->iSize.iWidth || y >= iBmp->iSize.iHeight) return;
        if (iClipOn && (x < iClip.iTl.iX || y < iClip.iTl.iY || x >= iClip.iBr.iX || y >= iClip.iBr.iY)) return;
        iBmp->SetPx(x, y, c);
        }
    void FillDev(TRect r, TUint32 c)
        {
        if (!iBmp) return;
        r.Move(iOrigin);
        for (TInt y = r.iTl.iY; y < r.iBr.iY; y++)
            for (TInt x = r.iTl.iX; x < r.iBr.iX; x++) Plot(x, y, c);
        }
    };

class CFbsBitmapDevice : public CBase
    {
public:
    static CFbsBitmapDevice* NewL(CFbsBitmap* b) { CFbsBitmapDevice* d = new CFbsBitmapDevice; d->iBmp = b; return d; }
    TInt CreateContext(CFbsBitGc*& aGc) { aGc = new CFbsBitGc; aGc->iBmp = iBmp; return KErrNone; }
    TInt GetNearestFontToDesignHeightInPixels(CFont*& aFont, const TFontSpec& aSpec)
        { aFont = new CFont; aFont->iSpec = aSpec; return KErrNone; }
    void ReleaseFont(CFont* f) { delete f; }
    CFbsBitmap* iBmp;
    };

class CCoeEnv
    {
public:
    static CCoeEnv* Static() { static CCoeEnv e; return &e; }
    const CFont* NormalFont() const { return &iFont; }
    RWsSession& WsSession() { return iWs; }
    CFont iFont;
    RWsSession iWs;
    };
#endif
