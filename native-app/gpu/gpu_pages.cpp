// gpu_pages: the parts of CGpuUi (gpu_ui.h) over the album flow: the library's big headers, the app's
// pages as rows, how they slide, the equaliser, and where the video's picture goes.
#include <e32math.h>
#include "gpu_ui.h"
#include "gpu_log.h"
#include "gpu_math.h"
#include "ui_gfx.h"

const TUint32 KWhite = 0xFFFFFF;
const TUint32 KAmber = KUiAcc;
const TUint32 KGold = 0xE9C46A;            // hi-res
const TReal32 KKindsH = 40;                // the hi-res header's buttons
const TUint32 KGrey = 0x9C9C9C;
const TReal32 KBarH = 68;
const TReal32 KTop = 98;                    // rows start here under a big header and its line
const TReal32 KSelH = 56;                   // the bar with what to do with the chosen songs
const TReal32 KCard = 132, KCardGap = 12, KSideX = 16;
const TInt KCards = 20;

static TReal32 RowH(TInt aKind)
    {
    switch (aKind)
        {
        case EGrTitle: return 46;
        case EGrStrap: return 20;
        case EGrText: return 70;
        case EGrError: return 96;
        case EGrCards: return 192;
        case EGrChips: return 46;
        case EGrLib: return 58;
        case EGrMoods: return 52;
        case EGrRecent: return 46;
        case EGrMore: return 60;
        default: return 54;
        }
    }

static TInt Mod(TInt a, TInt n) { return n > 0 ? ((a % n) + n) % n : 0; }
static TInt Floor(TReal32 v) { TInt i = (TInt)v; return i > v ? i - 1 : i; }

// ------------------------------------------------------------------ a page's rows
// heights again when the page made other rows; the place in it stays
void CGpuUi::Measure(CPageView& v)
    {
    if (!v.iPage) { v.iGen = -1; v.iY.Reset(); return; }
    TInt gen = v.iPage->GpuGen();
    if (gen == v.iGen && v.iY.Count()) return;
    if (v.iSideRow >= 0) { v.iSide[v.iSideRow] = v.iSideS.iPos; v.iSideRow = -1; v.iSideS.iVel = 0; }
    v.iGen = gen;
    v.iY.Reset();
    TInt n = v.iPage->GpuRows();
    TReal32 y = 0;
    TGpuRow r;
    v.iY.Append(0);
    for (TInt i = 0; i < n; i++)
        {
        v.iPage->GpuRow(i, r);
        y += RowH(r.iKind);
        if (v.iY.Append(y) != KErrNone) break;
        }
    while (v.iSide.Count() < n && v.iSide.Append(0) == KErrNone) {}
    }

TReal32 CGpuUi::SideMax(const TGpuRow& r, CPageView& v)
    {
    TReal32 w = iGl->W(), all = 0;
    if (r.iKind == EGrCards) all = KSideX * 2 + Min(KCards, r.iList->Count()) * (KCard + KCardGap) - KCardGap;
    else if (r.iKind == EGrChips)
        {
        TInt on, n = v.iPage->GpuChips(on);
        all = KSideX * 2 - 8;
        for (TInt i = 0; i < n; i++) all += iText->Width(EFSub, v.iPage->GpuChip(i)) + 36;
        }
    return Max((TReal32)0, all - w);
    }

void CGpuUi::Chip(const TDesC& aText, TReal32 x, TReal32 y, TReal32 w, TBool aOn, TReal32 aAlpha, TInt aAct, TInt aArg)
    {
    if (x > iGl->W() || x + w < 0) return;
    TUint32 bg = aOn ? (aAct == ASource ? 0xFFFFFF : KAmber) : 0x2E2E32;       // white: not another mode switch
    iGl->Rect(iGl->White(), x, y, w, 32, bg, bg, aAlpha * (Pressed(aAct, aArg) ? 1 - 0.3f * iPress : 1), 16, 1.4f);
    iText->Draw(EFSub, aText, x + w / 2, y + 16, aOn ? KUiAccInk : 0xEDEDED, aAlpha, w - 12, CGpuText::ECentre);
    Hot(aAct, aArg, x - 4, y - 6, w + 8, 44);
    }

// a picture by its address: "ico:N" is a coloured tile, "loc:" a song's cover, else from the web
void CGpuUi::ArtId(const TDesC8& aId, TUint32 aColor, TReal32 x, TReal32 y, TReal32 s, TReal32 aR, TReal32 aAlpha, TBool aSmall, TBool aWant)
    {
    if (aId.Length() == 5 && aId.Left(4).Compare(_L8("ico:")) == 0)
        {
        static const TInt KGlyph[] = { EIcNote, EIcPerson, EIcLibrary, EIcQueue, EIcShuffle, EIcDl, EIcPlus, EIcHeartOn, EIcClock };
        TInt g = aId[4] - '0';
        if (g < 0 || g > 8) g = 0;
        TUint32 c = aColor ? aColor : 0x6E4310;
        iGl->Rect(iGl->White(), x, y, s, s, c, c, aAlpha, aR, 1.4f);
        iText->Icon(KGlyph[g], s > 80 ? 64 : 22, x + s / 2, y + s / 2, KWhite, 0.92f * aAlpha, s > 80 ? s * 0.42f / 64 : 1);
        return;
        }
    CCover* c = aId.Length() ? iCovers->Get(aId, aWant) : NULL;
    if (c && c->iState == CCover::EFailed) c = NULL;
    Art(c, x, y, s, aR, aAlpha, aSmall);
    }

void CGpuUi::DrawItemRow(const TGpuRow& r, TReal32 x, TReal32 y, TReal32 w, TInt aRow, TInt aNumber, TReal32 aShow)
    {
    const CUiItem& it = *r.iItem;
    const CUiItem* cur = M().Current();
    TBool on = cur && it.IsTrack() && *cur->iId == *it.iId, track = it.IsTrack();
    TInt arg = aRow << 6;
    if (Pressed(APRow, arg)) iGl->Rect(iGl->White(), x + 6, y, w - 12, 53, KWhite, KWhite, 0.09f * iPress * aShow, 6);
    TReal32 tx = x + 70, right = x + w - 18;
    if (aNumber)
        {
        TBuf<12> n;
        n.Num(aNumber);
        iText->Draw(EFSub, n, x + 18, y + 27, on ? KAmber : 0x8A8A8A, aShow);
        tx = x + 48;
        }
    else
        {
        TReal32 round = it.iKind == EKindArtist ? 21 : 4;
        ArtId(*it.iThumb, it.iColor, x + 16, y + 6, 42, round, aShow, ETrue, iWantCovers);
        if (iHotOn && iHot.iAct == APRow && iHot.iArg == arg) { iZoomX = x + 16 + iGl->Shift(); iZoomY = y + 6; iZoomS = 42; }
        }
    if (r.iSel >= 0)
        {
        TReal32 cx = right - 8, cy = y + 27;
        iGl->Rect(iGl->White(), cx - 11, cy - 11, 22, 22, r.iSel ? KAmber : 0x55555A, r.iSel ? KAmber : 0x55555A, aShow, 11, 1.4f);
        if (!r.iSel) iGl->Rect(iGl->White(), cx - 9, cy - 9, 18, 18, 0x101012, 0x101012, aShow, 9, 1.4f);
        else iGl->Rect(iGl->White(), cx - 4, cy - 4, 8, 8, KUiAccInk, KUiAccInk, aShow, 4, 1.4f);
        right -= 30;
        }
    TBuf<48> line;
    TInt pm = track && r.iSel < 0 ? M().VideoLoading(it, line) : -1;      // a video on its way
    if (track && it.iId->Left(3).Compare(_L8("vd:")) == 0) iText->Icon(EIcPlay, 18, x + 37, y + 27, KWhite, 0.9f * aShow);
    if (pm >= 0)
        {
        TBuf<8> pc;
        pc.Format(_L("%d%%"), pm / 10);
        iText->Draw(EFTiny, pc, right, y + 27, KAmber, aShow, 0, CGpuText::ERight);
        right -= 44;
        iGl->Rect(iGl->White(), tx, y + 48, right - tx, 4, 0x4A4A50, 0x4A4A50, aShow, 2, 1);
        if (pm > 10) iGl->Rect(iGl->White(), tx, y + 48, (right - tx) * pm / 1000, 4, KAmber, KAmber, aShow, 2, 1);
        }
    else if (r.iSel < 0 && track && it.iDurSecs > 0)
        {
        TBuf<12> d;
        GpuTime(it.iDurSecs * 1000, d);
        iText->Draw(EFTiny, d, right, y + 27, 0x7E7E82, aShow, 0, CGpuText::ERight);
        right -= iText->Width(EFTiny, d) + 10;
        }
    if (track && it.iId->Left(4).Compare(_L8("loc:")))
        {
        TInt m = M().DownloadMark(it);
        if (m) { iText->Icon(EIcDl, 16, right - 8, y + 27, m == 2 ? KAmber : 0x7E7E82, aShow); right -= 22; }
        }
    if (it.iHires) right -= Badge(right, y + 27, aShow);
    // songs of one album: the artist would only repeat itself
    TPtrC sub(pm >= 0 ? TPtrC(line) : TPtrC(it.iSub->Length() ? *it.iSub : *it.iArtist));
    TReal32 room = right - tx;
    if (aNumber || !sub.Length())
        iText->Draw(on ? EFRowB : EFRow, *it.iTitle, tx, y + 27, on ? KAmber : 0xF2F2F2, aShow, room);
    else
        {
        iText->Draw(on ? EFRowB : EFRow, *it.iTitle, tx, y + 18, on ? KAmber : 0xF2F2F2, aShow, room);
        iText->Draw(EFTiny, sub, tx, y + 38, 0x8C8C90, aShow, room);
        }
    }

