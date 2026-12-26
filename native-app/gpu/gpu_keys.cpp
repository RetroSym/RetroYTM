// gpu_keys: the keyboard of the graphics-chip screens (gpu_ui.h). Live: it types into the search page
// above it. Else it brings its own line: a name for a playlist, for example.
#include "gpu_ui.h"
#include "ui_gfx.h"

const TUint32 KWhite = 0xFFFFFF;
enum { KKeyShift = 1, KKeyNum = 2, KKeyBack = 8, KKeyGo = 13 };
const TReal32 KPanelH = 112;

TReal32 CGpuUi::KeysH() const { return Land() ? 4 * 41 + 10 : 4 * 52 + 12; }

void CGpuUi::Keyboard(const TDesC& aPrompt, const TDesC& aText, TInt aMax, TBool aLive)
    {
    iKbPrompt.Copy(aPrompt.Left(iKbPrompt.MaxLength()));
    iKbMax = Min(aMax, iKbText.MaxLength());
    iKbText.Copy(aText.Left(iKbMax));
    iKbLive = aLive;
    iKbShift = iKbNum = EFalse;
    iKbKey = 0;
    iKbTo = 1;
    iKbVel = 0;
    LetGo();
    Kick();
    }

void CGpuUi::HideKeys()
    {
    if (iKbTo <= 0) return;
    iKbTo = 0;
    iKbKey = 0;
    Kick();
    if (!iKbLive) iHost.GpuTextDone(EFalse, iKbText);       // someone waits for it
    }

void CGpuUi::Typed()
    {
    if (iKbLive) iHost.GpuTyped(iKbText);
    Kick();
    }

void CGpuUi::KeyDown(TInt aKey)
    {
    iKbKey = aKey;
    iKbRep = (TInt64)User::NTickCount() * 1000 + 420000;
    switch (aKey)
        {
    case KKeyShift: iKbShift = !iKbShift; break;
    case KKeyNum: iKbNum = !iKbNum; break;
    case KKeyGo: break;                     // when the finger lifts
    case KKeyBack:
        if (!iKbText.Length()) break;
        iKbText.SetLength(iKbText.Length() - 1);
        Typed();
        break;
    default:
        if (iKbText.Length() >= iKbMax) break;
        iKbText.Append((TText)aKey);
        iKbShift = EFalse;
        Typed();
        break;
        }
    }

void CGpuUi::KeyUp()
    {
    TInt k = iKbKey;
    iKbKey = 0;
    if (k != KKeyGo || iKbTo <= 0) return;
    iKbTo = 0;
    iHost.GpuTextDone(ETrue, iKbText);      // last: it may open a page
    }

// the end of the text when it is longer than its line, and the cursor
void CGpuUi::DrawTyped(const TDesC& aText, const TDesC& aHint, TReal32 x, TReal32 y, TReal32 w, TBool aCursor)
    {
    TPtrC t(aText);
    while (aCursor && t.Length() > 1 && iText->Width(EFRow, t) > w - 6) t.Set(t.Mid(1));
    iText->Draw(EFRow, t.Length() ? t : TPtrC(aHint), x + (aCursor && !t.Length() ? 6 : 0), y, t.Length() ? KWhite : 0x77777C, 1, w);
    // a space at the end has a width too
    if (aCursor) iGl->Rect(iGl->White(), x + (t.Length() ? iText->Width(EFRow, t) + 1 : 0), y - 10, 2, 20, KUiAcc, KUiAcc, 1, 0, 0.01f);
    }

void CGpuUi::DrawKey(TInt aKey, const TDesC& aLabel, TReal32 x, TReal32 y, TReal32 w, TReal32 h)
    {
    TBool on = iKbKey == aKey, go = aKey == KKeyGo;
    TUint32 c = go ? KUiAcc : (aKey < 32 ? 0x2A2A2E : 0x3C3C41);
    if (on) c = go ? 0xC07818 : 0x68686E;
    if (aKey == KKeyShift && iKbShift) c = 0xD8D8DC;
    iGl->Rect(iGl->White(), x + 2, y + 3, w - 4, h - 6, c, c, 1, 6, 1.4f);
    TReal32 cx = x + w / 2, cy = y + h / 2;
    if (aKey == KKeyBack)
        {
        // an arrow to the left
        iText->Icon(EIcBack, 22, cx, cy, KWhite, 1);
        }
    else if (aKey == KKeyShift)
        {
        TUint32 k = iKbShift ? 0x1A1A1C : KWhite;
        for (TInt i = 0; i < 5; i++) iGl->Rect(iGl->White(), cx - 1.5f - i * 1.7f, cy - 8 + i * 1.7f, 3 + i * 3.4f, 2, k, k, 1, 0, 0.6f);
        iGl->Rect(iGl->White(), cx - 3.5f, cy, 7, 8, k, k, 1, 0, 0.6f);
        }
    else iText->Draw(aKey > 32 ? EFTitle : EFRowB, aLabel, cx, cy, go ? KUiAccInk : KWhite, 1, 0, CGpuText::ECentre);
    Hot(AKey, aKey, x, y, w, h);
    }

