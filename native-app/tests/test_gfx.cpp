// Host tests of the painter (symbian/ui_gfx.cpp) on a mock of the Symbian
// bitmap and gc (tests/symbian_mock): round shapes, icons, lines, artwork
// corners and highlights come out smooth on 32-bit canvases, follow the
// canvas origin and clip, and fall back to the gc where they cannot.
#include "check.h"
#include "../symbian/ui_gfx.h"
#include "../core/aa.h"

TMockGcCounts gMockGc;

static TBool Grey(TUint32 c) { return ((c >> 16) & 255) == ((c >> 8) & 255) && ((c >> 8) & 255) == (c & 255); }
static TBool Mixed(TUint32 c) { return c != 0 && c != 0xFFFFFF; }   // white on black

// pixels in a box that are neither black nor white / that are not grey
static TInt CountMixed(const CFbsBitmap* b, TInt x1, TInt y1, TInt x2, TInt y2)
    {
    TInt n = 0;
    for (TInt y = y1; y < y2; y++) for (TInt x = x1; x < x2; x++) if (Mixed(b->Px(x, y))) n++;
    return n;
    }
static TInt CountNotGrey(const CFbsBitmap* b)
    {
    TInt n = 0;
    for (TInt y = 0; y < b->iSize.iHeight; y++) for (TInt x = 0; x < b->iSize.iWidth; x++) if (!Grey(b->Px(x, y))) n++;
    return n;
    }
static TInt CountNonBlack(const CFbsBitmap* b)
    {
    TInt n = 0;
    for (TInt y = 0; y < b->iSize.iHeight; y++) for (TInt x = 0; x < b->iSize.iWidth; x++) if (b->Px(x, y)) n++;
    return n;
    }
static TBool Near(TUint32 a, TUint32 b, TInt tol)
    {
    for (TInt sh = 0; sh <= 16; sh += 8)
        if (Abs((TInt)((a >> sh) & 255) - (TInt)((b >> sh) & 255)) > tol) return EFalse;
    return ETrue;
    }
static TBool SameText(const TDesC& a, const char* b)
    {
    TInt n = (TInt)strlen(b);
    if (a.Length() != n) return EFalse;
    for (TInt i = 0; i < n; i++) if (a[i] != (TUint8)b[i]) return EFalse;
    return ETrue;
    }