void CGpuUi::DrawCards(const TGpuRow& r, TReal32 x, TReal32 y, TInt aRow, TReal32 aShow)
    {
    TInt n = Min(KCards, r.iList->Count());
    for (TInt i = 0; i < n; i++)
        {
        TReal32 cx = x + KSideX + i * (KCard + KCardGap);
        if (cx + KCard < 0) continue;
        if (cx > iGl->W()) break;
        const CUiItem& it = *(*r.iList)[i];
        TInt arg = (aRow << 6) | i;
        TReal32 k = Pressed(APRow, arg) ? 1 - 0.05f * iPress : 1, s = KCard * k, d = (KCard - s) / 2;
        ArtId(*it.iThumb, it.iColor, cx + d, y + 4 + d, s, it.iKind == EKindArtist ? s / 2 : 7, aShow, EFalse, iWantCovers);
        if (iHotOn && iHot.iAct == APRow && iHot.iArg == arg) { iZoomX = cx + iGl->Shift(); iZoomY = y + 4; iZoomS = KCard; }
        iText->Draw(EFSub, *it.iTitle, cx, y + 151, 0xF2F2F2, aShow, KCard);
        iText->Draw(EFTiny, it.iSub->Length() ? *it.iSub : *it.iArtist, cx, y + 170, 0x8C8C90, aShow, KCard);
        Hot(APRow, arg, cx, y, KCard + KCardGap, 188);
        }
    }

// the rows between aTop and aBottom; y0: where the first one is
void CGpuUi::DrawRows(CPageView& v, TInt aFlags, TReal32 x, TReal32 w, TReal32 y0, TReal32 aTop, TReal32 aBottom, TReal32 aShow)
    {
    if (!v.iPage || v.iY.Count() < 1) { DrawSkeleton(x, w, y0, aBottom, aShow); return; }
    TInt n = v.iY.Count() - 1, lo = 0, hi = n;
    while (lo < hi) { TInt m = (lo + hi) / 2; if (y0 + v.iY[m + 1] <= aTop) lo = m + 1; else hi = m; }
    TGpuRow r;
    for (TInt i = lo; i < n; i++)
        {
        TReal32 y = y0 + v.iY[i], h = v.iY[i + 1] - v.iY[i];
        if (y >= aBottom) break;
        v.iPage->GpuRow(i, r);
        TInt arg = i << 6;
        TReal32 hy = Max(y, aTop), hh = Min(y + h, aBottom) - hy;
        TBool p = Pressed(APRow, arg);
        switch (r.iKind)
            {
        case EGrTitle:
            iText->Draw(EFRowB, r.iText, x + 18, y + 27, KWhite, aShow, w - (r.iMore ? 110 : 36));
            if (r.iMore)
                {
                iText->Draw(EFSub, _L("See all"), x + w - 18, y + 27, KAmber, aShow, 0, CGpuText::ERight);
                Hot(APRow, arg, x + w - 100, hy, 100, hh);
                }
            break;
        case EGrStrap: iText->Draw(EFTiny, r.iText, x + 18, y + 12, 0x8C8C90, aShow, w - 36); break;
        case EGrText: case EGrError:
            {
            TPtrC t(r.iText);
            TReal32 ty = y + 20;
            for (TInt k = 0; k < 3 && t.Length(); k++, ty += 19)
                {
                TInt c = iText->Break(EFSub, t, w - 40);
                iText->Draw(EFSub, t.Left(c), x + 20, ty, r.iKind == EGrError ? KUiErr : KGrey, aShow, w - 36);
                t.Set(t.Mid(c));
                }
            if (r.iKind == EGrError) Chip(_L("Try again"), x + 18, y + 56, 104, EFalse, aShow, APRow, arg);
            break;
            }
        case EGrItem:
            if (!r.iItem) break;
            DrawItemRow(r, x, y, w, i, aFlags & EGfNumbers ? i + 1 : 0, aShow);
            Hot(APRow, arg, x, hy, w, hh);
            break;
        case EGrCards: case EGrChips:
            {
            TReal32 side = v.iSideRow == i ? v.iSideS.iPos : v.iSide[i], sx = x - side;
            Hot(APStrip, arg, x, hy, w, hh);
            if (r.iKind == EGrCards) { DrawCards(r, sx, y, i, aShow); break; }
            TInt on = -1, c = v.iPage->GpuChips(on);
            sx += KSideX;
            for (TInt k = 0; k < c && k < 64; k++)
                {
                TReal32 cw = iText->Width(EFSub, v.iPage->GpuChip(k)) + 28;
                Chip(v.iPage->GpuChip(k), sx, y + 7, cw, k == on, aShow, APRow, arg | k);
                sx += cw + 8;
                }
            break;
            }
        case EGrSet:
            {
            if (p) iGl->Rect(iGl->White(), x + 6, y, w - 12, h - 1, KWhite, KWhite, 0.09f * iPress * aShow, 6);
            TReal32 vw = iText->Width(EFRow, r.iText2);
            if (r.iText2.Length() > 22 || vw + iText->Width(EFRow, r.iText) > w - 60)
                {
                iText->Draw(EFRow, r.iText, x + 18, y + 18, 0xF2F2F2, aShow, w - 36);
                iText->Draw(EFTiny, r.iText2, x + 18, y + 38, 0x8C8C90, aShow, w - 36);
                }
            else
                {
                iText->Draw(EFRow, r.iText, x + 18, y + 27, 0xF2F2F2, aShow, w - 36);
                iText->Draw(EFRow, r.iText2, x + w - 18, y + 27, KAmber, aShow, 0, CGpuText::ERight);
                }
            Hot(APRow, arg, x, hy, w, hh);
            break;
            }
        case EGrLib:
            if (p) iGl->Rect(iGl->White(), x + 6, y, w - 12, h - 1, KWhite, KWhite, 0.09f * iPress * aShow, 6);
            iGl->Rect(iGl->White(), x + 16, y + 8, 42, 42, 0x2E2E32, 0x2E2E32, aShow, 6, 1.4f);
            iText->Icon(r.iIcon, 22, x + 37, y + 29, KAmber, aShow);
            iText->Draw(EFRow, r.iText, x + 70, y + (r.iText2.Length() ? 20 : 29), 0xF2F2F2, aShow, w - 88);
            iText->Draw(EFTiny, r.iText2, x + 70, y + 40, 0x8C8C90, aShow, w - 88);
            Hot(APRow, arg, x, hy, w, hh);
            break;
        case EGrMoods:
            {
            TReal32 cw = (w - 42) / 2;
            for (TInt k = 0; k < 2; k++)
                {
                const CUiItem* m = k ? r.iItem2 : r.iItem;
                if (!m) continue;
                TReal32 mx = x + 16 + k * (cw + 10);
                TUint32 mc = m->iColor ? m->iColor : KAmber;
                iGl->Rect(iGl->White(), mx, y + 4, cw, 44, 0x2C2C30, 0x222226, aShow * (Pressed(APRow, arg | k) ? 1 - 0.3f * iPress : 1), 8, 1.4f);
                iGl->Rect(iGl->White(), mx, y + 12, 4, 28, mc, mc, aShow, 2, 1);
                iText->Draw(EFSub, *m->iTitle, mx + 16, y + 26, 0xF2F2F2, aShow, cw - 24);
                Hot(APRow, arg | k, mx, y, cw + 5, 52);
                }
            break;
            }
        case EGrRecent:
            if (p) iGl->Rect(iGl->White(), x + 6, y, w - 12, h - 1, KWhite, KWhite, 0.09f * iPress * aShow, 6);
            iText->Icon(EIcSearch, 18, x + 32, y + 23, 0x8C8C90, aShow);
            iText->Draw(EFRow, r.iText, x + 60, y + 23, 0xF2F2F2, aShow, w - 78);
            Hot(APRow, arg, x, hy, w, hh);
            break;
        case EGrMore:
            iText->Draw(EFSub, r.iMore ? _L("Loading...") : _L("Load more"), x + w / 2, y + 28, KGrey, aShow, 0, CGpuText::ECentre);
            Hot(APRow, arg, x, hy, w, hh);
            if (!r.iMore && iHotOn) iMoreRow = i;       // reached: the next part loads by itself (after the frame)
            break;
        default: DrawSkeleton(x, w, y, y + h, aShow); break;
            }
        }
    }

