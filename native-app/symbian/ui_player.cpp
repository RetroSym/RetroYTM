// ui_player: see ui_player.h. Geometry from pys60/ui.py draw_player / draw_now_tab.
#include <e32keys.h>
#include "ui_player.h"
#include "ui_eq.h"
#include "ui_view.h"
#include "ui_log.h"

const TInt KPlTileH = 256;
const TInt KPlSlots = 6;

enum { ERowHead = 0, ERowItem, ERowLyric, ERowTitle, ERowMsg };

CUiPlayer* CUiPlayer::NewL(CUiView& aView)
    {
    CUiPlayer* self = new (ELeave) CUiPlayer(aView);
    CleanupStack::PushL(self);
    self->ConstructL();
    CleanupStack::Pop(self);
    return self;
    }

void CUiPlayer::ConstructL()
    {
    iTint = KUiTint;
    iVolSeeking = EFalse;
    iFmtKind = 0;
    iStaticDirty = ETrue;
    iLyrAuto = ETrue;
    iCurLine = -1;
    LayoutL();
    }

// portrait: the pys60 layout (art on top, tabs at the bottom). Landscape (wider than
// high, e.g. 640x480 on the E6, 360 units high): the art square on the left, on the
// right title, the tab strip, the list, the seek bar and one row of controls.
void CUiPlayer::LayoutL()
    {
    TInt w = iView.W(), h = iView.H();
    iLand = iView.Land();
    if (!iLand)
        {
        iTopH = iView.U(112);
        iBottomY = h - iView.U(52) - iView.U(108);
        iListX = 0;
        // Now Playing cover box (same sizes as RenderStaticL): swipe sideways on it = next / previous
        iArtA = Max(iView.U(120), Min(iView.U(280), h - iView.U(354)));
        iArtX = (w - iArtA) / 2;
        iArtY = iView.U(84);                       // the format pill sits above the cover
        iSeekX1 = iView.U(24);
        iSeekX2 = w - iView.U(24);
        iLyrSize = iView.U(22);
        }
    else
        {
        iArtA = iView.U(200);
        iArtX = iView.U(20);
        iArtY = iView.U(56);
        TInt rx = iArtX + iArtA + iView.U(24);
        iListX = rx - iView.U(16);
        iTopH = iView.U(100);
        iBottomY = iView.U(250);
        iSeekX1 = rx;
        iSeekX2 = w - iView.U(20);
        iSeekY = iView.U(266);
        iCtrlY = iView.U(320);
        iLyrSize = iView.U(18);
        }
    CUiCanvas* st = CUiCanvas::NewL(TSize(w, h), iView.Mode());
    CleanupStack::PushL(st);
    CUiTiles* t = CUiTiles::NewL(w - iListX, KPlTileH, KPlSlots, iView.Mode(), iView.Fonts(), *this);
    CleanupStack::Pop(st);
    delete iStatic;
    iStatic = st;
    delete iTiles;
    iTiles = t;
    iStaticDirty = ETrue;
    }

TInt CUiPlayer::ListW() const
    {
    return iView.W() - iListX;
    }

void CUiPlayer::SizeChanged()
    {
    iDown = EFalse;
    iSeeking = EFalse;
    iDragging = EFalse;
    iPress.iType = EActNone;
    iScroll.Stop();
    iScroll.SetPos(0);
    TRAPD(err, LayoutL());
    if (err != KErrNone) UiLog(_L("player: layout for the new size failed %d"), err);
    iStaticDirty = ETrue;
    BuildList();
    if (ListTab() == ENowLyrics) { iLyrAuto = ETrue; FollowLyrics(EFalse); }
    }

CUiPlayer::~CUiPlayer()
    {
    delete iStatic;
    delete iTiles;
    iRowY.Close();
    iRowH.Close();
    iRowKind.Close();
    iRowItem.Close();
    iRowArg.Close();
    }

// pys60 grad_color: art colour at the top to near black at the bottom
TUint32 CUiPlayer::Grad(TInt y) const
    {
    TInt h = iView.H();
    TInt f = (TInt)((TInt64)y * 1000 / h);
    if (f < 550)
        return UiBlend(iTint, UiScale(iTint, 480), f * 1000 / 550);
    return UiBlend(UiScale(iTint, 480), UiScale(iTint, 140), (f - 550) * 1000 / 450);
    }

void CUiPlayer::UpdateTint()
    {
    const CUiItem* it = iView.Model().Current();
    TUint32 c = KUiTint;
    if (it && it->iThumb->Length())
        {
        TUint32 col;
        if (iView.Thumbs().Color(*it->iThumb, col)) c = col;
        }
    if (c != iTint)
        {
        iTint = c;
        iStaticDirty = ETrue;
        }
    iTiles->SetBg(Grad((iTopH + iBottomY) / 2));
    }

void CUiPlayer::SetTab(TInt aTab)
    {
    // landscape always shows a list: tapping the one shown keeps it
    if (iLand && aTab != ENowPlayer && aTab == ListTab()) { iView.Redraw(); return; }
    if (aTab == iTab) aTab = ENowPlayer;      // tapping the open tab closes it
    iTab = aTab;
    iLyrAuto = ETrue;
    iScroll.Stop();
    iScroll.SetPos(0);
    if (iTab == ENowRelated)
        {
        const CUiItem* cur = iView.Model().Current();
        iView.Model().Request(EFeedRelated, cur, KNullDesC, 0);
        }
    BuildList();
    if (ListTab() == ENowLyrics) FollowLyrics(EFalse);
    iStaticDirty = ETrue;
    iView.Redraw();
    }

// ------------------------------------------------------------------ list
void CUiPlayer::BuildList()
    {
    iRowY.Reset(); iRowH.Reset(); iRowKind.Reset(); iRowItem.Reset(); iRowArg.Reset();
    iTotal = 0;
    MUiModel& m = iView.Model();
    TInt u = iView.U(1);
    TInt tab = ListTab();
    // one row: (kind, height, item, arg)
#define ROW(k, h, it, a) { iRowY.Append(iTotal); iRowH.Append(h); iRowKind.Append(k); \
                           iRowItem.Append((CUiItem*)(it)); iRowArg.Append(a); iTotal += (h); }
    if (tab == ENowQueue)
        {
        const RPointerArray<CUiItem>* q = NULL;
        m.Queue(q);
        ROW(ERowHead, 36 * u, NULL, 0);
        if (q)
            for (TInt i = 0; i < q->Count(); i++)
                ROW(ERowItem, 60 * u, (*q)[i], i);
        }
    else if (tab == ENowLyrics)
        {
        const CUiLyrics* l = NULL;
        TInt st = m.Lyrics(l);
        if (st != ELoadOk || !l || l->iLines.Count() == 0)
            ROW(ERowMsg, 60 * u, NULL, st)
        else
            {
            TInt size = iLyrSize;
            TInt step = size * 13 / 10;
            TUiPainter p(iStatic->Gc(), iView.Fonts(), iView.W());
            TInt pad = iView.U(8);
            iTotal = pad;
            for (TInt i = 0; i < l->iLines.Count(); i++)
                {
                TInt n = 1;
                if (l->iLines[i]->Length())
                    n = p.Wrap(*l->iLines[i], 0, 0, ListW() - iView.U(48), size, 0, 6, ETrue, step, EFalse);
                if (n < 1) n = 1;
                ROW(ERowLyric, n * step + iView.U(14), NULL, i);
                }
            iTotal += (iBottomY - iTopH) / 2;
            }
        }
    else if (tab == ENowRelated)
        {
        const RPointerArray<CUiShelf>* sh = NULL;
        TInt st = m.Feed(EFeedRelated, sh);
        if (st != ELoadOk || !sh || sh->Count() == 0)
            ROW(ERowMsg, 60 * u, NULL, st)
        else
            for (TInt s = 0; s < sh->Count(); s++)
                {
                const CUiShelf* shelf = (*sh)[s];
                if (shelf->iTitle->Length()) ROW(ERowTitle, 44 * u, NULL, s);
                for (TInt k = 0; k < shelf->iItems.Count() && k < 6; k++)
                    ROW(ERowItem, 60 * u, shelf->iItems[k], k + 1000 * s);
                }
        }