int main()
    {
    CUiCanvas* cv = CUiCanvas::NewL(TSize(60, 40), KUiMode);
    CUiFonts* fonts = CUiFonts::NewL(cv->Device());
    CFbsBitmap* bmp = cv->Bitmap();
    CFbsBitGc& gc = cv->Gc();

    // ---- a pill: smooth round ends, no gc round rectangles
    {
    TUiPainter p(gc, *fonts, 60);
    CHECK(p.Smooth());
    bmp->Clear(0);
    TMockGcCounts before = gMockGc;
    p.Pill(10, 10, 50, 20, 0xFFFFFF);
    CHECK(gMockGc.iRoundRects == before.iRoundRects);
    CHECK(bmp->Px(30, 15) == 0xFFFFFF);       // middle
    CHECK(bmp->Px(9, 15) == 0);               // outside the ends
    CHECK(bmp->Px(50, 15) == 0);
    CHECK(bmp->Px(30, 9) == 0 && bmp->Px(30, 20) == 0);
    CHECK(bmp->Px(10, 10) != 0xFFFFFF);       // the corner is round
    CHECK(Mixed(bmp->Px(10, 15)) || Mixed(bmp->Px(11, 12)));
    CHECK(CountMixed(bmp, 0, 0, 60, 40) >= 8);
    CHECK(CountNotGrey(bmp) == 0);
    TBool sym = ETrue;
    for (TInt y = 10; y < 20; y++)
        for (TInt x = 10; x < 50; x++)
            if (bmp->Px(x, y) != bmp->Px(59 - x, y) || bmp->Px(x, y) != bmp->Px(x, 29 - y)) sym = EFalse;
    CHECK(sym);
    }

    // ---- a round rectangle smaller radius: straight edges stay solid
    {
    TUiPainter p(gc, *fonts, 60);
    bmp->Clear(0);
    p.RRect(5, 5, 55, 35, 8, 0xFFFFFF);
    CHECK(bmp->Px(30, 5) == 0xFFFFFF && bmp->Px(5, 20) == 0xFFFFFF && bmp->Px(54, 20) == 0xFFFFFF);
    CHECK(bmp->Px(5, 5) != 0xFFFFFF && bmp->Px(54, 34) != 0xFFFFFF);
    CHECK(CountMixed(bmp, 5, 5, 13, 13) >= 3);
    CHECK(CountMixed(bmp, 13, 13, 47, 27) == 0);
    }

    // ---- origin and clip follow the canvas gc
    {
    TUiPainter p(gc, *fonts, 60);
    bmp->Clear(0);
    UiGcSetOrigin(gc, TPoint(20, 5));
    p.Circle(10, 10, 6, 0xFFFFFF);
    CHECK(bmp->Px(30, 15) == 0xFFFFFF);
    CHECK(bmp->Px(10, 10) == 0);
    CHECK(CountMixed(bmp, 22, 7, 39, 24) >= 8);
    // the circle is round and centred: four-way symmetric about (30, 15)
    TBool sym = ETrue;
    for (TInt dy = -8; dy <= 8; dy++)
        for (TInt dx = -8; dx <= 8; dx++)
            if (!Near(bmp->Px(30 + dx, 15 + dy), bmp->Px(30 - dx, 15 - dy), 2) || !Near(bmp->Px(30 + dx, 15 + dy), bmp->Px(30 + dy, 15 + dx), 2)) sym = EFalse;
    CHECK(sym);
    CHECK(bmp->Px(30 + 7, 15) == 0 && bmp->Px(30 + 6, 15) != 0);

    bmp->Clear(0);
    UiGcReset(gc);
    UiGcSetClip(gc, TRect(0, 0, 30, 40));
    p.Pill(10, 10, 50, 20, 0xFFFFFF);
    TInt right = 0;
    for (TInt y = 0; y < 40; y++) for (TInt x = 30; x < 60; x++) if (bmp->Px(x, y)) right++;
    CHECK(right == 0);
    CHECK(bmp->Px(29, 15) == 0xFFFFFF && Mixed(bmp->Px(10, 15)) == Mixed(bmp->Px(10, 14)));

    // clip given in logical coordinates moves with the origin
    bmp->Clear(0);
    UiGcSetOrigin(gc, TPoint(10, 0));
    UiGcSetClip(gc, TRect(0, 0, 10, 40));       // device x 10..19
    p.Circle(10, 20, 8, 0xFFFFFF);              // device centre (20, 20)
    TInt outside = 0;
    for (TInt y = 0; y < 40; y++) for (TInt x = 0; x < 60; x++) if (bmp->Px(x, y) && (x < 10 || x >= 20)) outside++;
    CHECK(outside == 0);
    CHECK(bmp->Px(19, 20) == 0xFFFFFF && bmp->Px(14, 20) == 0xFFFFFF && Mixed(bmp->Px(12, 20)));
    p.NoClip();
    p.Circle(30, 20, 3, 0xFFFFFF);              // device (40, 20)
    CHECK(bmp->Px(40, 20) == 0xFFFFFF);
    p.SetOrigin(TPoint(0, 0));
    p.Circle(5, 5, 2, 0xFFFFFF);
    CHECK(bmp->Px(5, 5) == 0xFFFFFF);

    // a reset puts the origin back and drops the clip
    bmp->Clear(0);
    UiGcSetOrigin(gc, TPoint(30, 0));
    UiGcSetClip(gc, TRect(0, 0, 5, 5));
    UiGcReset(gc);
    p.Circle(10, 10, 4, 0xFFFFFF);
    CHECK(bmp->Px(10, 10) == 0xFFFFFF && bmp->Px(40, 10) == 0);
    }

    // ---- ring and outline keep their holes
    {
    TUiPainter p(gc, *fonts, 60);
    bmp->Clear(0);
    p.Ring(20, 20, 12, 0xFFFFFF, 2);
    CHECK(bmp->Px(20, 20) == 0);
    CHECK(bmp->Px(20 + 12, 20) != 0 && bmp->Px(20, 20 - 12) != 0);
    CHECK(bmp->Px(20 + 8, 20) == 0);
    CHECK(CountMixed(bmp, 0, 0, 60, 40) >= 16);

    bmp->Clear(0);
    TMockGcCounts before = gMockGc;
    p.RFrame(5, 5, 55, 35, 8, 0xFFFFFF, 2);
    CHECK(gMockGc.iRoundRects == before.iRoundRects);
    CHECK(bmp->Px(30, 5) == 0xFFFFFF && bmp->Px(30, 6) == 0xFFFFFF && bmp->Px(30, 7) == 0);
    CHECK(bmp->Px(30, 20) == 0);
    CHECK(bmp->Px(54, 20) == 0xFFFFFF && bmp->Px(55, 20) == 0);
    CHECK(Mixed(bmp->Px(6, 8)) || Mixed(bmp->Px(7, 7)) || Mixed(bmp->Px(8, 6)));
    }

    // ---- a wash blends over what is there
    {
    TUiPainter p(gc, *fonts, 60);
    bmp->Clear(0x202020);
    p.Wash(0, 0, 20, 20, 0, 0xFFFFFF, 0x40);
    TUint32 want = 0x20 + ((0xFF - 0x20) * 0x40 + 127) / 255;
    want = want | (want << 8) | (want << 16);
    CHECK(Near(bmp->Px(10, 10), want, 1));
    CHECK(bmp->Px(0, 0) == bmp->Px(19, 19));
    CHECK(bmp->Px(20, 10) == 0x202020);
    bmp->Clear(0x202020);
    p.Wash(0, 0, 20, 20, 6, 0xFFFFFF, 0x40);
    CHECK(Near(bmp->Px(10, 10), want, 1));
    CHECK(bmp->Px(0, 0) != bmp->Px(10, 10));     // round corner
    }

    // ---- artwork with round corners
    {
    CUiCanvas* art = CUiCanvas::NewL(TSize(20, 20), KUiMode);
    art->Bitmap()->Clear(0xFF0000);
    TUiPainter p(gc, *fonts, 60);
    bmp->Clear(0);
    TMockGcCounts before = gMockGc;
    p.ImageRound(art->Bitmap(), 5, 5, 6);
    CHECK(gMockGc.iBlits == before.iBlits);
    CHECK(bmp->Px(15, 15) == 0xFF0000);
    CHECK(bmp->Px(5, 15) == 0xFF0000 && bmp->Px(15, 5) == 0xFF0000);
    CHECK(bmp->Px(5, 5) != 0xFF0000 && bmp->Px(24, 24) != 0xFF0000);
    CHECK(bmp->Px(4, 15) == 0 && bmp->Px(25, 15) == 0);
    TInt mixed = 0;
    for (TInt y = 5; y < 25; y++) for (TInt x = 5; x < 25; x++)
        { TUint32 c = bmp->Px(x, y); if (c != 0 && c != 0xFF0000) mixed++; }
    CHECK(mixed >= 8);
    // with an origin and partly off the canvas
    UiGcSetOrigin(gc, TPoint(50, 30));
    p.ImageRound(art->Bitmap(), 0, 0, 6);
    CHECK(bmp->Px(55, 35) == 0xFF0000);
    UiGcReset(gc);
    // square: a plain blit
    bmp->Clear(0);
    p.ImageRound(art->Bitmap(), 0, 0, 0);
    CHECK(gMockGc.iBlits == before.iBlits + 1 && bmp->Px(0, 0) == 0xFF0000);
    delete art;
    }

    // ---- lines: a smooth stroke, no gc polylines
    {
    TUiPainter p(gc, *fonts, 60);
    bmp->Clear(0);
    TMockGcCounts before = gMockGc;
    TPoint pts[3] = { TPoint(5, 5), TPoint(35, 5), TPoint(35, 30) };
    p.Lines(pts, 3, 0xFFFFFF, 3);
    CHECK(gMockGc.iPolyLines == before.iPolyLines);
    CHECK(bmp->Px(20, 5) == 0xFFFFFF && bmp->Px(35, 20) == 0xFFFFFF);
    CHECK(bmp->Px(20, 9) == 0 && bmp->Px(20, 20) == 0);
    TPoint tri[3] = { TPoint(5, 35), TPoint(25, 15), TPoint(45, 35) };
    bmp->Clear(0);
    p.Poly(tri, 3, 0xFFFFFF);
    CHECK(gMockGc.iPolygons == before.iPolygons);
    CHECK(bmp->Px(25, 30) == 0xFFFFFF && bmp->Px(5, 20) == 0);
    CHECK(CountMixed(bmp, 0, 0, 60, 40) >= 10);
    }

    // ---- every icon is drawn smooth in one colour, with no gc shapes
    {
    TUiPainter p(gc, *fonts, 60);
    TBool allDrawn = ETrue, allGrey = ETrue, allSoft = ETrue;
    TMockGcCounts before = gMockGc;
    for (TInt ic = EIcPlay; ic <= EIcVideoBox; ic++)
        {
        if (ic == EIcLogo) continue;
        bmp->Clear(0);
        p.Icon(ic, 30, 20, 28, 0xFFFFFF);
        if (CountNonBlack(bmp) < 20) { allDrawn = EFalse; printf("  icon %d: nothing drawn\n", ic); }
        if (CountNotGrey(bmp)) { allGrey = EFalse; printf("  icon %d: off colour\n", ic); }
        if (CountMixed(bmp, 0, 0, 60, 40) < 4) { allSoft = EFalse; printf("  icon %d: hard edges\n", ic); }
        }
    CHECK(allDrawn);
    CHECK(allGrey);
    CHECK(allSoft);
    CHECK(gMockGc.iPolygons == before.iPolygons);
    CHECK(gMockGc.iPolyLines == before.iPolyLines);
    CHECK(gMockGc.iEllipses == before.iEllipses);
    CHECK(gMockGc.iRoundRects == before.iRoundRects);
    // pause: two bars with a gap
    bmp->Clear(0);
    p.Icon(EIcPause, 30, 20, 28, 0xFFFFFF);
    CHECK(bmp->Px(30, 20) == 0);
    CHECK(bmp->Px(30 - 7, 20) == 0xFFFFFF && bmp->Px(30 + 7, 20) == 0xFFFFFF);
    // play: mirror image top to bottom
    bmp->Clear(0);
    p.Icon(EIcPlay, 30, 20, 28, 0xFFFFFF);
    TBool sym = ETrue;
    for (TInt dy = 1; dy < 16; dy++) for (TInt x = 10; x < 50; x++)
        if (!Near(bmp->Px(x, 20 - dy), bmp->Px(x, 20 + dy), 2)) sym = EFalse;
    CHECK(sym);
    // small icons too (sub-pixel shapes)
    bmp->Clear(0);
    p.Icon(EIcHeart, 10, 10, 12, 0xFFFFFF);
    CHECK(CountNonBlack(bmp) >= 20 && CountMixed(bmp, 0, 0, 30, 30) >= 6);
    }

    // ---- shapes gathered into one fill
    {
    TUiPainter p(gc, *fonts, 60);
    bmp->Clear(0);
    yt::AaPath store;
    p.BeginShape(store);
    p.Circle(20, 20, 6, 0xFFFFFF);
    p.Pill(20, 18, 40, 23, 0xFFFFFF);
    CHECK(bmp->Px(20, 15) == 0);             // the circle is not filled yet
    p.EndShape(0xFFFFFF);
    CHECK(bmp->Px(20, 20) == 0xFFFFFF && bmp->Px(35, 20) == 0xFFFFFF);
    CHECK(CountNotGrey(bmp) == 0);
    }

    // ---- no smooth target: the gc's own shapes
    {
    CUiCanvas* c16 = CUiCanvas::NewL(TSize(30, 30), EColor64K);
    TUiPainter p(c16->Gc(), *fonts, 30);
    CHECK(!p.Smooth());
    TMockGcCounts before = gMockGc;
    p.RRect(2, 2, 28, 28, 6, 0xFFFFFF);
    p.Circle(15, 15, 5, 0xFFFFFF);
    p.Icon(EIcPlay, 15, 15, 20, 0xFFFFFF);
    p.Wash(0, 0, 10, 10, 0, 0xFFFFFF, 0x40);
    CHECK(gMockGc.iRoundRects == before.iRoundRects + 1);
    CHECK(gMockGc.iEllipses == before.iEllipses + 1);
    CHECK(gMockGc.iPolygons == before.iPolygons + 1);
    CHECK(c16->Bitmap()->Px(5, 5) != 0);
    delete c16;

    CFbsBitGc loose;           // a gc that is no canvas's
    TUiPainter q(loose, *fonts, 30);
    CHECK(!q.Smooth());
    q.Pill(0, 0, 10, 4, 0xFFFFFF);            // no bitmap: nothing drawn, no crash
    }

    // ---- canvases come and go
    {
    CUiCanvas* a = CUiCanvas::NewL(TSize(8, 8), KUiMode);
    CUiCanvas* b = CUiCanvas::NewL(TSize(8, 8), KUiMode);
    delete a;
    TUiPainter pb(b->Gc(), *fonts, 8);
    CHECK(pb.Smooth());
    pb.Circle(4, 4, 3, 0xFFFFFF);
    CHECK(b->Bitmap()->Px(4, 4) == 0xFFFFFF);
    delete b;
    TUiPainter p(gc, *fonts, 60);
    CHECK(p.Smooth());
    }

    // ---- shapes partly or wholly off the canvas
    {
    TUiPainter p(gc, *fonts, 60);
    bmp->Clear(0);
    p.Pill(-30, -5, 20, 5, 0xFFFFFF);
    p.Circle(58, 38, 10, 0xFFFFFF);
    p.Circle(500, 500, 10, 0xFFFFFF);
    p.RRect(-100, 10, -50, 20, 5, 0xFFFFFF);
    p.Icon(EIcGear, 0, 0, 40, 0xFFFFFF);
    p.Wash(-10, -10, 100, 100, 9, 0xFFFFFF, 10);
    CHECK(bmp->Px(0, 0) != 0);
    }

    // the heap is never locked twice at once, and is left unlocked
    CHECK(bmp->iMaxLocks == 1);
    CHECK(bmp->iLocks == 0);

    // ---- text helpers still work
    {
    TUiPainter p(gc, *fonts, 60);
    _LIT(KLong, "Hello there world");
    TBuf<40> out;
    p.Fit(KLong, 10, 50, EFalse, out);       // 5 px a character: 10 fit
    CHECK(out.Length() <= 10 && out.Length() >= 3);
    CHECK(out[out.Length() - 1] == '.' && out[out.Length() - 2] == '.');
    p.Fit(KLong, 10, 500, EFalse, out);
    CHECK(SameText(out, "Hello there world"));
    TInt before = gMockGc.iTexts;
    p.Text(0, 0, KLong, 0xFFFFFF, 12);
    CHECK(gMockGc.iTexts == before + 1);
    TBuf<8> t;
    UiFmtTime(125, t);
    CHECK(SameText(t, "2:05"));
    HBufC* h = UiFromUtf8L("  hi\x01 there ");
    CHECK(SameText(*h, "hi there"));
    delete h;
    }

    delete fonts;
    delete cv;
    TEST_DONE("gfx");
    }