void CGpuUi::DrawSkeleton(TReal32 x, TReal32 w, TReal32 y, TReal32 aBottom, TReal32 aShow)
    {
    for (TInt i = 0; y < aBottom - 1; y += 54, i++)
        {
        iGl->Rect(iGl->White(), x + 16, y + 6, 42, 42, 0x242428, 0x242428, aShow, 4, 1.4f);
        iGl->Rect(iGl->White(), x + 70, y + 13, w - 130 - 30 * (i % 3), 11, 0x2A2A2E, 0x2A2A2E, aShow, 5, 1.4f);
        iGl->Rect(iGl->White(), x + 70, y + 33, w - 210 - 20 * (i % 2), 9, 0x222226, 0x222226, aShow, 4, 1.4f);
        }
    }

// the end of the scrolling, once the rows are measured; aHead: what scrolls above them
void CGpuUi::Limit(CPageView& v, TReal32 aHead, TReal32 aRoom)
    {
    TReal32 all = v.iY.Count() ? v.iY[v.iY.Count() - 1] : 0;
    TReal32 mx = Max((TReal32)0, aHead + all + 12 - aRoom);
    TGpuRow r;
    // still loading: keep the place, the rows come back
    if (mx < v.iScroll.iMax && v.iPage && v.iPage->GpuRows())
        {
        v.iPage->GpuRow(v.iPage->GpuRows() - 1, r);
        if (r.iKind == EGrSkel) return;
        }
    else if (mx < v.iScroll.iMax && (!v.iPage || !v.iPage->GpuRows())) return;
    v.iScroll.iMax = mx;
    if (v.iScroll.iPos > mx + 300 && !v.iScroll.iHeld) { v.iScroll.iPos = mx; v.iScroll.iVel = 0; }
    }

// what lies below the rows: the bottom bar, the chosen songs' bar
TReal32 CGpuUi::PageEnd(TInt aFlags) const
    {
    TReal32 keys = iKbLive ? KeysH() * iKb : 0;
    return iGl->H() - Max(keys, M().Current() ? KBarH : (TReal32)0) - (aFlags & EGfSelect ? KSelH : 0);
    }

void CGpuUi::DrawFast(CPageView& v, TInt aFlags, TReal32 aTop, TReal32 aEnd)
    {
    // a long list: a bar to hold, with the letter of the name it is at
    TReal32 room = aEnd - aTop;
    if (v.iScroll.iMax < room * 4 || !iHotOn) return;
    TReal32 w = iGl->W(), a = iFast;
    if (a <= 0.01f) return;
    TReal32 y = aTop + 4 + Clamp01(v.iScroll.iPos / v.iScroll.iMax) * (room - 56);
    TBool held = iGrab == GFast;
    iGl->Rect(iGl->White(), w - (held ? 9 : 7), y, held ? 6 : 4, 48, held ? KAmber : 0xB0B0B4, held ? KAmber : 0xB0B0B4, a, 2);
    if (a > 0.4f) Hot(APFast, 0, w - 34, y - 16, 34, 80);
    if (!held || !(aFlags & EGfLetters)) return;
    TInt lo = 0, n = v.iY.Count() - 1;
    while (lo < n - 1 && v.iY[lo + 1] <= v.iScroll.iPos) lo++;
    TGpuRow r;
    v.iPage->GpuRow(lo, r);
    if (!r.iItem || !r.iItem->iTitle->Length()) return;
    TBuf<1> c(r.iItem->iTitle->Left(1));
    c.UpperCase();
    iGl->Rect(iGl->White(), w - 92, y - 6, 56, 56, 0x3A3A3E, 0x303034, 0.96f, 28, 1.4f);
    iText->Draw(EFHead, c, w - 64, y + 22, KAmber, 1, 0, CGpuText::ECentre);
    }

// chosen songs: what to do with them
void CGpuUi::DrawSelectBar(TInt aFlags)
    {
    TReal32 w = iGl->W(), y = PageEnd(aFlags);
    iGl->Rect(iGl->White(), 0, y, w, KSelH, 0x2E2414, 0x241C10, 1, 0, 0.01f);
    static const TInt KOp[] = { EBulkQueue, EBulkPlaylist, EBulkDownload };
    TInt n = aFlags & EGfNoDl ? 2 : 3;
    for (TInt i = 0; i < n; i++)
        {
        TPtrC t(i == 0 ? _L("+ Queue") : (i == 1 ? _L("+ Playlist") : _L("Download")));
        TReal32 cw = w / n;
        iText->Draw(EFRowB, t, cw * i + cw / 2, y + 27, KAmber, Pressed(APBulk, KOp[i]) ? 1 - 0.5f * iPress : 1, cw - 10, CGpuText::ECentre);
        Hot(APBulk, KOp[i], cw * i, y, cw, KSelH);
        }
    }

// ------------------------------------------------------------------ a page with a big title
void CGpuUi::DrawPlainPage(CPageView& v)
    {
    TReal32 w = iGl->W();
    TGpuHead h;
    h.iFlags = 0;
    v.iPage->GpuHead(h);
    iGl->Rect(iGl->White(), 0, 0, w, iGl->H(), 0x141416, 0x0A0A0B, 1, 0, 0.01f);
    TReal32 top = h.iLine.Length() || (h.iFlags & (EGfQuery | EGfSort)) ? KTop : 68, end = PageEnd(h.iFlags);
    Measure(v);
    Limit(v, 0, end - top);
    Hot(APage, 0, 0, top, w, end - top);
    iGl->Clip(0, top, w, end - top);
    DrawRows(v, h.iFlags, 0, w, top - v.iScroll.iPos, top, end, 1);
    iGl->NoClip();
    DrawFast(v, h.iFlags, top, end);
    Btn(EIcBack, 22, 24, 37, KWhite, 1, APBack);
    TBool sel = h.iFlags & EGfSelect;
    TReal32 right = sel ? 80 : (h.iFlags & EGfShuffle ? 56 : 20);
    iText->Draw(EFHead, h.iTitle, 50, 37, KWhite, 1, w - 50 - right);
    if (sel)
        {
        iText->Draw(EFRow, _L("All"), w - 20, 38, KAmber, 1, 0, CGpuText::ERight);
        Hot(APSelAll, 0, w - 70, 14, 70, 46);
        DrawSelectBar(h.iFlags);
        }
    else if (h.iFlags & EGfShuffle) Btn(EIcShuffle, 22, w - 26, 37, KWhite, 1, APShuffle);
    DrawLine(h, 0, w - 24);
    }

// the line under the title: how many and in which order, or what was searched for
void CGpuUi::DrawLine(const TGpuHead& h, TReal32 x, TReal32 aRoom, TReal32 aY)
    {
    if (h.iFlags & EGfQuery)
        {
        TReal32 w = iGl->W();
        iGl->Rect(iGl->White(), 14, 62, w - 28, 32, 0x2A2A2E, 0x2A2A2E, Pressed(APQuery, 0) ? 1 - 0.3f * iPress : 1, 16, 1.4f);
        iText->Icon(EIcSearch, 18, 32, 78, KGrey, 1);
        TBool on = iKbTo > 0 && iKbLive;
        DrawTyped(h.iLine, _L("Songs, artists, albums"), 50, 78, w - 96, on);
        Hot(APQuery, 0, 0, 58, w, 40);
        if (on && h.iLine.Length()) Btn(EIcClose, 16, w - 30, 78, KGrey, 1, AKbClear, 22, 20);
        return;
        }
    if (!h.iLine.Length()) return;
    TBool sort = (h.iFlags & EGfSort) && !(h.iFlags & EGfSelect);
    TReal32 a = Pressed(APSort, 0) ? 1 - 0.5f * iPress : 1;
    iText->Draw(EFSub, h.iLine, x + 18, aY, sort ? 0xC4C4C8 : KGrey, a, aRoom - 24);
    if (!sort) return;
    TReal32 tw = Min(iText->Width(EFSub, h.iLine), aRoom - 24);
    iText->Icon(EIcDown, 16, x + 30 + tw, aY + 1, KGrey, a);
    Hot(APSort, 0, x, aY - 18, Min(aRoom, tw + 60), 36);
    }