#undef ROW
    TInt vh = iBottomY - iTopH;
    iScroll.SetMax(iTotal - vh);
    iCurLine = -1;
    if (tab == ENowLyrics) iCurLine = CurrentLine();
    iTiles->SetBg(Grad((iTopH + iBottomY) / 2));
    iTiles->InvalidateAll();
    }

TInt CUiPlayer::CurrentLine() const
    {
    const CUiLyrics* l = NULL;
    if (iView.Model().Lyrics(l) != ELoadOk || !l || !l->iSynced) return -1;
    TInt ms = iView.Model().PositionMs();
    TInt cur = -1;
    for (TInt i = 0; i < l->iTimes.Count(); i++)
        if (l->iTimes[i] <= ms) cur = i;
    return cur;
    }

void CUiPlayer::FollowLyrics(TBool aAnimate)
    {
    if (!iLyrAuto || iCurLine < 0) return;
    for (TInt r = 0; r < iRowKind.Count(); r++)
        if (iRowKind[r] == ERowLyric && iRowArg[r] == iCurLine)
            {
            TInt target = iRowY[r] - (iBottomY - iTopH) / 3;
            if (aAnimate) iScroll.AnimateTo(target, UiNowUs());
            else iScroll.SetPos(target);
            iView.Redraw();
            return;
            }
    }

void CUiPlayer::ListItem(TUiPainter& aP, const CUiItem& aIt, TInt y, TInt bh, TUint32 aSub, TBool aCur)
    {
    TInt w = ListW();        // tile coordinates: x 0 is the list's left edge
    if (aCur) aP.Rect(0, y, w, y + bh, UiBlend(Grad((iTopH + iBottomY) / 2), KUiFg, 100));
    TInt a = iView.U(48);
    iView.Art(aP, &aIt, iView.U(16), y + (bh - a) / 2, a);
    TInt tx = iView.U(76), tw = w - tx - iView.U(44);
    aP.TextFit(tx, y + (bh - iView.U(36)) / 2, *aIt.iTitle, KUiFg, iView.U(15), tw);
    const TDesC& sub = aIt.iArtist->Length() ? *aIt.iArtist : *aIt.iSub;
    aP.TextFit(tx, y + (bh - iView.U(36)) / 2 + iView.U(21), sub, aSub, iView.U(12), tw);
    aP.Icon(EIcMore, w - iView.U(24), y + bh / 2, iView.U(18), aSub);
    }

void CUiPlayer::PaintContent(TUiPainter& aP, TInt aY0, TInt aY1)
    {
    MUiModel& m = iView.Model();
    TUint32 bg = Grad((iTopH + iBottomY) / 2);
    TUint32 sub = UiBlend(bg, KUiFg, 650);
    TUint32 dim = UiBlend(bg, KUiFg, 450);
    const RPointerArray<CUiItem>* q = NULL;
    TInt qi = m.Queue(q);
    const CUiLyrics* l = NULL;
    m.Lyrics(l);
    const RPointerArray<CUiShelf>* sh = NULL;
    TInt tab = ListTab();
    if (tab == ENowRelated) m.Feed(EFeedRelated, sh);
    for (TInt r = 0; r < iRowY.Count(); r++)
        {
        TInt y = iRowY[r], h = iRowH[r];
        if (y >= aY1) break;
        if (y + h <= aY0) continue;
        switch (iRowKind[r])
            {
        case ERowHead:
            {
            TBuf<80> head(_L("Up next"));
            TBool any = EFalse;
            if (m.Shuffle()) { head.Append(_L(" (shuffle")); any = ETrue; }
            if (m.Repeat() != EUiRepeatOff)
                {
                head.Append(any ? _L(", ") : _L(" ("));
                head.Append(m.Repeat() == EUiRepeatOne ? _L("repeat one") : _L("repeat all"));
                any = ETrue;
                }
            if (any) head.Append(')');
            aP.Text(iView.U(24), y + iView.U(8), head, sub, iView.U(13), ETrue);
            break;
            }
        case ERowItem:
            if (iRowItem[r])
                ListItem(aP, *iRowItem[r], y, h, sub, tab == ENowQueue && iRowArg[r] == qi);
            break;
        case ERowLyric:
            if (l && iRowArg[r] < l->iLines.Count())
                {
                TInt i = iRowArg[r];
                TUint32 c = (!l->iSynced || i == iCurLine) ? KUiFg : dim;
                TInt size = iLyrSize;
                aP.Wrap(*l->iLines[i], iView.U(24), y, ListW() - iView.U(48), size, c, 6, ETrue, size * 13 / 10, ETrue);
                }
            break;
        case ERowTitle:
            if (sh && iRowArg[r] < sh->Count())
                aP.TextFit(iView.U(16), y + iView.U(12), *(*sh)[iRowArg[r]]->iTitle, KUiFg, iView.U(18), ListW() - iView.U(32), ETrue);
            break;
        case ERowMsg:
            {
            TInt st = iRowArg[r];
            TPtrC t;
            if (tab == ENowLyrics)
                t.Set(st == ELoadBusy || st == ELoadNone ? _L("Loading lyrics...") :
                      st == ELoadError ? _L("Could not load lyrics") : _L("No lyrics for this song"));
            else
                t.Set(st == ELoadBusy || st == ELoadNone ? _L("Loading...") : _L("Nothing related found"));
            aP.Text(iView.U(24), y + iView.U(20), t, dim, iView.U(16));
            break;
            }
        default:
            break;
            }
        }
    }