void CGpuUi::DrawKeys()
    {
    if (iKb <= 0) return;
    TReal32 w = iGl->W(), h = iGl->H(), kh = KeysH(), y = h - kh * iKb;
    if (!iKbLive)
        {
        iGl->Rect(iGl->White(), 0, 0, w, h, 0, 0, 0.62f * iKb, 0, 0.01f);
        if (iKbTo > 0) Hot(AKbOut, 0, 0, 0, w, h);
        TReal32 py = h - (kh + KPanelH) * iKb;
        iGl->Rect(iGl->White(), 0, py, w, KPanelH + 20, 0x26262A, 0x1E1E21, 1, 14, 1.4f);
        Hot(ADead, 0, 0, py, w, KPanelH + kh);
        iText->Draw(EFRowB, iKbPrompt, 20, py + 28, KWhite, 1, w - 40);
        iGl->Rect(iGl->White(), 14, py + 52, w - 28, 40, 0x101012, 0x101012, 1, 8, 1.4f);
        DrawTyped(iKbText, KNullDesC, 28, py + 72, w - 60, ETrue);
        }
    iGl->Rect(iGl->White(), 0, y, w, kh + 4, 0x1A1A1D, 0x141416, 1, 0, 0.01f);
    Hot(ADead, 0, 0, y, w, kh);
    _LIT(KA, "qwertyuiopasdfghjklzxcvbnm");
    _LIT(KN, "1234567890@#&-_()/:+'\"!?*=");
    static const TInt KRow[] = { 0, 10, 19, 26 };
    TReal32 rh = Land() ? 41 : 52, p = (w - 6) / 10;
    TPtrC set(iKbNum ? KN() : KA());
    TReal32 bx = 0, by = 0;
    TInt big = 0;
    for (TInt r = 0; r < 3; r++)
        {
        TInt n = KRow[r + 1] - KRow[r];
        TReal32 x = (w - n * p) / 2, yy = y + 6 + r * rh;
        for (TInt i = 0; i < n; i++, x += p)
            {
            TChar c(set[KRow[r] + i]);
            if (iKbShift && !iKbNum) c = User::UpperCase(c);
            TBuf<1> t;
            t.Append(c);
            DrawKey((TUint)c, t, x, yy, p, rh);
            if (iKbKey > 32 && iKbKey == (TInt)(TUint)c) { big = iKbKey; bx = x + p / 2; by = yy; }
            }
        }
    TReal32 y3 = y + 6 + 2 * rh, side = (w - 6 - 7 * p) / 2;
    if (!iKbNum) DrawKey(KKeyShift, KNullDesC, 3, y3, side, rh);
    DrawKey(KKeyBack, KNullDesC, w - 3 - side, y3, side, rh);
    TReal32 y4 = y3 + rh, x = 3, gw = p * 2.3f, nw = p * 1.5f;
    DrawKey(KKeyNum, iKbNum ? _L("abc") : _L("123"), x, y4, nw, rh);
    x += nw;
    DrawKey(',', _L(","), x, y4, p, rh);
    x += p;
    TReal32 sw = w - 3 - gw - p - x;
    DrawKey(32, _L("space"), x, y4, sw, rh);
    DrawKey('.', _L("."), x + sw, y4, p, rh);
    TBool offline = M().Setting(ESetOfflineMode);
    DrawKey(KKeyGo, !iKbLive ? _L("OK") : (offline ? _L("Done") : _L("Search")), w - 3 - gw, y4, gw, rh);
    if (big)
        {
        // the letter under the finger, over it
        TBuf<1> t;
        t.Append((TText)big);
        TReal32 x0 = Lim(bx - 24, 2, w - 50);
        iGl->Shadow(x0, by - 48, 48, 50, 12, 0.5f);
        iGl->Rect(iGl->White(), x0, by - 48, 48, 50, 0x68686E, 0x55555A, 1, 9, 1.4f);
        iText->Draw(EFHead, t, x0 + 24, by - 24, KWhite, 1, 0, CGpuText::ECentre);
        }
    }

// a held backspace goes on
void CGpuUi::StepKeys(TInt64 aNow)
    {
    if (iKbKey != KKeyBack || !iDown || aNow < iKbRep || !iKbText.Length()) return;
    iKbRep = aNow + 55000;
    iKbText.SetLength(iKbText.Length() - 1);
    Typed();
    }