TReal32 CGpuUi::Badge(TReal32 aRight, TReal32 aY, TReal32 aAlpha)
    {
    TReal32 w = iText->Width(EFTiny, _L("Hi-Res")) + 12;
    iGl->Rect(iGl->White(), aRight - w, aY - 10, w, 20, KGold, KGold, 0.2f * aAlpha, 5, 1.4f);
    iText->Draw(EFTiny, _L("Hi-Res"), aRight - w / 2, aY, KGold, aAlpha, 0, CGpuText::ECentre);
    return w + 8;
    }

// ------------------------------------------------------------------ a page with a big cover, like an album
void CGpuUi::DrawHeadPage(CPageView& v, TReal32 aOpen)
    {
    TReal32 w = iGl->W(), hh = iGl->H(), dx = iGl->Shift();
    TBool land = Land(), zoom = v.iZs > 0;
    TGpuHead h;
    h.iFlags = 0;
    v.iPage->GpuHead(h);
    TReal32 show = zoom ? Clamp01(aOpen * 1.8f - 0.8f) : 1, dy = zoom ? 18 * (1 - aOpen) : 0;
    TBool ico = h.iCover.Left(4).Compare(_L8("ico:")) == 0;
    CCover* c = h.iCover.Length() && !ico ? iCovers->Get(h.iCover, ETrue) : NULL;
    TUint32 tint = c && c->iTint ? c->iTint : (ico ? 0x4A3210 : 0x2A2A2E);
    iGl->Rect(iGl->White(), 0, 0, w, hh, 0, 0, zoom ? aOpen : 1, 0, 0.01f);
    iGl->Rect(iGl->White(), 0, 0, w, hh * 0.72f, tint, 0, zoom ? aOpen : 1, 0, 0.01f);
    Measure(v);
    TReal32 end = PageEnd(h.iFlags), up = v.iScroll.iPos * aOpen;
    TReal32 rx = land ? 290 : 0, rw = w - rx, s = iAs, x = iAx, y = iAy - (land ? 0 : up);
    Hot(APage, 0, 0, 0, w, end);
    // the words under the cover
    TReal32 nx = land ? iAx + iAs / 2 : w / 2, nw = land ? 250 : w - 40, ny = 270 - (land ? 0 : up) + dy, ny0 = ny;
    TInt cut = iText->Break(EFTitle, h.iTitle, nw);
    iText->Draw(EFTitle, h.iTitle.Left(cut), nx, ny, KWhite, show, nw, CGpuText::ECentre);
    if (cut < h.iTitle.Length() && !land)
        {
        ny += 23;
        iText->Draw(EFTitle, h.iTitle.Mid(cut), nx, ny, KWhite, show, nw, CGpuText::ECentre);
        }
    if (h.iArtist.Length())
        {
        ny += 24;
        iText->Draw(EFRow, h.iArtist, nx, ny, KAmber, Pressed(APArtist, 0) ? show * (1 - 0.4f * iPress) : show, nw, CGpuText::ECentre);
        Hot(APArtist, 0, nx - 90, ny - 13, 180, 26);
        }
    if (h.iLine.Length())
        {
        ny += 23;
        iText->Draw(EFSub, h.iLine, nx, ny, 0xA8A8AC, Pressed(APSort, 0) ? show * (1 - 0.4f * iPress) : show, nw, CGpuText::ECentre);
        if ((h.iFlags & EGfSort) && !(h.iFlags & EGfSelect)) Hot(APSort, 0, nx - 110, ny - 12, 220, 28);
        }
    TReal32 head = 270 + (ny - ny0) + 22, top = 0;
    if (land) { head = 14; }
    Limit(v, head, end);
    iGl->Clip(rx, top, rw, end - top);
    DrawRows(v, h.iFlags, rx, rw, head + dy - up, top, end, show);
    iGl->NoClip();
    if (!land) DrawFast(v, h.iFlags, 60, end);
    // the cover last: on its way from the row it was in, it lies over everything
    TReal32 cx = x, cy = y, cs = s, r = h.iFlags & EGfRound ? s / 2 : 9;
    if (zoom && aOpen < 1)
        {
        cx = Mix(v.iZx, x, aOpen) - dx; cy = Mix(v.iZy, y, aOpen); cs = Mix(v.iZs, s, aOpen);
        r = h.iFlags & EGfRound ? cs / 2 : Mix(4, 9, aOpen);
        }
    if (cy + cs > 0)
        {
        if (!(h.iFlags & EGfRound)) iGl->Shadow(cx, cy + 5, cs, cs, 22, 0.62f * aOpen);
        ArtId(h.iCover, 0, cx, cy, cs, r, 1, cs < 60, ETrue);
        }
    Btn(EIcBack, 22, 24, 35, KWhite, show, APBack);
    if (h.iFlags & EGfSelect)
        {
        if (up > 220 && !land)
            {
            iGl->Rect(iGl->White(), w / 2 - 70, 19, 140, 32, 0x2E2414, 0x2E2414, 0.95f, 16, 1.4f);
            iText->Draw(EFSub, h.iTitle, w / 2, 35, KWhite, 1, 130, CGpuText::ECentre);
            }
        iText->Draw(EFRow, _L("All"), land ? 287 : w - 20, 36, KAmber, 1, 0, CGpuText::ERight);
        Hot(APSelAll, 0, land ? 240 : w - 70, 12, 60, 46);
        DrawSelectBar(h.iFlags);
        }
    else if (h.iFlags & EGfShuffle) Btn(EIcShuffle, 22, land ? 274 : w - 26, 35, KWhite, show, APShuffle);
    }

// ------------------------------------------------------------------ the library: big headers side by side
CPageView* CGpuUi::PivotView(TInt aI)
    {
    if (aI < 0 || aI >= KPivotMax) return NULL;
    if (!iPvV[aI]) iPvV[aI] = new CPageView(NULL);
    CPageView* v = iPvV[aI];
    if (!v) return NULL;
    MGpuPage* p = iHost.GpuPivotPage(aI);
    if (p != v->iPage) { v->iPage = p; v->iGen = -1; }
    return v;
    }

void CGpuUi::DrawLibrary()
    {
    TReal32 w = iGl->W(), dx = iGl->Shift(), end = PageEnd(0);
    TInt n = iHost.GpuPivots(), base = Floor(iPv);
    TReal32 f = iPv - base;
    iGl->Rect(iGl->White(), 0, 0, w, iGl->H(), 0x141416, 0x0A0A0B, 1, 0, 0.01f);
    TBool hot = iHotOn;
    TGpuHead h;
    TInt flags = 0;
    TInt at = Mod((TInt)(iPvTo < 0 ? iPvTo - 0.5f : iPvTo + 0.5f), n);
    for (TInt k = 0; k < 2; k++)
        {
        if (k && f < 0.0005f) break;
        TInt i = Mod(base + k, n);
        CPageView* v = PivotView(i);
        if (!v) continue;
        iGl->SetShift(dx + (k - f) * w);
        iHotOn = hot && i == at;
        h.iFlags = 0;
        h.iLine.Set(KNullDesC);
        if (v->iPage) v->iPage->GpuHead(h);
        TReal32 e = PageEnd(h.iFlags), kinds = h.iFlags & EGfHires ? KKindsH : 0, top = kinds + (h.iLine.Length() || kinds ? KTop : 66);
        Measure(*v);
        Limit(*v, 0, e - top);
        Hot(APage, 0, 0, top, w, e - top);
        iGl->Clip(0, top, w, e - top);
        DrawRows(*v, h.iFlags, 0, w, top - v->iScroll.iPos, top, e, 1);
        iGl->NoClip();
        if (f < 0.0005f && v->iPage) DrawFast(*v, h.iFlags, top, e);
        DrawLine(h, 0, w - 60, 78 + kinds);
        if (kinds)
            {
            TBool was = iHotOn;
            if (h.iFlags & EGfSelect) iHotOn = EFalse;
            TReal32 x = 14;
            for (TInt c = 0; c < 4; c++)
                {
                TPtrC t(c == 0 ? _L("Songs") : (c == 1 ? _L("Albums") : (c == 2 ? _L("Artists") : _L("Languages"))));
                TReal32 cw = iText->Width(EFSub, t) + 24;
                Chip(t, x, 64, cw, c == h.iKind, h.iFlags & EGfSelect ? 0.4f : 1, APHires, c);
                x += cw + 7;
                }
            iHotOn = was;
            }
        if (i == at) flags = h.iFlags;
        }
    iGl->SetShift(dx);
    iHotOn = hot;
    if (flags & EGfSelect)
        {
        // choosing songs: the header says how many
        CPageView* v = PivotView(at);
        v->iPage->GpuHead(h);
        Btn(EIcBack, 22, 24, 37, KWhite, 1, APBack);
        iText->Draw(EFHead, h.iTitle, 50, 37, KWhite, 1, w - 130);
        iText->Draw(EFRow, _L("All"), w - 20, 38, KAmber, 1, 0, CGpuText::ERight);
        Hot(APSelAll, 0, w - 70, 14, 70, 46);
        DrawSelectBar(flags);
        return;
        }
    Hot(APHead, 0, 0, 0, w, 60);
    Btn(EIcBack, 22, 24, 37, KWhite, 1, APBack);
    TReal32 limit = w - 92, x = 50;
    TBuf<24> name;
    iHost.GpuPivotName(Mod(base, n), name);
    if (name.Length()) { TBuf<1> c(name.Left(1)); c.UpperCase(); name[0] = c[0]; }
    TBool gold = name == _L("Hi-res");
    if (gold) name[3] = 'R';
    iGl->Clip(42, 0, limit - 42, 62);
    iText->Draw(EFHead, name, x, 37, gold ? KGold : KWhite, 1);       // a page of its own: the tiles lead to the others
    iGl->NoClip();
    Btn(EIcSearch, 22, w - 66, 38, KWhite, 1, ASearch, 21);
    Btn(EIcMore, 22, w - 24, 38, KWhite, 1, AAppMenu, 21);
    if (flags & EGfShuffle) Btn(EIcShuffle, 20, w - 26, flags & EGfHires ? 78 + KKindsH : 78, KWhite, 0.9f, APShuffle, 24, 19);
    }