// ------------------------------------------------------------------ static layer
// "FLAC 24-bit / 48 kHz  (dot) Offline": what the file is and where it comes from
void CUiPlayer::DrawFmtPill(TUiPainter& p, TInt aCx, TInt aCy, TInt aMaxW)
    {
    if (iFmt.Length() == 0) return;
    const TInt sz = iView.U(11);
    TPtrC lab = iFmtKind == 2 ? TPtrC(_L("Streaming")) : iFmtKind == 3 ? TPtrC(_L("Cached")) : TPtrC(_L("Offline"));
    TBuf<64> txt(iFmt);
    TInt gap = iView.U(6), dotW = iView.U(6);
    TInt tw = p.Width(txt, sz, ETrue), lw = p.Width(lab, sz, ETrue);
    TInt inner = tw + (iFmtKind ? gap + dotW + gap + lw : 0);
    if (inner > aMaxW - iView.U(20))
        {
        TBuf<64> fit;
        p.Fit(txt, sz, aMaxW - iView.U(20) - (iFmtKind ? gap + dotW + gap + lw : 0), ETrue, fit);
        txt = fit;
        tw = p.Width(txt, sz, ETrue);
        inner = tw + (iFmtKind ? gap + dotW + gap + lw : 0);
        }
    TInt pw = inner + iView.U(20), ph = iView.U(20);
    TInt x1 = aCx - pw / 2, y1 = aCy - ph / 2;
    p.RRect(x1, y1, x1 + pw, y1 + ph, ph / 2, UiBlend(Grad(aCy), KUiFg, 90));
    TInt x = x1 + iView.U(10);
    p.Text(x, y1 + (ph - sz) / 2 - 1, txt, KUiFg, sz, ETrue);
    if (iFmtKind)
        {
        x += tw + gap;
        p.Circle(x + dotW / 2, aCy, iView.U(3), iFmtKind == 2 ? 0x4fc3f7 : iFmtKind == 3 ? 0xffb74d : 0x7bd88f);   // centred between the two words
        x += dotW + gap;
        p.Text(x, y1 + (ph - sz) / 2 - 1, lab, UiBlend(Grad(aCy), KUiFg, 800), sz, ETrue);
        }
    }

void CUiPlayer::RenderStaticL()
    {
    UpdateTint();
    iStaticDirty = EFalse;
    CFbsBitGc& gc = iStatic->Gc();
    UiGcReset(gc);
    TUiPainter p(gc, iView.Fonts(), iView.W());
    TInt w = iView.W(), h = iView.H();
    MUiModel& m = iView.Model();
    const CUiItem* it = m.Current();
    // gradient one line at a time: no visible bands on the 32-bit buffer
    for (TInt y = 0; y < h; y++)
        p.Rect(0, y, w, y + 1, Grad(y));
    _LIT(KNothing, "Nothing playing");
    const TDesC& title = it ? *it->iTitle : KNothing();
    const TDesC& artist = it ? (it->iArtist->Length() ? *it->iArtist : *it->iSub) : KNullDesC();
    TInt cx = w / 2;
    if (iLand)
        {
        RenderLand(p, it, title, artist);
        return;
        }
    if (iTab == ENowPlayer)
        {
        p.Icon(EIcDown, iView.U(30), iView.U(28), iView.U(24), KUiFg);
        p.Icon(EIcMore, w - iView.U(28), iView.U(28), iView.U(20), KUiFg);
        EqButton(p);
        DrawAvSwitch(p);
        iFmtKind = m.PlayerFormat(iFmt);
        DrawFmtPill(p, w / 2, iView.U(67), w - iView.U(24));
        // 280 on 360x640; smaller on a short portrait screen (480x640) so the controls fit
        TInt a = iArtA, ax = iArtX, ay = iArtY;
        for (TInt k = 6; k > 0; k--)
            {
            // a soft see-through shadow (layers add up towards the middle)
            if (p.Smooth()) p.Wash(ax - k + iView.U(2), ay + k * 2, ax + a + k - iView.U(2), ay + a + k * 2, iView.ArtRadius(a) + k, 0x000000, 30);
            else p.RRect(ax - k + iView.U(2), ay + k * 2, ax + a + k - iView.U(2), ay + a + k * 2, iView.ArtRadius(a) + k,
                         UiBlend(Grad(ay + a), 0x000000, 120 * (7 - k)));
            }
        if (it) iView.Art(p, it, ax, ay, a);
        else { p.RRect(ax, ay, ax + a, ay + a, iView.ArtRadius(a), KUiCard2); p.Icon(EIcNote, ax + a / 2, ay + a / 2, a / 2, KUiDim); }
        TInt y = ay + a + iView.U(20);
        TUint32 bgc = Grad(y);
        TInt tw = w - iView.U(48) - iView.U(100);
        p.TextFit(iView.U(24), y, title, KUiFg, iView.U(22), tw, ETrue);
        p.TextFit(iView.U(24), y + iView.U(30), artist, UiBlend(bgc, KUiFg, 750), iView.U(15), tw);
        // like / dislike pill
        TInt px2 = w - iView.U(24), px1 = px2 - iView.U(88), py = y + iView.U(4);
        p.RRect(px1, py, px2, py + iView.U(40), iView.U(20), UiBlend(bgc, KUiFg, 120));
        TBool liked = it && m.Liked(*it);
        p.Icon(liked ? EIcThumbUpOn : EIcThumbUp, px1 + iView.U(22), py + iView.U(20), iView.U(20), KUiFg);
        p.Icon(EIcThumbDown, px2 - iView.U(22), py + iView.U(20), iView.U(20), KUiFg);
        iSeekY = y + iView.U(64);
        // controls
        iCtrlY = iSeekY + iView.U(56);
        TInt cy = iCtrlY;
        bgc = Grad(cy);
        iView.PlayButton(p, cx, cy, iView.U(72), ETrue, KUiFg, 0x111111);
        p.Icon(EIcPrev, cx - iView.U(74), cy, iView.U(28), KUiFg);
        p.Icon(EIcNext, cx + iView.U(74), cy, iView.U(28), KUiFg);
        TUint32 off = UiBlend(bgc, KUiFg, 550);
        p.Icon(EIcShuffle, iView.U(46), cy, iView.U(22), m.Shuffle() ? KUiAcc : off);
        if (m.Shuffle()) p.Circle(iView.U(46), cy + iView.U(17), iView.U(2), KUiAcc);
        TInt rep = m.Repeat();
        p.Icon(rep == EUiRepeatOne ? EIcRepeat1 : EIcRepeat, w - iView.U(46), cy, iView.U(22), rep != EUiRepeatOff ? KUiAcc : off);
        if (rep != EUiRepeatOff) p.Circle(w - iView.U(46), cy + iView.U(17), iView.U(2), KUiAcc);
        // volume
        TInt vy = cy + iView.U(54);
        if (vy + iView.U(14) < h - iView.U(52))
            {
            bgc = Grad(vy);
            p.Icon(EIcMinus, iView.U(40), vy, iView.U(16), off);
            p.Icon(EIcPlus, w - iView.U(40), vy, iView.U(16), off);
            TInt v = m.VolumePermille();
            p.RRect(iView.U(76), vy - iView.U(2), w - iView.U(76), vy + iView.U(2), iView.U(2), UiBlend(bgc, KUiFg, 250));
            p.Pill(iView.U(76), vy - iView.U(2), iView.U(76) + (w - iView.U(152)) * v / 1000, vy + iView.U(2), UiBlend(bgc, KUiFg, 800));
            p.Circle(iView.U(76) + (w - iView.U(152)) * v / 1000, vy, iView.U(6), KUiFg);
            }
        }
    else
        {
        p.Icon(EIcDown, iView.U(30), iView.U(28), iView.U(24), KUiFg);
        p.Icon(EIcMore, w - iView.U(28), iView.U(28), iView.U(20), KUiFg);
        EqButton(p);
        DrawAvSwitch(p);
        TInt a = iView.U(48);
        if (it) iView.Art(p, it, iView.U(24), iView.U(56), a);
        TUint32 bgc = Grad(iView.U(80));
        p.TextFit(iView.U(84), iView.U(58), title, KUiFg, iView.U(16), w - iView.U(108), ETrue);
        p.TextFit(iView.U(84), iView.U(80), artist, UiBlend(bgc, KUiFg, 750), iView.U(13), w - iView.U(108));
        iSeekY = iBottomY + iView.U(16);
        iCtrlY = iSeekY + iView.U(44);
        iView.PlayButton(p, cx, iCtrlY, iView.U(56), ETrue, KUiFg, 0x111111);
        p.Icon(EIcPrev, cx - iView.U(72), iCtrlY, iView.U(26), KUiFg);
        p.Icon(EIcNext, cx + iView.U(72), iCtrlY, iView.U(26), KUiFg);
        if (iTab == ENowLyrics)
            {
            _LIT(KSrc, "Lyrics from LRCLIB");
            p.TextCentre(cx, h - iView.U(52) - iView.U(16), KSrc, UiBlend(Grad(h - iView.U(60)), KUiFg, 600), iView.U(11));
            }
        }
    // tabs Up next / Lyrics / Related: a segmented pill, the open one lit
    TInt ty = h - iView.U(52);
    TUint32 tbg = Grad(ty + iView.U(26));
    TInt sx1 = iView.U(16), sx2 = w - iView.U(16), sy1 = ty + iView.U(8), sy2 = ty + iView.U(44);
    p.RRect(sx1, sy1, sx2, sy2, (sy2 - sy1) / 2, UiBlend(tbg, 0x000000, 300));
    for (TInt i = 0; i < 3; i++)
        {
        _LIT(KQ, "Up next"); _LIT(KL, "Lyrics"); _LIT(KR, "Related");
        const TDesC& label = i == 0 ? KQ() : (i == 1 ? KL() : KR());
        TInt x1 = sx1 + (sx2 - sx1) * i / 3, x2 = sx1 + (sx2 - sx1) * (i + 1) / 3;
        TBool on = iTab == i + 1;
        if (on) p.RRect(x1 + iView.U(3), sy1 + iView.U(3), x2 - iView.U(3), sy2 - iView.U(3), (sy2 - sy1) / 2 - iView.U(3),
                        UiBlend(tbg, KUiFg, 160));
        TUint32 c = on ? KUiFg : UiBlend(tbg, KUiFg, 750);
        TInt lw = p.Width(label, iView.U(13), ETrue);
        p.Text((x1 + x2 - lw) / 2, sy1 + (sy2 - sy1 - iView.U(16)) / 2, label, c, iView.U(13), ETrue);
        }
    }

