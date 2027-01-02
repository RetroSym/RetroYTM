#include "about_view.h"
#include <eikenv.h>
#include <eikappui.h>
#include <gdi.h>
#include "app.hrh"

// https://github.com/RetroSym/RetroYTM#support as a QR code: one number a row, bit 0 is the left module.
// Made with the Python qrcode package (error level L, no border), the same as RetroTube S60v3's
// "qrencode -l L -m 0"; change the address and the code together.
_LIT(KSupport1, "https://github.com/RetroSym/");
_LIT(KSupport2, "RetroYTM#support");
enum { KQrSize = 29 };
static const TUint32 KQr[KQrSize] = {
    0x1fd8147f, 0x1047a541, 0x1755d05d, 0x1752775d, 0x175fc25d, 0x1052bb41,
    0x1fd5557f, 0x0011ce00, 0x0aa1ebdf, 0x11d9d481, 0x0107c5ca, 0x0a08d03e,
    0x061376f1, 0x11f3c22e, 0x07359979, 0x09f90d81, 0x06aa686b, 0x15ef573b,
    0x05d08275, 0x08701421, 0x1dfff1f9, 0x1f172300, 0x075af97f, 0x0919ca41,
    0x15f1fd5d, 0x1e19535d, 0x0fffb75d, 0x0ab58141, 0x05cae77f
};

CAboutView::CAboutView(MAboutObserver& aObs) : iObs(aObs), iCloser(NULL), iStacked(EFalse) {}

CAboutView* CAboutView::NewL(MAboutObserver& aObs)
{
    CAboutView* v = new (ELeave) CAboutView(aObs);
    CleanupStack::PushL(v);
    v->ConstructL();
    CleanupStack::Pop(v);
    return v;
}

void CAboutView::ConstructL()
{
    iCloser = new (ELeave) CAsyncCallBack(TCallBack(CloseCb, this), CActive::EPriorityStandard);
    CreateWindowL();
    SetRect(iEikonEnv->EikAppUi()->ApplicationRect());   // the whole screen, over the status bar too
    iCoeEnv->AppUi()->AddToStackL(this, ECoeStackPriorityDialog);
    iStacked = ETrue;
    Window().SetOrdinalPosition(0);
    ActivateL();
    DrawNow();
}

CAboutView::~CAboutView()
{
    if (iStacked) iCoeEnv->AppUi()->RemoveFromStack(this);
    delete iCloser;
}