// everything on the phone on one page: no scrolling, no swiping
void CGpuUi::DrawTiles()
    {
    TReal32 w = iGl->W(), end = PageEnd(0);
    TBool land = Land();
    iGl->Rect(iGl->White(), 0, 0, w, iGl->H(), 0x141416, 0x0A0A0B, 1, 0, 0.01f);
    TopRow(land ? 26 : 34, 1, ETrue);
    const TReal32 KGap = 8;
    TReal32 y0 = land ? 58 : 66, room = end - y0 - 8, small = land ? 0 : Min(room * 0.18f, (TReal32)72);
    TInt cols = land ? 5 : 2, rows = land ? 2 : 3;
    TReal32 hh = Min((room - small - KGap * (land ? 1 : 3)) / rows, (TReal32)112);
    TInt pm = M().VideoNow(NULL);
    for (TInt i = 0; i < EGtCount; i++)
        {
        TBool low = !land && i >= 6;                // the last three: a row of smaller ones
        TInt c = low ? 3 : cols, col = low ? i - 6 : i % cols, row = low ? 3 : i / cols;
        TReal32 tw = (w - 28 - (c - 1) * KGap) / c, th = low ? small : hh;
        TReal32 x = 14 + col * (tw + KGap), y = y0 + row * (hh + KGap);
        TUint32 a = 0x232328, b = 0x1B1B1F, fg = KWhite, sub = 0xA5A5A8;
        if (i == EGtSongs) { a = 0x1FA2A6; b = 0x0B3B50; sub = 0xD5EEF0; }
        else if (i == EGtVideos) { a = 0x4A6B86; b = 0x26425E; sub = 0xD0DDE8; }
        else if (i == EGtHires) { a = 0x46360F; b = 0x30240C; fg = KGold; sub = 0xD8B56A; }
        iGl->Rect(iGl->White(), x, y, tw, th, a, b, Pressed(ATile, i) ? 1 - 0.35f * iPress : 1, 9, 1.4f);
        TBuf<24> name;
        TBuf<32> t;
        iHost.GpuTile(i, name, t);
        TBool bar = i == EGtVideos && pm >= 0;      // one is on its way
        if (bar) t.Format(_L("downloading %d%%"), pm / 10);
        TReal32 mid = t.Length() ? y + 24 : y + th / 2;
        iText->Draw(low ? EFRow : EFTitle, name, x + 12, low && t.Length() ? y + th / 2 - 10 : mid, fg, 1, tw - 16);
        if (t.Length()) iText->Draw(EFSub, t, x + 12, low ? y + th / 2 + 12 : y + 48, sub, 1, tw - 16);
        if (bar)
            {
            iGl->Rect(iGl->White(), x + 12, y + th - 14, tw - 24, 4, 0, 0, 0.35f, 2, 1);
            if (pm > 10) iGl->Rect(iGl->White(), x + 12, y + th - 14, (tw - 24) * pm / 1000, 4, KAmber, KAmber, 1, 2, 1);
            }
        Hot(ATile, i, x - KGap / 2, y - KGap / 2, tw + KGap, th + KGap);
        }
    }

// ------------------------------------------------------------------ levels: 0 the flow, then what lies over it
CPageView* CGpuUi::TopView()
    {
    if (iNavTo <= 0 || iNavTo > iLev.Count()) return NULL;
    CPageView* v = iLev[iNavTo - 1];
    if (v != iLibLev) return v;
    return PivotView(Mod(Floor(iPvTo + 0.5f), iHost.GpuPivots()));
    }

void CGpuUi::DrawLevel(TInt aLevel, TReal32 aOpen)
    {
    CPageView* v = iLev[aLevel - 1];
    if (v == iLibLev) { DrawLibrary(); return; }
    if (v == iTileLev) { DrawTiles(); return; }
    TGpuHead h;
    h.iFlags = 0;
    v->iPage->GpuHead(h);
    if (h.iFlags & EGfHead) DrawHeadPage(*v, aOpen);
    else DrawPlainPage(*v);
    }

void CGpuUi::DrawLevels(TReal32 aDt)
    {
    TReal32 w = iGl->W();
    TInt lo = Min(Max(0, Floor(iNav + 0.0002f)), iLev.Count());
    TReal32 f = Clamp01(iNav - lo);
    if (lo >= iLev.Count() || f < 0.0004f) f = 0;
    CPageView* up = f > 0 ? iLev[lo] : NULL;
    TBool zoom = up && up->iZs > 0;
    iWantCovers = ETrue;
    CPageView* top = TopView();
    if (top && Abs(top->iScroll.iVel) > 1400) iWantCovers = EFalse;       // rows that only fly past
    if (iGrab == GFast) iWantCovers = EFalse;
    iHotOn = lo == iNavTo;
    iGl->SetShift(up && !zoom ? -0.25f * w * f : 0);
    if (lo == 0)
        {
        TReal32 open = Clamp01(iOpen);
        if (open < 1) DrawFlow(aDt, open);
        DrawAlbum(open);
        }
    else DrawLevel(lo, 1);
    if (up)
        {
        iGl->SetShift(0);
        iHotOn = lo + 1 == iNavTo;
        if (!zoom) iGl->Rect(iGl->White(), 0, 0, w, iGl->H(), 0, 0, 0.55f * f, 0, 0.01f);
        iGl->SetShift(zoom ? 0 : w * (1 - f));
        DrawLevel(lo + 1, zoom ? f : 1);
        iGl->SetShift(0);
        }
    iHotOn = ETrue;
    }

void CGpuUi::Purge()
    {
    // what slid away goes for good
    while (iLev.Count() > iNavTo)
        {
        CPageView* v = iLev[iLev.Count() - 1];
        iLev.Remove(iLev.Count() - 1);
        if (v == iLibLev) iLibLev = NULL;
        if (v == iTileLev) iTileLev = NULL;
        MGpuPage* p = v->iPage;
        delete v;
        if (p) iHost.GpuGone(p);
        }
    }

// a page that still slides away goes now: the same one may be asked for again meanwhile
void CGpuUi::DropLeaving()
    {
    if (iNav > iNavTo) iNav = iNavTo;
    Purge();
    }

void CGpuUi::AddLevel(CPageView* v, TBool aSlide)
    {
    if (!v) return;
    if (iKbLive) HideKeys();
    DropLeaving();
    if (iLev.Append(v) != KErrNone) { if (iLibLev == v) iLibLev = NULL; if (iTileLev == v) iTileLev = NULL; delete v; return; }
    iNavTo = iLev.Count();
    iNavVel = 0;
    if (!aSlide) iNav = iNavTo;
    LetGo();
    iZoomS = 0;
    iIdle = ETrue;
    Kick();
    }