// landscape static layer (see LayoutL)
void CUiPlayer::RenderLand(TUiPainter& p, const CUiItem* it, const TDesC& title, const TDesC& artist)
    {
    MUiModel& m = iView.Model();
    TInt w = iView.W();
    p.Icon(EIcDown, iView.U(30), iView.U(28), iView.U(24), KUiFg);
    p.Icon(EIcMore, w - iView.U(28), iView.U(28), iView.U(20), KUiFg);
    TBool eq = EqButton(p);
    iFmtKind = m.PlayerFormat(iFmt);
    DrawFmtPill(p, iArtX + iArtA / 2, iView.U(30), iArtA + iView.U(20));
    // art square on the left with the portrait player's soft shadow
    TInt a = iArtA, ax = iArtX, ay = iArtY;
    for (TInt k = 6; k > 0; k--)
        {
        if (p.Smooth()) p.Wash(ax - k + iView.U(2), ay + k * 2, ax + a + k - iView.U(2), ay + a + k * 2, iView.ArtRadius(a) + k, 0x000000, 30);
        else p.RRect(ax - k + iView.U(2), ay + k * 2, ax + a + k - iView.U(2), ay + a + k * 2, iView.ArtRadius(a) + k,
                     UiBlend(Grad(ay + a), 0x000000, 120 * (7 - k)));
        }
    if (it) iView.Art(p, it, ax, ay, a);
    else { p.RRect(ax, ay, ax + a, ay + a, iView.ArtRadius(a), KUiCard2); p.Icon(EIcNote, ax + a / 2, ay + a / 2, a / 2, KUiDim); }
    // volume under the art
    TInt vy = ay + a + iView.U(36);
    TUint32 vbg = Grad(vy);
    TUint32 off = UiBlend(vbg, KUiFg, 550);
    {
        p.Icon(EIcMinus, ax + iView.U(12), vy, iView.U(16), off);
        p.Icon(EIcPlus, ax + a - iView.U(12), vy, iView.U(16), off);
        TInt vx1 = ax + iView.U(32), vx2 = ax + a - iView.U(32);
        TInt v = m.VolumePermille();
        p.RRect(vx1, vy - iView.U(2), vx2, vy + iView.U(2), iView.U(2), UiBlend(vbg, KUiFg, 250));
        p.Pill(vx1, vy - iView.U(2), vx1 + (vx2 - vx1) * v / 1000, vy + iView.U(2), UiBlend(vbg, KUiFg, 800));
        p.Circle(vx1 + (vx2 - vx1) * v / 1000, vy, iView.U(6), KUiFg);
        }
    if (ListTab() == ENowLyrics)
        {
        _LIT(KSrc, "Lyrics from LRCLIB");
        p.TextCentre(ax + a / 2, vy + iView.U(18), KSrc, UiBlend(Grad(vy + iView.U(24)), KUiFg, 600), iView.U(11));
        }
    // title and artist, top right (the menu button is at the far right), the switch before it
    TInt rx = iSeekX1;
    TInt tw = w - iView.U(eq ? 104 : 56) - rx;
    TRect av = AvRect();
    if (!av.IsEmpty()) { tw = av.iTl.iX - iView.U(10) - rx; DrawAvSwitch(p); }
    p.TextFit(rx, iView.U(14), title, KUiFg, iView.U(18), tw, ETrue);
    p.TextFit(rx, iView.U(38), artist, UiBlend(Grad(iView.U(44)), KUiFg, 750), iView.U(13), tw);
    // tab strip over the list
    TInt lx = iListX, lw = w - iListX;
    TInt ty = iView.U(60);
    for (TInt i = 0; i < 3; i++)
        {
        _LIT(KQ, "UP NEXT"); _LIT(KL, "LYRICS"); _LIT(KR, "RELATED");
        const TDesC& label = i == 0 ? KQ() : (i == 1 ? KL() : KR());
        TInt x1 = lx + lw * i / 3, x2 = lx + lw * (i + 1) / 3;
        TBool on = ListTab() == i + 1;
        TUint32 c = on ? KUiFg : UiBlend(Grad(ty + iView.U(14)), KUiFg, 650);
        TInt lbw = p.Width(label, iView.U(12), ETrue);
        p.Text((x1 + x2 - lbw) / 2, ty + iView.U(8), label, c, iView.U(12), ETrue);
        if (on) p.Pill((x1 + x2 - lbw) / 2, ty + iView.U(28), (x1 + x2 + lbw) / 2, ty + iView.U(30), KUiFg);
        }
    p.Rect(lx + iView.U(16), iTopH - 1, w - iView.U(16), iTopH, UiBlend(Grad(iTopH), KUiFg, 120));
    // controls: shuffle, previous, play, next, repeat, like in six equal slots
    TInt cy = iCtrlY;
    TUint32 cbg = Grad(cy);
    off = UiBlend(cbg, KUiFg, 550);
    TInt span = iSeekX2 - iSeekX1;
    TInt sx[6];
    for (TInt k = 0; k < 6; k++) sx[k] = iSeekX1 + span * (2 * k + 1) / 12;
    p.Icon(EIcShuffle, sx[0], cy, iView.U(22), m.Shuffle() ? KUiAcc : off);
    if (m.Shuffle()) p.Circle(sx[0], cy + iView.U(17), iView.U(2), KUiAcc);
    p.Icon(EIcPrev, sx[1], cy, iView.U(24), KUiFg);
    iView.PlayButton(p, sx[2], cy, iView.U(44), ETrue, KUiFg, 0x111111);
    p.Icon(EIcNext, sx[3], cy, iView.U(24), KUiFg);
    TInt rep = m.Repeat();
    p.Icon(rep == EUiRepeatOne ? EIcRepeat1 : EIcRepeat, sx[4], cy, iView.U(22), rep != EUiRepeatOff ? KUiAcc : off);
    if (rep != EUiRepeatOff) p.Circle(sx[4], cy + iView.U(17), iView.U(2), KUiAcc);
    TBool liked = it && m.Liked(*it);
    p.Icon(liked ? EIcThumbUpOn : EIcThumbUp, sx[5], cy, iView.U(22), KUiFg);
    }

