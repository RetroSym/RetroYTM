#include "karaoke_view.h"
#include <eikenv.h>
#include <eikappui.h>
#include <gdi.h>
#include <w32std.h>
#include "ui_model.h"

CKaraokeView::CKaraokeView(MKaraokeHost& aHost)
    : iHost(aHost), iCloser(NULL), iTick(NULL), iStacked(EFalse), iBig(NULL), iMid(NULL) {}

CKaraokeView* CKaraokeView::NewL(MKaraokeHost& aHost)
{
    CKaraokeView* v = new (ELeave) CKaraokeView(aHost);
    CleanupStack::PushL(v);
    v->ConstructL();
    CleanupStack::Pop(v);
    return v;
}

void CKaraokeView::ConstructL()
{
    iCloser = new (ELeave) CAsyncCallBack(TCallBack(CloseCb, this), CActive::EPriorityStandard);
    CreateWindowL();
    SetRect(iEikonEnv->EikAppUi()->ApplicationRect());
    CWsScreenDevice* sd = iCoeEnv->ScreenDevice();
    TInt w = Min(Rect().Width(), Rect().Height());
    TFontSpec big(KNullDesC, Max(22, w * 9 / 100));
    big.iFontStyle.SetStrokeWeight(EStrokeWeightBold);
    sd->GetNearestFontToDesignHeightInPixels(iBig, big);
    TFontSpec mid(KNullDesC, Max(16, w * 6 / 100));
    sd->GetNearestFontToDesignHeightInPixels(iMid, mid);
    iCoeEnv->AppUi()->AddToStackL(this, ECoeStackPriorityDialog);
    iStacked = ETrue;
    Window().SetOrdinalPosition(0);
    ActivateL();
    iTick = CPeriodic::NewL(CActive::EPriorityStandard);
    iTick->Start(100000, 100000, TCallBack(TickCb, this));   // the colour fill moves 10 times a second
    DrawNow();
}

CKaraokeView::~CKaraokeView()
{
    delete iTick;
    if (iStacked) iCoeEnv->AppUi()->RemoveFromStack(this);
    delete iCloser;
    CWsScreenDevice* sd = iCoeEnv->ScreenDevice();
    if (iBig) sd->ReleaseFont(iBig);
    if (iMid) sd->ReleaseFont(iMid);
}

TInt CKaraokeView::TickCb(TAny* aSelf)
{
    ((CKaraokeView*)aSelf)->DrawDeferred();
    return 0;
}

TRect CKaraokeView::VoiceRect() const
{
    const TRect r = Rect();
    const TInt h = iEikonEnv->NormalFont()->HeightInPixels() * 3;
    return TRect(r.iTl.iX, r.iBr.iY - h, r.iBr.iX, r.iBr.iY);
}

// aText centred in lines of the width, word by word; aFillPm > 0: the first aFillPm/1000 of
// the text (by width) in aFillCol
void CKaraokeView::DrawWrapped(CWindowGc& aGc, const CFont* aFont, const TDesC& aText, TInt aY, TInt aMaxLines,
                               TRgb aCol, TInt aFillPm, TRgb aFillCol, TInt& aUsedH) const
{
    const TRect r = Rect();
    const TInt maxW = r.Width() - r.Width() / 10;
    const TInt lh = aFont->HeightInPixels() * 5 / 4;
    // the lines: (start, length) pairs
    TInt st[4], ln[4], n = 0;
    TInt pos = 0;
    while (pos < aText.Length() && n < aMaxLines && n < 4) {
        TInt end = pos, lastSpace = -1;
        while (end < aText.Length()) {
            if (aText[end] == ' ') lastSpace = end;
            if (aFont->TextWidthInPixels(aText.Mid(pos, end - pos + 1)) > maxW) break;
            end++;
        }
        TInt len;
        if (end >= aText.Length()) len = aText.Length() - pos;
        else if (lastSpace > pos) len = lastSpace - pos;
        else len = Max(1, end - pos);
        st[n] = pos; ln[n] = len; n++;
        pos += len;
        while (pos < aText.Length() && aText[pos] == ' ') pos++;
    }
    TInt totalW = 0;
    for (TInt i = 0; i < n; i++) totalW += aFont->TextWidthInPixels(aText.Mid(st[i], ln[i]));
    TInt fillW = aFillPm > 0 ? totalW * Min(aFillPm, 1000) / 1000 : 0;
    aGc.UseFont(aFont);
    aGc.SetBrushStyle(CGraphicsContext::ENullBrush);
    aGc.SetPenStyle(CGraphicsContext::ESolidPen);
    for (TInt i = 0; i < n; i++) {
        TPtrC part(aText.Mid(st[i], ln[i]));
        TInt w = aFont->TextWidthInPixels(part);
        TInt x = r.iTl.iX + (r.Width() - w) / 2;
        TInt base = aY + i * lh + aFont->AscentInPixels();
        aGc.SetPenColor(aCol);
        aGc.DrawText(part, TPoint(x, base));
        if (fillW > 0) {
            TInt here = Min(fillW, w);
            aGc.SetClippingRect(TRect(x, aY + i * lh, x + here, aY + (i + 1) * lh));
            aGc.SetPenColor(aFillCol);
            aGc.DrawText(part, TPoint(x, base));
            aGc.CancelClippingRect();
            fillW -= here;
        }
    }
    aGc.DiscardFont();
    aUsedH = n * lh;
}