void CGpuUi::ShowLibrary(TInt aPivot, TBool aSlide)
    {
    DropLeaving();
    if (iLibLev) return;
    iPv = iPvTo = aPivot;
    iPvVel = 0;
    CPageView* v = new CPageView(NULL);
    iLibLev = v;
    AddLevel(v, aSlide);
    }

void CGpuUi::ShowTiles(TBool aSlide)
    {
    DropLeaving();
    if (iTileLev) return;
    CPageView* v = new CPageView(NULL);
    iTileLev = v;
    AddLevel(v, aSlide);
    }

void CGpuUi::Push(MGpuPage* aPage, TBool aSlide)
    {
    CPageView* v = new CPageView(aPage);
    if (v && aSlide && iZoomS > 0)
        {
        // the cover that was tapped grows into the new page's
        TGpuHead h;
        h.iFlags = 0;
        aPage->GpuHead(h);
        if ((h.iFlags & EGfHead) && h.iCover.Length()) { v->iZx = iZoomX; v->iZy = iZoomY; v->iZs = iZoomS; }
        }
    AddLevel(v, aSlide);
    }

void CGpuUi::Pop()
    {
    if (iNavTo <= 0) return;
    if (iKbLive) HideKeys();
    iNavTo--;
    LetGo();
    Kick();
    }

void CGpuUi::PivotsChanged()
    {
    // other headers: stay on the same one, or go to the first
    TInt n = iHost.GpuPivots(), at = Mod(Floor(iPvTo + 0.5f), Max(1, iPvN));
    if (n != iPvN)
        {
        iPvN = n;
        iPv = iPvTo = at < n ? at : 0;
        iPvVel = 0;
        }
    iIdle = ETrue;
    Kick();
    }

// ------------------------------------------------------------------ equaliser
void CGpuUi::ShowEq() { iEqTo = 1; iEqVel = 0; Kick(); }

void CGpuUi::DrawEq()
    {
    if (iEqP <= 0) return;
    TUiEq e;
    if (!M().Eq(e)) { iEqTo = 0; return; }
    TReal32 w = iGl->W(), h = iGl->H(), oy = (1 - iEqP) * h;
    TBool land = Land();
    iGl->Rect(iGl->White(), 0, 0, w, h, 0, 0, 0.6f * iEqP, 0, 0.01f);
    iGl->Rect(iGl->White(), 0, oy, w, h + 20, 0x1C1C1F, 0x0C0C0E, 1, 0, 0.01f);
    Hot(ADead, 0, 0, 0, w, h);
    Btn(EIcBack, 22, 24, oy + 37, KWhite, 1, AEqBack);
    iText->Draw(EFHead, _L("equaliser"), 50, oy + 37, KWhite, 1, w - 150);
    Switch(w - 66, oy + 24, e.iOn, AEqOn);
    // the ready-made sounds
    const RPointerArray<HBufC>* names = NULL;
    M().Strings(EStrEqPresets, names);
    Hot(AEqStrip, 0, 0, oy + 62, w, 46);
    TReal32 x = 16 - iEqChips.iPos, all = 32;
    for (TInt i = 0; names && i < names->Count(); i++)
        {
        TReal32 cw = iText->Width(EFSub, *(*names)[i]) + 28;
        Chip(*(*names)[i], x, oy + 68, cw, i == e.iPreset, e.iOn ? 1 : 0.55f, AEqPreset, i);
        x += cw + 8;
        all += cw + 8;
        }
    iEqChips.iMax = Max((TReal32)0, all - 8 - w);
    // the bands
    TReal32 y1 = oy + (land ? 132 : 150), y2 = oy + (land ? h - 78 : h - 252), mid = (y1 + y2) / 2, a = e.iOn ? 1 : 0.5f;
    TReal32 bx = land ? 330 : w, step = (bx - 24) / KUiEqBands;
    iEqY1 = y1 - oy; iEqY2 = y2 - oy;
    iGl->Rect(iGl->White(), 14, mid - 0.5f, bx - 28, 1, KWhite, KWhite, 0.14f, 0, 0.01f);
    for (TInt i = 0; i < KUiEqBands; i++)
        {
        TReal32 cx = 12 + step * (i + 0.5f);
        TReal32 v = iGrab == GEqBand && iEqBand == i ? iEqVal : (TReal32)e.iLevel[i] / Max(1, e.iMaxMb);
        TReal32 ky = mid - Lim(v, -1, 1) * (y2 - y1) / 2;
        TBool on = iGrab == GEqBand && iEqBand == i;
        iGl->Rect(iGl->White(), cx - 2, y1, 4, y2 - y1, KWhite, KWhite, 0.2f, 2);
        iGl->Rect(iGl->White(), cx - 2, Min(ky, mid), 4, Max((TReal32)1, Abs(ky - mid)), KAmber, KAmber, a, 2);
        TReal32 r = on ? 13 : 10;
        iGl->Rect(iGl->White(), cx - r, ky - r, r * 2, r * 2, on ? KAmber : KWhite, on ? KAmber : KWhite, e.iOn ? 1 : 0.7f, r, 1.4f);
        TBuf<12> t;
        if (e.iHz[i] >= 1000) t.Format(_L("%dk"), (e.iHz[i] + 500) / 1000);
        else t.Num(e.iHz[i]);
        iText->Draw(EFTiny, t, cx, y2 + 22, 0x8C8C90, 1, 0, CGpuText::ECentre);
        if (on || e.iLevel[i])
            {
            TInt db = (TInt)(v * e.iMaxMb / 100 + (v < 0 ? -0.5f : 0.5f));
            t.Format(db > 0 ? _L("+%d") : _L("%d"), db);
            iText->Draw(EFTiny, t, cx, y1 - 18, on ? KAmber : 0xB8B8BC, a, 0, CGpuText::ECentre);
            }
        Hot(AEqBand, i, cx - step / 2, y1 - 14, step, y2 - y1 + 28);
        }
    // the effects
    TReal32 ex = land ? 350 : 18, er = w - 18, ey = land ? oy + 136 : y2 + 54;
    TInt has = e.iHas < 0 ? 0xF : e.iHas;
    if (has & EUiEqBass)
        {
        iText->Draw(EFRow, _L("Bass boost"), ex, ey, 0xF2F2F2, 1);
        Switch(er - 48, ey - 13, e.iBass, AEqBass);
        ey += 42;
        }
    if (has & EUiEqLoud)
        {
        iText->Draw(EFRow, _L("Loudness"), ex, ey, 0xF2F2F2, 1);
        Switch(er - 48, ey - 13, e.iLoud, AEqLoud);
        ey += 42;
        }
    if (has & EUiEqWide)
        {
        iText->Draw(EFRow, _L("Wide stereo"), ex, ey, 0xF2F2F2, 1);
        iEqX1 = ex + 118; iEqX2 = er - 4;
        Slider(iEqX1, iEqX2, ey, iGrab == GEqWide ? iEqVal : e.iWide / 100.0f, 0, iGrab == GEqWide ? 1 : 0);
        Hot(AEqWide, 0, iEqX1 - 14, ey - 20, iEqX2 - iEqX1 + 28, 40);
        ey += 42;
        }
    iText->Draw(EFRow, _L("Reset"), ex, ey, KAmber, Pressed(AEqReset, 0) ? 1 - 0.4f * iPress : 1);
    Hot(AEqReset, 0, ex - 18, ey - 20, 110, 40);
    }

void CGpuUi::Switch(TReal32 x, TReal32 y, TBool aOn, TInt aAct)
    {
    TUint32 c = aOn ? KAmber : 0x4A4A50;
    iGl->Rect(iGl->White(), x, y, 48, 26, c, c, 1, 13, 1.4f);
    iGl->Rect(iGl->White(), aOn ? x + 25 : x + 3, y + 3, 20, 20, KWhite, KWhite, 1, 10, 1.4f);
    Hot(aAct, 0, x - 14, y - 9, 76, 44);
    }

void CGpuUi::EqDrag(const TPoint& p)
    {
    TUiEq e;
    if (!M().Eq(e)) return;
    if (iGrab == GEqBand)
        {
        TReal32 mid = (iEqY1 + iEqY2) / 2;
        iEqVal = Lim((mid - p.iY) / ((iEqY2 - iEqY1) / 2), -1, 1);
        if (Abs(iEqVal) < 0.05f) iEqVal = 0;            // rests at zero
        M().SetEq(EEqSetBand, iEqBand, (TInt)(iEqVal * e.iMaxMb));
        }
    else
        {
        iEqVal = Clamp01((p.iX - iEqX1) / (iEqX2 - iEqX1));
        M().SetEq(EEqSetWide, 1, (TInt)(iEqVal * 100 + 0.5f));
        }
    }