void CUiPlayer::DrawSeek(TUiPainter& aP)
    {
    MUiModel& m = iView.Model();
    TInt y = iSeekY;
    TInt bx1 = iSeekX1, bx2 = iSeekX2;
    TInt dur = m.DurationMs();
    if (dur <= 0) dur = 1;
    TInt pos = iSeeking ? iSeekMs : m.PositionMs();
    if (pos > dur) pos = dur;
    TUint32 bgc = Grad(y);
    aP.RRect(bx1, y - iView.U(2), bx2, y + iView.U(2), iView.U(2), UiBlend(bgc, KUiFg, 250));
    TInt avail = Min(m.AvailableMs(), dur);
    if (avail > 0)
        aP.Pill(bx1, y - iView.U(2), bx1 + (TInt)((TInt64)(bx2 - bx1) * avail / dur), y + iView.U(2), UiBlend(bgc, KUiFg, 400));
    TInt px = bx1 + (TInt)((TInt64)(bx2 - bx1) * pos / dur);
    aP.Pill(bx1, y - iView.U(2), px, y + iView.U(2), KUiFg);
    TBool full = iTab == ENowPlayer || iLand;     // knob, times and status
    if (full) aP.Circle(px, y, iView.U(6), KUiFg);
    if (!full) return;
    TUint32 tc = UiBlend(bgc, KUiFg, 700);
    TBuf<16> t;
    UiFmtTime(pos / 1000, t);
    aP.Text(bx1, y + iView.U(10), t, tc, iView.U(12));
    UiFmtTime(m.DurationMs() / 1000, t);
    aP.Text(bx2 - aP.Width(t, iView.U(12)), y + iView.U(10), t, tc, iView.U(12));
    TBuf<40> msg;
    TUint32 mc = tc;
    TInt st = m.PlayState();
    if (st == EUiError) { msg.Copy(_L("Cannot play")); mc = KUiErr; }
    else if (st == EUiLoading)
        {
        TInt b = m.BufferingPercent();
        if (b >= 0) msg.Format(_L("Loading %d%%"), b);
        else msg.Copy(_L("Loading..."));
        }
    if (msg.Length()) aP.TextCentre((bx1 + bx2) / 2, y + iView.U(10), msg, mc, iView.U(12));
    }

void CUiPlayer::Draw(TUiPainter& aP, const TRect& /*aArea*/)
    {
    if (iStaticDirty)
        {
        TRAPD(err, RenderStaticL());
        if (err != KErrNone) UiLog(_L("player: static render failed %d"), err);
        }
    CFbsBitGc& gc = aP.Gc();
    gc.BitBlt(TPoint(0, 0), iStatic->Bitmap());
    if (ListTab() != ENowPlayer)
        {
        TRect list(iListX, iTopH, iView.W(), iBottomY);
        UiGcSetClip(gc, list);
        iTiles->Blit(gc, iScroll.Pos(), list);
        if (iDown && !iDragging && !iStopped && iPress.iType != EActNone)
            iView.Veil(gc, iPress.iBox);
        UiGcNoClip(gc);
        // landscape: the controls beside the list get the pressed look too
        if (iLand && iDown && !iDragging && !iListTouch && iPress.iType != EActNone && iPress.iType != EActSeek)
            iView.Veil(gc, iPress.iBox);
        }
    else if (iDown && !iDragging && iPress.iType != EActNone && iPress.iType != EActSeek)
        iView.Veil(gc, iPress.iBox);
    DrawSeek(aP);
    }

// the equaliser button left of the menu button (when the model has an equaliser);
// accent coloured while the sound effects are on
TBool CUiPlayer::EqButton(TUiPainter& aP)
    {
    TUiEq e;
    if (!iView.Model().Eq(e)) return EFalse;
    UiEqIcon(aP, iView.W() - iView.U(80), iView.U(28), iView.U(20), e.iOn ? KUiAcc : KUiFg);
    return ETrue;
    }

TBool CUiPlayer::HitEq(const TPoint& aPt, TUiAction& a)
    {
    TInt w = iView.W();
    if (aPt.iY >= iView.U(56) || aPt.iX < w - iView.U(104) || aPt.iX >= w - iView.U(60)) return EFalse;
    TUiEq e;
    if (!iView.Model().Eq(e)) return EFalse;
    a.iType = EActEq;
    a.iArg = EEqSheet;
    a.iBox = TRect(w - iView.U(104), 0, w - iView.U(60), iView.U(56));
    return ETrue;
    }