void CKaraokeView::Draw(const TRect& /*aRect*/) const
{
    CWindowGc& gc = SystemGc();
    const TRect r = Rect();
    gc.SetPenStyle(CGraphicsContext::ENullPen);
    gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    gc.SetBrushColor(TRgb(0x0E0E0E));
    gc.DrawRect(r);
    const CFont* small = iEikonEnv->NormalFont();
    const TInt sline = small->HeightInPixels() * 3 / 2;
    const TRgb acc(0x30A0F0);            // TRgb is 0xBBGGRR: the app's amber, F0A030
    const TRgb white(0xFFFFFF), grey(0xA8A8A8), dim(0x707070);
    TInt used = 0;

    // the song, at the top
    TBuf<128> title;
    iHost.KaraokeTitle(title);
    DrawWrapped(gc, small, title, r.iTl.iY + sline / 2, 1, grey, 0, grey, used);

    const CUiLyrics* ly = NULL;
    TInt st = iHost.KaraokeLyrics(ly);
    const TInt pos = iHost.KaraokePosMs();
    const TRect vr = VoiceRect();
    const TInt top = r.iTl.iY + 2 * sline, bottom = vr.iTl.iY - sline;
    if (!ly || ly->iLines.Count() == 0) {
        TPtrC msg(st == ELoadBusy ? _L("Looking for the lyrics...") : _L("No lyrics for this song"));
        DrawWrapped(gc, iMid, msg, top + (bottom - top) / 2 - iMid->HeightInPixels(), 2, grey, 0, grey, used);
    } else {
        // the line now: the last one whose time has come (unsynced: by how far the song is)
        const TInt n = ly->iLines.Count();
        TInt cur = 0, fill = 0;
        if (ly->iSynced && ly->iTimes.Count() == n) {
            cur = -1;
            for (TInt i = 0; i < n; i++) if (ly->iTimes[i] <= pos) cur = i;
            if (cur >= 0) {
                TInt t0 = ly->iTimes[cur];
                TInt t1 = cur + 1 < n ? ly->iTimes[cur + 1] : Max(t0 + 4000, iHost.KaraokeDurMs());
                // the fill runs through the line in its time, at most 6 s (then it waits for the next)
                TInt span = Min(t1 - t0, 6000);
                fill = span > 0 ? Min(1000, (pos - t0) * 1000 / span) : 1000;
            }
        } else {
            TInt dur = iHost.KaraokeDurMs();
            cur = dur > 0 ? Min(n - 1, (TInt)((TInt64)pos * n / dur)) : 0;
        }
        TInt y = top;
        const TInt midLine = iMid->HeightInPixels() * 5 / 4;
        // the line before
        if (cur >= 1 && ly->iLines[cur - 1]) DrawWrapped(gc, iMid, *ly->iLines[cur - 1], y, 1, dim, 0, dim, used);
        y += midLine + midLine / 2;
        if (cur >= 0) {
            DrawWrapped(gc, iBig, *ly->iLines[cur], y, 3, white, ly->iSynced ? Max(1, fill) : 0, acc, used);
            y += used + midLine / 2;
        } else {
            DrawWrapped(gc, iBig, _L("..."), y, 1, dim, 0, dim, used);   // before the first line
            y += used + midLine / 2;
        }
        // the next ones, while there is room
        for (TInt i = cur + 1; i < n && y + midLine <= bottom; i++) {
            if (!ly->iLines[i]) continue;
            DrawWrapped(gc, iMid, *ly->iLines[i], y, 2, grey, 0, grey, used);
            y += used + midLine / 4;
        }
        if (!ly->iSynced) {
            TInt u;
            DrawWrapped(gc, small, _L("These lyrics have no timing: the line follows the song roughly"), bottom, 1, dim, 0, dim, u);
        }
    }

    // the voice strip
    gc.SetPenStyle(CGraphicsContext::ENullPen);
    gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    gc.SetBrushColor(TRgb(0x222222));
    gc.DrawRect(vr);
    TInt v = iHost.KaraokeVoice();
    TPtrC l1(v == EKvCut ? _L("Singer's voice: turned down") : v == EKvOff ? _L("Singer's voice: as recorded") :
             v == EKvMono ? _L("Singer's voice: this song is mono, it can't be turned down") :
             _L("Singer's voice: only phone FLAC, MP3, Ogg or Opus files"));
    TPtrC l2(v == EKvCut ? _L("Tap here to bring it back. Tap above to close") :
             v == EKvOff ? _L("Tap here to turn it down. Tap above to close") : _L("Tap to close"));
    DrawWrapped(gc, small, l1, vr.iTl.iY + sline / 4, 1, v == EKvCut ? acc : white, 0, white, used);
    DrawWrapped(gc, small, l2, vr.iTl.iY + sline / 4 + sline, 1, grey, 0, grey, used);
}

void CKaraokeView::HandlePointerEventL(const TPointerEvent& aEvent)
{
    if (aEvent.iType != TPointerEvent::EButton1Up) return;
    TInt v = iHost.KaraokeVoice();
    if (VoiceRect().Contains(aEvent.iPosition) && (v == EKvCut || v == EKvOff)) {
        iHost.KaraokeToggleVoice();
        DrawDeferred();
        return;
    }
    Close();
}

TKeyResponse CKaraokeView::OfferKeyEventL(const TKeyEvent& /*aKey*/, TEventCode aType)
{
    if (aType == EEventKey) Close();
    return EKeyWasConsumed;
}

void CKaraokeView::HandleResourceChange(TInt aType)
{
    CCoeControl::HandleResourceChange(aType);
    SetRect(iEikonEnv->EikAppUi()->ApplicationRect());
    DrawDeferred();
}

void CKaraokeView::Close()
{
    if (!iCloser->IsActive()) iCloser->CallBack();
}

TInt CKaraokeView::CloseCb(TAny* aSelf)
{
    CKaraokeView* v = (CKaraokeView*)aSelf;
    v->iHost.KaraokeClosed();            // deletes v
    return 0;
}