// ------------------------------------------------------------------ video
const TInt KSkipUs = 800000;                // how long further taps add up
_LIT(KPlus, "+");
_LIT(KMinus, "-");

// layout pixels to a place on the screen, turned with the phone
TRect CGpuUi::OnScreen(TReal32 x, TReal32 y, TReal32 w, TReal32 h) const
    {
    TInt pw = Size().iWidth, ph = Size().iHeight;
    if (iGl->Turn() == 1) return TRect(TPoint((TInt)(pw - y - h), (TInt)x), TSize((TInt)h, (TInt)w));
    if (iGl->Turn() == 2) return TRect(TPoint((TInt)y, (TInt)(ph - x - w)), TSize((TInt)h, (TInt)w));
    return TRect(TPoint((TInt)x, (TInt)y + (iReal ? 0 : iTop)), TSize((TInt)w, (TInt)h));
    }

// the picture is a window of its own behind this one: Picture() leaves a hole where it stands still
void CGpuUi::PlaceVideo()
    {
    if (!M().VideoBar()) { iVideo = TRect(); return; }
    TRect r;
    if (iEqP <= 0 && iTurn == iWantTurn && WantReal() == iReal && M().PlayState() != EUiLoading)
        {
        if (iP >= 1 && iGrab != GSheet && iGrab != GCover && Abs(iCoverDx) < 0.5f)
            {
            if (Land()) r = OnScreen(0, 0, iGl->W(), iGl->H());
            else if (iL <= 0) r = OnScreen(0, VideoTop(), iGl->W(), (TReal32)(iGl->W() * 9 / 16));
            else if (iL >= 1) r = OnScreen(16, 72, 70, 39);
            }
        else if (iP <= 0 && iGrab != GSheet && iBarShows) r = OnScreen(iBarX + 6, iGl->H() - 56, 78, 44);
        }
    if (r == iVideo) return;
    iVideo = r;
    M().PlaceVideoBar(r, iGl->Turn());
    Window().SetOrdinalPosition(0);
    }

void CGpuUi::Picture(TReal32 x, TReal32 y, TReal32 w, TReal32 h)
    {
    if (iVideo.IsEmpty()) iGl->Rect(iGl->White(), x, y, w, h, 0, 0, 1, 0, 0.01f);
    else iGl->Cut(x, y, w, h);
    }

TReal32 CGpuUi::VideoTop() const
    {
    TReal32 s = Min((TReal32)iGl->W() - 60, (TReal32)iGl->H() - 360);
    return (TInt)(61 + (s - iGl->W() * 9 / 16) / 2);
    }

// two choices side by side, the chosen one filled; a tap on a half gives its number
void CGpuUi::Seg(TReal32 x, TReal32 y, const TDesC& a1, const TDesC& a2, TInt aOn, TReal32 aAlpha, TInt aAct)
    {
    iGl->Rect(iGl->White(), x, y, 148, 32, 0x242428, 0x242428, aAlpha * (aAct == AAv ? 0.75f : 1), 16, 1.4f);
    for (TInt i = 0; i < 2; i++)
        {
        TReal32 a = aAlpha * (Pressed(aAct, i) ? 1 - 0.3f * iPress : 1);
        if (i == aOn) iGl->Rect(iGl->White(), x + i * 74, y, 74, 32, KAmber, KAmber, a, 16, 1.4f);
        iText->Draw(EFSub, i ? a2 : a1, x + 37 + i * 74, y + 16, i == aOn ? KUiAccInk : 0xC4C4C8, a, 0, CGpuText::ECentre);
        if (aAlpha > 0.8f) Hot(aAct, i, x - 6 + i * 80, y - 6, 80, 42);
        }
    }

// the row on top of the cover flow and of the tiles: the same places on both, so one spot switches there and back
void CGpuUi::TopRow(TReal32 aY, TReal32 aAlpha, TBool aTiles)
    {
    TReal32 w = iGl->W(), x = w - 154, y = aY - 16;
    Seg(14, y, _L("Offline"), _L("Online"), !M().Setting(ESetOfflineMode), aAlpha, AMode);
    Btn(EIcSearch, 22, w - 176, aY, KWhite, aAlpha, ASearch, 20);
    TInt act = aTiles ? AFlowAgain : ALibrary;
    TReal32 a = aAlpha * (Pressed(act, 0) ? 1 - 0.3f * iPress : 1);
    iGl->Rect(iGl->White(), x, y, 112, 32, 0x46320F, 0x46320F, a, 16, 1.4f);
    TPtrC t(aTiles ? _L("Cover flow") : _L("Library"));
    TReal32 ix = x + (112 - 22 - iText->Width(EFSub, t)) / 2;
    if (aTiles)
        {
        iGl->Rect(iGl->White(), ix, aY - 4, 2.5f, 8, KAmber, KAmber, a, 1, 1);
        iGl->Rect(iGl->White(), ix + 4, aY - 7, 8, 14, KAmber, KAmber, a, 1.5f, 1);
        iGl->Rect(iGl->White(), ix + 13.5f, aY - 4, 2.5f, 8, KAmber, KAmber, a, 1, 1);
        }
    else for (TInt i = 0; i < 4; i++)
        iGl->Rect(iGl->White(), ix + 1 + (i & 1) * 8, aY - 7 + (i >> 1) * 8, 6, 6, KAmber, KAmber, a, 1.5f, 1);
    iText->Draw(EFSub, t, ix + 22, aY, KAmber, a);
    if (aAlpha > 0.5f) Hot(act, 0, x - 1, aY - 24, 114, 48);
    Btn(EIcMore, 22, w - 20, aY, KWhite, aAlpha, AAppMenu, 20);
    }

void CGpuUi::QualityPill(TReal32 x, TReal32 y, TReal32 aAlpha)
    {
    TBuf<12> q;
    q.Format(_L("%dp"), M().VideoHeight());
    iGl->Rect(iGl->White(), x, y, 60, 30, 0, 0, aAlpha * (Pressed(AQuality, 0) ? 0.8f : 0.5f), 15, 1.4f);
    iText->Draw(EFSub, q, x + 30, y + 15, KWhite, aAlpha, 0, CGpuText::ECentre);
    if (aAlpha > 0.5f) Hot(AQuality, 0, x - 8, y - 8, 76, 46);
    }

void CGpuUi::DlPill(TReal32 x, TReal32 y, TReal32 aAlpha)
    {
    iGl->Rect(iGl->White(), x, y, 40, 30, 0, 0, aAlpha * (Pressed(AVidDl, 0) ? 0.8f : 0.5f), 15, 1.4f);
    TInt pm = M().Current() ? M().VideoNow(M().Current()) : -1;
    if (pm < 0) iText->Icon(EIcDl, 18, x + 20, y + 15, KWhite, aAlpha);
    else
        {
        // it is on its way: how far
        TBuf<8> t;
        t.Format(_L("%d%%"), pm / 10);
        iText->Draw(EFTiny, t, x + 20, y + 12, KWhite, aAlpha, 0, CGpuText::ECentre);
        iGl->Rect(iGl->White(), x + 8, y + 22, 24, 3, KWhite, KWhite, 0.3f * aAlpha, 1.5f, 1);
        if (pm > 60) iGl->Rect(iGl->White(), x + 8, y + 22, 24.0f * pm / 1000, 3, KAmber, KAmber, aAlpha, 1.5f, 1);
        }
    if (aAlpha > 0.5f) Hot(AVidDl, 0, x - 2, y - 8, 48, 46);
    }

// ten seconds back or on: a round light on that side while the taps go on
void CGpuUi::DrawSkip(TReal32 x, TReal32 y, TReal32 w, TReal32 h)
    {
    if (iSkipA <= 0) return;
    TReal32 cx = x + w * (iTapSide < 0 ? 0.17f : 0.83f), d = h * 1.7f, edge = iTapSide < 0 ? x + w * 0.36f - d : x + w * 0.64f;
    iGl->Clip(x, y, w, h);
    iGl->Rect(iGl->White(), edge, y + h / 2 - d / 2, d, d, KWhite, KWhite, 0.2f * iSkipA, d / 2, 1.4f);
    iGl->NoClip();
    iText->Icon(iTapSide < 0 ? EIcRew : EIcFf, 28, cx, y + h / 2 - 14, KWhite, iSkipA);
    TBuf<24> t;
    t.Format(_L("%S%d seconds"), iTapSide < 0 ? &KMinus() : &KPlus(), iSkip);
    iText->Draw(EFSub, t, cx, y + h / 2 + 14, KWhite, iSkipA, w * 0.34f, CGpuText::ECentre);
    }