// ------------------------------------------------------------------ Song / Video switch
// Like YouTube Music's: a small pill at the top, headphones (the song) | a screen with a play
// mark (its music video). Portrait: centred between the close arrow and the equaliser / menu
// buttons. Landscape: in the title row, left of those buttons.
TRect CUiPlayer::AvRect()
    {
    if (iView.Model().AvMode() < 0) return TRect();
    TInt w = iView.W();
    TUiEq e;
    TBool eq = iView.Model().Eq(e);
    TInt right = w - iView.U(eq ? 106 : 62);       // left edge of the equaliser (or menu) button's box
    TInt h = iView.U(34), cy = iView.U(28);
    if (iLand)
        {
        TInt pw = iView.U(96);
        return TRect(right - pw, cy - h / 2, right, cy + h / 2);
        }
    TInt left = iView.U(60);
    TInt pw = Min(iView.U(112), right - left - iView.U(8));
    if (pw < iView.U(72)) return TRect();
    TInt cx = Max(left + pw / 2 + iView.U(4), Min(w / 2, right - pw / 2 - iView.U(4)));
    return TRect(cx - pw / 2, cy - h / 2, cx + pw / 2, cy + h / 2);
    }

void CUiPlayer::DrawAvSwitch(TUiPainter& aP)
    {
    TRect r = AvRect();
    if (r.IsEmpty()) return;
    TInt mode = iView.Model().AvMode();
    TUint32 bg = Grad(r.iTl.iY + r.Height() / 2);
    TInt rad = r.Height() / 2;
    aP.RRect(r.iTl.iX, r.iTl.iY, r.iBr.iX, r.iBr.iY, rad, UiBlend(bg, 0x000000, 380));
    TInt mid = (r.iTl.iX + r.iBr.iX) / 2, pad = iView.U(3);
    TBool video = mode == 1 || mode == 2;
    // the lit half: the song, or the video (while it is being looked for too)
    if (!video) aP.RRect(r.iTl.iX + pad, r.iTl.iY + pad, mid, r.iBr.iY - pad, rad - pad, UiBlend(bg, KUiFg, 150));
    else aP.RRect(mid, r.iTl.iY + pad, r.iBr.iX - pad, r.iBr.iY - pad, rad - pad, UiBlend(bg, KUiFg, 150));
    TInt cy = (r.iTl.iY + r.iBr.iY) / 2, is = iView.U(18);
    TUint32 dim = UiBlend(bg, KUiFg, 520);
    aP.Icon(EIcHeadphones, (r.iTl.iX + mid) / 2, cy, is, video ? dim : KUiFg);
    if (mode == 2)
        {
        // looking for the video: three dots in place of its icon
        TInt vx = (mid + r.iBr.iX) / 2;
        for (TInt k = -1; k <= 1; k++) aP.Circle(vx + k * iView.U(6), cy, iView.U(2), KUiFg);
        }
    else aP.Icon(EIcVideoBox, (mid + r.iBr.iX) / 2, cy, is, video ? KUiFg : dim);
    }

TBool CUiPlayer::HitAv(const TPoint& aPt, TUiAction& a)
    {
    TRect r = AvRect();
    if (r.IsEmpty()) return EFalse;
    TRect hit(r.iTl.iX - iView.U(4), 0, r.iBr.iX + iView.U(4), iView.U(56));
    if (!hit.Contains(aPt)) return EFalse;
    TInt mid = (r.iTl.iX + r.iBr.iX) / 2;
    a.iType = EActAvMode;
    a.iArg = aPt.iX < mid ? 0 : 1;
    a.iBox = a.iArg == 0 ? TRect(r.iTl.iX, r.iTl.iY, mid, r.iBr.iY) : TRect(mid, r.iTl.iY, r.iBr.iX, r.iBr.iY);
    return ETrue;
    }

// ------------------------------------------------------------------ input
TBool CUiPlayer::Hit(const TPoint& aPt, TUiAction& a)
    {
    a = TUiAction();
    if (iLand) return HitLand(aPt, a);
    TInt w = iView.W(), h = iView.H();
    TInt x = aPt.iX, y = aPt.iY;
    TInt cx = w / 2;
#define BOX(t, x1, y1, x2, y2) if (x >= (x1) && x < (x2) && y >= (y1) && y < (y2)) \
        { a.iType = (t); a.iBox = TRect((x1), (y1), (x2), (y2)); return ETrue; }
    TInt ty = h - iView.U(52);
    for (TInt i = 0; i < 3; i++)
        if (y >= ty && x >= w * i / 3 && x < w * (i + 1) / 3)
            { a.iType = EActNowTab; a.iArg = i + 1; a.iBox = TRect(w * i / 3, ty, w * (i + 1) / 3, h); return ETrue; }
    BOX(EActNowClose, 0, 0, iView.U(60), iView.U(56));
    BOX(EActPlayerMenu, w - iView.U(60), 0, w, iView.U(56));
    if (HitEq(aPt, a)) return ETrue;
    if (HitAv(aPt, a)) return ETrue;
    TInt sy = iSeekY;
    if (x >= iView.U(14) && x < w - iView.U(14) && y >= sy - iView.U(20) && y < sy + iView.U(20))
        { a.iType = EActSeek; return ETrue; }
    TInt cy = iCtrlY;
    if (iTab == ENowPlayer)
        {
        TInt py = sy - iView.U(66);            // like pill top (y + 4 where seek = y + 70)
        TInt px2 = w - iView.U(24), px1 = px2 - iView.U(88);
        BOX(EActLike, px1 - iView.U(4), py - iView.U(6), px1 + iView.U(44), py + iView.U(46));
        BOX(EActDislike, px1 + iView.U(44), py - iView.U(6), px2 + iView.U(4), py + iView.U(46));
        BOX(EActToggle, cx - iView.U(40), cy - iView.U(40), cx + iView.U(40), cy + iView.U(40));
        BOX(EActPrev, cx - iView.U(102), cy - iView.U(34), cx - iView.U(42), cy + iView.U(34));
        BOX(EActNext, cx + iView.U(42), cy - iView.U(34), cx + iView.U(102), cy + iView.U(34));
        BOX(EActShuffle, iView.U(14), cy - iView.U(30), iView.U(76), cy + iView.U(30));
        BOX(EActRepeat, w - iView.U(76), cy - iView.U(30), w - iView.U(14), cy + iView.U(30));
        TInt vy = cy + iView.U(54);
        if (y >= vy - iView.U(20) && y < vy + iView.U(20))
            {
            if (x < iView.U(76)) { a.iType = EActVol; a.iArg = -1; a.iBox = TRect(0, vy - iView.U(20), iView.U(76), vy + iView.U(20)); return ETrue; }
            if (x >= w - iView.U(76)) { a.iType = EActVol; a.iArg = 1; a.iBox = TRect(w - iView.U(76), vy - iView.U(20), w, vy + iView.U(20)); return ETrue; }
            iVolX1 = iView.U(76); iVolX2 = w - iView.U(76);
            a.iType = EActVolBar; a.iBox = TRect(iVolX1, vy - iView.U(20), iVolX2, vy + iView.U(20));
            return ETrue;
            }
        return EFalse;
        }
    BOX(EActToggle, cx - iView.U(32), cy - iView.U(32), cx + iView.U(32), cy + iView.U(32));
    BOX(EActPrev, cx - iView.U(100), cy - iView.U(30), cx - iView.U(36), cy + iView.U(30));
    BOX(EActNext, cx + iView.U(36), cy - iView.U(30), cx + iView.U(100), cy + iView.U(30));
    if (y >= iView.U(50) && y < iTopH)
        { a.iType = EActNowTab; a.iArg = iTab; a.iBox = TRect(0, iView.U(50), w, iTopH); return ETrue; }
#undef BOX
    return HitList(aPt, a);
    }