void CAboutView::Draw(const TRect& /*aRect*/) const
{
    CWindowGc& gc = SystemGc();
    const TRect r = Rect();
    gc.SetPenStyle(CGraphicsContext::ENullPen);
    gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    gc.SetBrushColor(TRgb(0x141414));
    gc.DrawRect(r);

    const CFont* big = iEikonEnv->TitleFont();
    const CFont* mid = iEikonEnv->NormalFont();
    const TInt line = mid->HeightInPixels() * 3 / 2, bigLine = big->HeightInPixels() * 3 / 2;
    const TBool wide = r.Width() > r.Height();           // landscape: text left, code right
    const TInt textW = wide ? r.Width() / 2 : r.Width();
    const TInt qrAreaW = wide ? r.Width() - textW : r.Width();

    TBuf<40> ver;
    ver.Copy(_L8("RetroYTM " RYTMN_VERSION));
    struct TLine { const TDesC* t; TBool big; TBool dim; };
    _LIT(KMade, "Made by"); _LIT(KName, "Manoj Anasuri"); _LIT(KFree, "Free app. Support:");
    _LIT(KNot, "Unofficial, not made by YouTube"); _LIT(KClose, "Tap to close");
    const TLine lines[] = { { &ver, ETrue, EFalse }, { NULL, EFalse, EFalse }, { &KMade(), EFalse, ETrue },
                            { &KName(), EFalse, EFalse }, { NULL, EFalse, EFalse }, { &KFree(), EFalse, ETrue },
                            { &KSupport1(), EFalse, EFalse }, { &KSupport2(), EFalse, EFalse } };
    const TInt nLines = sizeof lines / sizeof lines[0];
    TInt textH = 0;
    for (TInt i = 0; i < nLines; i++) textH += !lines[i].t ? line / 2 : (lines[i].big ? bigLine : line);

    // the code: 4 light modules around it, as big as fits
    const TInt availH = wide ? r.Height() - 2 * line : r.Height() - textH - 3 * line;
    TInt mod = Min(qrAreaW - line, availH) / (KQrSize + 8);
    if (mod < 2) mod = 2;
    const TInt side = mod * (KQrSize + 8);

    TInt y = wide ? r.iTl.iY + (r.Height() - textH - line) / 2 : r.iTl.iY + (r.Height() - textH - side - 2 * line) / 2;
    if (y < r.iTl.iY + line / 2) y = r.iTl.iY + line / 2;
    gc.SetBrushStyle(CGraphicsContext::ENullBrush);
    gc.SetPenStyle(CGraphicsContext::ESolidPen);
    for (TInt i = 0; i < nLines; i++) {
        if (!lines[i].t) { y += line / 2; continue; }
        const CFont* f = lines[i].big ? big : mid;
        const TInt h = lines[i].big ? bigLine : line;
        gc.UseFont(f);
        gc.SetPenColor(lines[i].dim ? TRgb(0xA0A0A0) : TRgb(0xFFFFFF));
        TRect tr(r.iTl.iX, y, r.iTl.iX + textW, y + h);
        gc.DrawText(*lines[i].t, tr, (h + f->AscentInPixels() - f->DescentInPixels()) / 2, CGraphicsContext::ECenter);
        gc.DiscardFont();
        y += h;
    }
    TInt qx, qy;
    if (wide) { qx = r.iTl.iX + textW + (qrAreaW - side) / 2; qy = r.iTl.iY + (r.Height() - side) / 2; }
    else { qx = r.iTl.iX + (r.Width() - side) / 2; qy = y + line / 2; }
    gc.SetPenStyle(CGraphicsContext::ENullPen);
    gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    gc.SetBrushColor(KRgbWhite);
    gc.DrawRect(TRect(TPoint(qx, qy), TSize(side, side)));
    gc.SetBrushColor(KRgbBlack);
    for (TInt j = 0; j < KQrSize; j++)
        for (TInt i = 0; i < KQrSize; i++)
            if ((KQr[j] >> i) & 1) gc.DrawRect(TRect(TPoint(qx + (i + 4) * mod, qy + (j + 4) * mod), TSize(mod, mod)));

    // what it is, and how to close it, at the bottom
    gc.SetBrushStyle(CGraphicsContext::ENullBrush);
    gc.SetPenStyle(CGraphicsContext::ESolidPen);
    gc.UseFont(mid);
    gc.SetPenColor(TRgb(0x808080));
    TInt by = r.iBr.iY - 2 * line;
    if (!wide && by < qy + side) by = qy + side;
    TRect b1(r.iTl.iX, by, r.iTl.iX + textW, by + line), b2(r.iTl.iX, by + line, r.iTl.iX + textW, by + 2 * line);
    TInt base = (line + mid->AscentInPixels() - mid->DescentInPixels()) / 2;
    gc.DrawText(KNot, b1, base, CGraphicsContext::ECenter);
    gc.DrawText(KClose, b2, base, CGraphicsContext::ECenter);
    gc.DiscardFont();
}

void CAboutView::HandlePointerEventL(const TPointerEvent& aEvent)
{
    if (aEvent.iType == TPointerEvent::EButton1Up) Close();
}

TKeyResponse CAboutView::OfferKeyEventL(const TKeyEvent& /*aKey*/, TEventCode aType)
{
    if (aType == EEventKey) Close();
    return EKeyWasConsumed;              // nothing reaches the pages under it
}

void CAboutView::HandleResourceChange(TInt aType)
{
    CCoeControl::HandleResourceChange(aType);
    SetRect(iEikonEnv->EikAppUi()->ApplicationRect());   // turned: fill the new screen
    DrawDeferred();
}

void CAboutView::Close()
{
    if (!iCloser->IsActive()) iCloser->CallBack();
}

TInt CAboutView::CloseCb(TAny* aSelf)
{
    CAboutView* v = (CAboutView*)aSelf;
    v->iObs.AboutClosed();               // deletes v
    return 0;
}