// a tap on the picture: two quick ones on a side jump 10 s, each further one 10 more; turned, one
// tap shows or hides the controls
void CGpuUi::VideoTap()
    {
    TInt64 now = NowUs();
    TReal32 w = iGl->W();
    TInt side = iDownPt.iX < w * 0.36f ? -1 : (iDownPt.iX > w * 0.64f ? 1 : 0), dur = M().DurationMs();
    TBool on = now - iSkipT < KSkipUs;
    if (side && dur > 0 && side == iTapSide && (now - iTapT < 400000 || on))
        {
        iSeekMs = Max(0, Min(PosMs() + side * 10000, dur - 1000));
        iSeekT = now + 3000000;
        iSkip = on ? iSkip + 10 : 10;
        iSkipT = now;
        iSkipDue = ETrue;
        iCtlOn = EFalse;
        }
    else
        {
        if (Land()) iCtlOn = !iCtlOn;
        iTapSide = side;
        iSkipT = 0;
        }
    iTapT = now;
    SetTick();
    }

TBool CGpuUi::StepVideo(TInt64 aNow, TReal32 aDt)
    {
    TBool moving = EFalse;
    if (iForce > 0 && (!M().VideoBar() || iPTo <= 0)) { iForce = -1; Turn(); }      // the video is over: as the phone is held
    if (iSkipDue && aNow - iSkipT > 350000)
        {
        iSkipDue = EFalse;
        iSeekT = aNow + 2500000;
        if (M().VideoBar()) M().Command(ECmdSeekMs, NULL, iSeekMs);
        }
    if (iCtlOn && !iDown && M().PlayState() == EUiPlaying && aNow - iCtlT > 3500000) iCtlOn = EFalse;
    if (Ease(iCtl, iCtlOn ? 1 : 0, 12, aDt)) moving = ETrue;
    TBool skip = aNow - iSkipT < KSkipUs;
    if (Ease(iSkipA, skip ? 1 : 0, 14, aDt) || skip || iSkipDue) moving = ETrue;
    TBool glass = iGrab == GGlass || (iGlassT && aNow - iGlassT < 1100000);
    if (Ease(iGlass, glass ? 1 : 0, glass ? 20 : 9, aDt)) moving = ETrue;
    else if (!glass) iGlassT = 0;
    SetTick();
    return moving;
    }

// the volume keys: a see-through slider at the right edge that goes by itself
void CGpuUi::DrawGlass()
    {
    if (iGlass <= 0) return;
    const TReal32 KW = 46;
    TReal32 a = iGlass, h = Min((TReal32)230, iGl->H() - 110.0f), x = iGl->W() - 14 - KW + (1 - a) * 16, y = Land() ? (iGl->H() - h) / 2 : 100, v = Clamp01(iVolShow);
    iGlY = y; iGlH = h;
    iGl->Rect(iGl->White(), x - 1, y - 1, KW + 2, h + 2, KWhite, KWhite, 0.3f * a, KW / 2 + 1, 1.4f);
    iGl->Rect(iGl->White(), x, y, KW, h, 0x50505A, 0x2A2A32, 0.5f * a, KW / 2, 1.4f);
    if (v > 0)
        {
        iGl->Clip(x, y + h * (1 - v), KW, h * v + 1);
        iGl->Rect(iGl->White(), x, y, KW, h, KWhite, KWhite, 0.78f * a, KW / 2, 1.4f);
        iGl->NoClip();
        }
    iText->Icon(v > 0.5f ? EIcVolHi : EIcVolLo, 20, x + KW / 2, y + h - 25, v > 0.12f ? 0x2A2A2E : KWhite, a);
    if (a > 0.5f) Hot(AGlass, 0, x - 10, y - 8, KW + 24, h + 16);
    }

// the picture over the whole turned screen, its controls over it for a few seconds after a tap
void CGpuUi::DrawVideoLand(TReal32 oy)
    {
    TReal32 w = iGl->W(), h = iGl->H(), a = iCtl;
    MUiModel& m = M();
    Picture(0, oy, w, h);
    Hot(AVideo, 0, 0, oy, w, h);
    TBuf<80> t;
    m.VideoText(t);
    if (t.Length()) iText->Draw(EFRow, t, w / 2, oy + h / 2 + 62, KWhite, 0.85f, w - 60, CGpuText::ECentre);
    DrawSkip(0, oy, w, h);
    if (a <= 0) return;
    iHotOn = a > 0.5f && iCtlOn;
    iGl->Rect(iGl->White(), 0, oy, w, h, 0, 0, 0.38f * a, 0, 0.01f);
    Btn(EIcBack, 22, 26, oy + 28, KWhite, a, AFullExit);
    iText->Draw(EFRow, *m.Current()->iTitle, 54, oy + 28, KWhite, a, w - 54 - 300);
    Seg(w - 286, oy + 12, _L("Song"), _L("Video"), 1, a, AAv);
    QualityPill(w - 122, oy + 13, a);
    DlPill(w - 54, oy + 13, a);
    TInt dur = m.DurationMs(), pos = Max(0, dur > 0 ? Min(PosMs(), dur) : 0), st = m.PlayState();
    TReal32 cy = oy + h / 2, sy = oy + h - 32;
    Btn(EIcRew, 34, w / 2 - 96, cy, KWhite, a, APrev, 40, 38);
    if (st != EUiLoading) Btn(st == EUiPlaying ? EIcPause : EIcPlay, 44, w / 2, cy, KWhite, a, AToggle, 46, 42);
    Btn(EIcFf, 34, w / 2 + 96, cy, KWhite, a, ANext, 40, 38);
    iSeekX1 = 76; iSeekX2 = w - 116;
    TReal32 all = Max(1, dur);
    iGl->SetShift(0, a);
    Slider(iSeekX1, iSeekX2, sy, pos / all, Min(m.AvailableMs(), dur) / all, iSeekGrow);
    iGl->SetShift(0);
    Hot(ASeek, 0, iSeekX1 - 14, sy - 22, iSeekX2 - iSeekX1 + 28, 44);
    TBuf<16> at;
    GpuTime(pos, at);
    iText->Draw(EFTiny, at, 64, sy, KWhite, a, 0, CGpuText::ERight);
    at.Zero();
    GpuTime(dur, at);
    iText->Draw(EFTiny, at, w - 104, sy, KWhite, a);
    Btn(EIcFullExit, 20, w - 28, sy, KWhite, a, AFullExit);
    iHotOn = ETrue;
    }

// a touch on the picture's window belongs to what is drawn under it
void CGpuUi::Pointer(const TPointerEvent& aEvent)
    {
    TPointerEvent e(aEvent);
    e.iPosition -= PositionRelativeToScreen();
    TRAP_IGNORE(HandlePointerEventL(e));
    }

// ------------------------------------------------------------------ small things of the pages
void CGpuUi::LetGo()
    {
    iDown = EFalse;
    iGrab = GNone;
    iScrub = 0;
    if (iVS) iVS->iHeld = EFalse;
    if (iHS) iHS->iHeld = EFalse;
    iVS = iHS = NULL;
    iPage.iHeld = iList.iHeld = iMenuScroll.iHeld = EFalse;
    }

TScroll* CGpuUi::PageScroll()
    {
    CPageView* v = TopView();
    return v ? &v->iScroll : (iNavTo ? NULL : &iPage);
    }

void CGpuUi::PivotTo(TReal32 aTo)
    {
    iPvTo = aTo;
    TInt n = Max(1, iHost.GpuPivots());
    iHost.GpuPivotOn(Mod(Floor(aTo + 0.5f), n));
    }

// what glides by itself; ETrue: something moved. The springs are in Frame()
TBool CGpuUi::StepPages(TReal32 aDt)
    {
    TBool moving = EFalse;
    CPageView* v = TopView();
    TBool roll = EFalse;
    if (v)
        {
        roll = v->iScroll.Step(aDt);
        if (v->iSideS.Step(aDt)) moving = ETrue;
        if (iNav == iNavTo && !iPvVel && iPv == iPvTo && iGrab != GPivot)
            {
            TInt n = Max(1, iHost.GpuPivots());         // went round: the same header, a small number again
            iPv = iPvTo = Mod(Floor(iPvTo + 0.5f), n);
            }
        }
    TReal32 to = roll || iGrab == GFast ? 1 : 0;
    if (iFast != to)
        {
        iFast += (to - iFast) * Min((TReal32)1, aDt * (to ? 10 : 3));
        if (Abs(iFast - to) < 0.02f) iFast = to;
        moving = ETrue;
        }
    return moving || roll;
    }