// a row of the tab list (queue: jump / its menu; related: open / menu)
TBool CUiPlayer::HitList(const TPoint& aPt, TUiAction& a)
    {
    TInt w = iView.W();
    TInt x = aPt.iX, y = aPt.iY;
    if (y < iTopH || y >= iBottomY || x < iListX) return EFalse;
    TInt c = y - iTopH + iScroll.Pos();
    for (TInt r = 0; r < iRowY.Count(); r++)
        if (c >= iRowY[r] && c < iRowY[r] + iRowH[r])
            {
            TInt top = iTopH + iRowY[r] - iScroll.Pos();
            if (iRowKind[r] == ERowLyric)
                {
                // a synced line: play the song from where it starts
                const CUiLyrics* l = NULL;
                if (iView.Model().Lyrics(l) != ELoadOk || !l || !l->iSynced) return EFalse;
                TInt i = iRowArg[r];
                if (i < 0 || i >= l->iTimes.Count()) return EFalse;
                a.iType = EActLyric;
                a.iArg = l->iTimes[i];
                a.iBox = TRect(iListX, top, w, top + iRowH[r]);
                return ETrue;
                }
            if (iRowKind[r] != ERowItem || !iRowItem[r]) return EFalse;
            TBool menu = x >= w - iView.U(44);
            if (ListTab() == ENowQueue)
                { a.iType = menu ? EActQMenu : EActJump; a.iArg = iRowArg[r]; }
            else
                { a.iType = menu ? EActItemMenu : EActOpen; a.iItem = iRowItem[r]; a.iList = NULL; }
            a.iBox = menu ? TRect(w - iView.U(44), top, w, top + iRowH[r]) : TRect(iListX, top, w - iView.U(44), top + iRowH[r]);
            return ETrue;
            }
    return EFalse;
    }

// landscape: close / menu on top, the tab strip, seek bar, the control row (six equal
// slots between the seek bar ends), volume under the art, then the list rows
TBool CUiPlayer::HitLand(const TPoint& aPt, TUiAction& a)
    {
    TInt w = iView.W();
    TInt x = aPt.iX, y = aPt.iY;
    if (x < iView.U(60) && y < iView.U(56))
        { a.iType = EActNowClose; a.iBox = TRect(0, 0, iView.U(60), iView.U(56)); return ETrue; }
    if (x >= w - iView.U(60) && y < iView.U(56))
        { a.iType = EActPlayerMenu; a.iBox = TRect(w - iView.U(60), 0, w, iView.U(56)); return ETrue; }
    if (HitEq(aPt, a)) return ETrue;
    if (HitAv(aPt, a)) return ETrue;
    TInt lw = w - iListX;
    if (y >= iView.U(56) && y < iTopH && x >= iListX && lw > 0)
        {
        TInt i = (x - iListX) * 3 / lw;
        if (i > 2) i = 2;
        a.iType = EActNowTab; a.iArg = i + 1;
        a.iBox = TRect(iListX + lw * i / 3, iView.U(56), iListX + lw * (i + 1) / 3, iTopH);
        return ETrue;
        }
    if (x >= iSeekX1 - iView.U(10) && x < iSeekX2 + iView.U(10) && y >= iSeekY - iView.U(14) && y < iSeekY + iView.U(14))
        { a.iType = EActSeek; return ETrue; }
    TInt span = iSeekX2 - iSeekX1;
    if (span > 0 && y >= iCtrlY - iView.U(28) && y < iCtrlY + iView.U(28) && x >= iSeekX1 - iView.U(8) && x < iSeekX2 + iView.U(8))
        {
        static const TInt KAct[6] = { EActShuffle, EActPrev, EActToggle, EActNext, EActRepeat, EActLike };
        TInt k = x < iSeekX1 ? 0 : (x - iSeekX1) * 6 / span;
        if (k > 5) k = 5;
        a.iType = KAct[k];
        a.iBox = TRect(iSeekX1 + span * k / 6, iCtrlY - iView.U(28), iSeekX1 + span * (k + 1) / 6, iCtrlY + iView.U(28));
        return ETrue;
        }
    TInt vy = iArtY + iArtA + iView.U(36);
    if (y >= vy - iView.U(20) && y < vy + iView.U(20))
        {
        if (x < iArtX + iView.U(40))
            { a.iType = EActVol; a.iArg = -1; a.iBox = TRect(0, vy - iView.U(20), iArtX + iView.U(40), vy + iView.U(20)); return ETrue; }
        if (x >= iArtX + iArtA - iView.U(40) && x < iListX)
            { a.iType = EActVol; a.iArg = 1; a.iBox = TRect(iArtX + iArtA - iView.U(40), vy - iView.U(20), iListX, vy + iView.U(20)); return ETrue; }
        if (x >= iArtX + iView.U(40) && x < iArtX + iArtA - iView.U(40))
            {
            iVolX1 = iArtX + iView.U(32); iVolX2 = iArtX + iArtA - iView.U(32);
            a.iType = EActVolBar; a.iBox = TRect(iVolX1, vy - iView.U(20), iVolX2, vy + iView.U(20));
            return ETrue;
            }
        }
    return HitList(aPt, a);
    }

void CUiPlayer::PointerDown(const TPoint& aPt, TInt64 aT)
    {
    iDown = ETrue;
    iDownPt = aPt;
    iDownT = aT;
    iDragging = EFalse;
    iStopped = EFalse;
    iArtDown = (iLand || iTab == ENowPlayer) && TRect(iArtX, iArtY, iArtX + iArtA, iArtY + iArtA).Contains(aPt);
    iListTouch = ListTab() != ENowPlayer && aPt.iY >= iTopH && aPt.iY < iBottomY && aPt.iX >= iListX;
    if (iListTouch) iStopped = iScroll.Down(aT, aPt.iY);
    Hit(aPt, iPress);
    if (iPress.iType == EActSeek)
        {
        iSeeking = ETrue;
        PointerDrag(aPt, aT);
        }
    else if (iPress.iType == EActVolBar)
        {
        iVolSeeking = ETrue;
        PointerDrag(aPt, aT);
        }
    iView.Redraw();
    }

void CUiPlayer::PointerDrag(const TPoint& aPt, TInt64 aT)
    {
    if (!iDown) return;
    if (iVolSeeking)
        {
        // the slider: 0..10 steps like the volume keys
        TInt x = Max(iVolX1, Min(iVolX2, aPt.iX));
        TInt step = ((x - iVolX1) * 10 + (iVolX2 - iVolX1) / 2) / Max(1, iVolX2 - iVolX1);
        if (step * 100 != iView.Model().VolumePermille()) iView.Model().Command(ECmdVolumeSet, NULL, step);
        iView.Redraw();
        return;
        }
    if (iSeeking)
        {
        TInt bx1 = iSeekX1, bx2 = iSeekX2;
        TInt x = Max(bx1, Min(bx2, aPt.iX));
        iSeekMs = (TInt)((TInt64)(x - bx1) * iView.Model().DurationMs() / (bx2 - bx1));
        iView.Redraw();
        return;
        }
    if (!iDragging)
        {
        if (Abs(aPt.iX - iDownPt.iX) < iView.U(10) && Abs(aPt.iY - iDownPt.iY) < iView.U(10)) return;
        iDragging = ETrue;
        }
    if (iListTouch)
        {
        iScroll.Drag(aT, aPt.iY);
        if (ListTab() == ENowLyrics) iLyrAuto = EFalse;
        }
    iView.Redraw();
    }

void CUiPlayer::PointerUp(const TPoint& aPt, TInt64 aT)
    {
    if (!iDown) return;
    iDown = EFalse;
    if (iVolSeeking)
        {
        iVolSeeking = EFalse;
        iPress.iType = EActNone;
        iView.Redraw();
        return;
        }
    if (iSeeking)
        {
        iSeeking = EFalse;
        iView.Model().Command(ECmdSeekMs, NULL, iSeekMs);
        iView.Redraw();
        return;
        }
    if (iDragging)
        {
        if (iListTouch) iScroll.Up(aT, aPt.iY);
        // a sideways swipe on the cover: left = next song, right = previous
        else if (iArtDown && Abs(aPt.iX - iDownPt.iX) > iView.U(70) && Abs(aPt.iX - iDownPt.iX) > 2 * Abs(aPt.iY - iDownPt.iY))
            iView.Model().Command(aPt.iX < iDownPt.iX ? ECmdNext : ECmdPrev, NULL, 0);
        // a swipe down on the player closes it (like the down arrow)
        else if (aPt.iY - iDownPt.iY > iView.U(120) && Abs(aPt.iX - iDownPt.iX) < iView.U(80))
            {
            TUiAction a;
            a.iType = EActNowClose;
            iView.DoAction(a);
            }
        iDragging = EFalse;
        iView.Redraw();
        return;
        }
    if (iStopped || iPress.iType == EActNone) { iView.Redraw(); return; }
    TUiAction a = iPress;
    iPress.iType = EActNone;
    if (aT - iDownT > 600000 && a.iType == EActJump) a.iType = EActQMenu;
    if (a.iType == EActNowTab)
        SetTab(a.iArg);
    else if (a.iType == EActLyric)
        {
        // follow the lyrics again from the tapped line, highlighted at once
        iView.Model().Command(ECmdSeekMs, NULL, Max(0, a.iArg));
        iLyrAuto = ETrue;
        TInt cur = CurrentLine();
        for (TInt r = 0; r < iRowKind.Count(); r++)
            if (iRowKind[r] == ERowLyric) iTiles->Invalidate(iRowY[r], iRowY[r] + iRowH[r]);
        iCurLine = cur;
        FollowLyrics(ETrue);
        }
    else
        {
        if (a.iType == EActLike || a.iType == EActDislike) a.iItem = iView.Model().Current();
        iView.DoAction(a);
        }
    iView.Redraw();
    }

TBool CUiPlayer::Animate(TInt64 aNow)
    {
    return iScroll.Step(aNow);
    }

TBool CUiPlayer::Busy() const
    {
    return iDown || iScroll.Moving();
    }

TBool CUiPlayer::Key(TInt aScan)
    {
    if (ListTab() != ENowPlayer && (aScan == EStdKeyUpArrow || aScan == EStdKeyDownArrow))
        {
        iScroll.AnimateTo(iScroll.Pos() + iView.U(120) * (aScan == EStdKeyDownArrow ? 1 : -1), UiNowUs());
        if (ListTab() == ENowLyrics) iLyrAuto = EFalse;
        iView.Redraw();
        return ETrue;
        }
    return EFalse;
    }

TBool CUiPlayer::Idle()
    {
    if (ListTab() == ENowPlayer) return EFalse;
    return iTiles->Prerender(iScroll.Pos(), iBottomY - iTopH, iTotal);
    }

void CUiPlayer::Activated()
    {
    iVisible = ETrue;
    iStaticDirty = ETrue;
    BuildList();
    if (ListTab() == ENowLyrics) { iLyrAuto = ETrue; FollowLyrics(EFalse); }
    }

void CUiPlayer::Deactivated()
    {
    iVisible = EFalse;
    iDown = EFalse;
    iSeeking = EFalse;
    iScroll.Stop();
    }

void CUiPlayer::ModelChanged(TInt aWhat, TInt aFeed)
    {
    if (aWhat & EChgEq) iStaticDirty = ETrue;      // the equaliser button shows on / off
    if (aWhat & EChgPlayer) iStaticDirty = ETrue;      // the volume bar follows the keys too
    if (aWhat & EChgPlayer)
        {
        iStaticDirty = ETrue;
        if (iTab == ENowRelated)
            iView.Model().Request(EFeedRelated, iView.Model().Current(), KNullDesC, 0);
        if (ListTab() != ENowPlayer) BuildList();
        }
    if ((aWhat & EChgQueue) && ListTab() == ENowQueue) BuildList();
    if ((aWhat & EChgLyrics) && ListTab() == ENowLyrics) { BuildList(); FollowLyrics(EFalse); }
    if ((aWhat & EChgFeed) && (aFeed == EFeedRelated || aFeed < 0) && ListTab() == ENowRelated) BuildList();
    if ((aWhat & EChgPosition) && ListTab() == ENowLyrics)
        {
        TInt cur = CurrentLine();
        if (cur != iCurLine)
            {
            // repaint the old and the new current line only
            for (TInt r = 0; r < iRowKind.Count(); r++)
                if (iRowKind[r] == ERowLyric && (iRowArg[r] == cur || iRowArg[r] == iCurLine))
                    iTiles->Invalidate(iRowY[r], iRowY[r] + iRowH[r]);
            iCurLine = cur;
            if (!iDown) FollowLyrics(ETrue);
            }
        }
    if (iVisible && (aWhat & (EChgPlayer | EChgPosition | EChgQueue | EChgLyrics | EChgFeed)))
        iView.Redraw();
    }

void CUiPlayer::ThumbReady(const TDesC8& aUrl)
    {
    const CUiItem* it = iView.Model().Current();
    if (it && *it->iThumb == aUrl) iStaticDirty = ETrue;
    for (TInt r = 0; r < iRowItem.Count(); r++)
        if (iRowItem[r] && *iRowItem[r]->iThumb == aUrl)
            iTiles->Invalidate(iRowY[r], iRowY[r] + iRowH[r]);
    }
