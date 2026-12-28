// cl_lyrics: the Lyrics tab of Now playing, see cl_pages.h
#include <aknsconstants.h>
#include <aknutils.h>
#include <aknsutils.h>
#include <aknsdrawutils.h>
#include <aknsbasicbackgroundcontrolcontext.h>
#include "cl_pages.h"

const TInt KStepUs = 33000;

static const CFont* Font(TInt aLine)
    { return AknLayoutUtils::FontFromId(aLine < 0 ? EAknLogicalFontSecondaryFont : EAknLogicalFontPrimaryFont); }

void CLyricsPage::ConstructL(const TRect& aRect, MObjectProvider* aParent)
    {
    SetMopParent(aParent);
    CreateWindowL();
    EnableDragEvents();
    iBg = CAknsBasicBackgroundControlContext::NewL(KAknsIIDQsnBgAreaMain, aRect, EFalse);
    iTimer = CPeriodic::NewL(CActive::EPriorityStandard);
    SetRect(aRect);
    ActivateL();
    }

CLyricsPage::~CLyricsPage()
    {
    delete iTimer;
    delete iBg;
    delete iNote;
    delete iText;
    iLines.ResetAndDestroy();
    iTimes.Close();
    iRows.Close();
    }

void CLyricsPage::FillL(MUiModel& aModel)
    {
    const CUiLyrics* l = NULL;
    TInt st = aModel.Lyrics(l);
    iLines.ResetAndDestroy();
    iTimes.Reset();
    delete iNote;
    iNote = NULL;
    iLine = -1;
    iTop = iSpeed = 0;
    iFollow = ETrue;
    if (st == ELoadOk && l && l->iLines.Count())
        {
        for (TInt i = 0; i < l->iLines.Count(); i++)
            {
            HBufC* t = l->iLines[i]->AllocLC();
            iLines.AppendL(t);
            CleanupStack::Pop(t);
            }
        if (l->iSynced && l->iTimes.Count() == iLines.Count())
            for (TInt i = 0; i < l->iTimes.Count(); i++) iTimes.AppendL(l->iTimes[i]);
        }
    else
        iNote = (!aModel.Current() ? _L("No song yet") : (st == ELoadBusy ? _L("Loading lyrics...") :
                 (st == ELoadError ? _L("Could not load lyrics") : _L("No lyrics for this song")))).AllocL();
    WrapL();
    Position(aModel);
    }

void CLyricsPage::AddL(const TDesC& aText, TInt aLine, TInt& aY)
    {
    const CFont* f = Font(aLine);
    // not AknTextUtils::WrapToArrayL: on the 808 it never comes back from some lines
    TInt room = Size().iWidth - 2 * f->HeightInPixels();
    TPtrC left(aText);
    do                                              // a pause in the song has no text: an empty row
        {
        TInt n = f->TextCount(left, room), next;
        if (n < left.Length())
            {
            TInt gap = left.Left(n + 1).LocateReverse(' ');
            if (gap > 0) n = gap;
            n = Max(1, n);
            }
        next = n;
        while (next < left.Length() && left[next] == ' ') next++;
        TRow r;
        r.iAt = iText->Length();
        r.iLen = n;
        r.iLine = aLine;
        r.iY = aY;
        iText->Des().Append(left.Left(n));
        iRows.AppendL(r);
        aY += f->HeightInPixels() * 5 / 4;
        left.Set(left.Mid(next));
        }
    while (left.Length());
    aY += f->HeightInPixels() / 2;
    }

void CLyricsPage::WrapL()
    {
    iRows.Reset();
    iHeight = 0;
    delete iText;
    iText = NULL;
    TInt n = 40;
    for (TInt i = 0; i < iLines.Count(); i++) n += iLines[i]->Length();
    iText = HBufC::NewL(n);
    TInt y = Font(0)->HeightInPixels() / 2;
    for (TInt i = 0; i < iLines.Count(); i++) AddL(*iLines[i], i, y);
    if (iLines.Count()) AddL(_L("Lyrics from LRCLIB"), -1, y);
    iHeight = y;
    iTop = Min(iTop, Limit());
    if (iFollow) Middle(EFalse);
    DrawDeferred();
    }

void CLyricsPage::Position(MUiModel& aModel)
    {
    if (!iTimes.Count()) return;
    TInt ms = aModel.PositionMs(), at = -1;
    while (at + 1 < iTimes.Count() && iTimes[at + 1] <= ms) at++;
    if (at == iLine) return;
    iLine = at;
    if (iFollow) Middle(IsVisible());
    DrawDeferred();
    }

// the line that is sung to the middle of the page
void CLyricsPage::Middle(TBool aGlide)
    {
    TInt y0 = 0, y1 = 0;
    for (TInt i = 0; i < iRows.Count(); i++)
        if (iLine >= 0 && iRows[i].iLine == iLine)
            {
            if (!y1) y0 = iRows[i].iY;
            y1 = iRows[i].iY + Font(0)->HeightInPixels();
            }
    iGoal = Max(0, Min(Limit(), (y0 + y1 - Size().iHeight) / 2));
    iSpeed = 0;
    if (aGlide) Run();
    else iTop = iGoal;
    }

void CLyricsPage::ScrollTo(TInt aTop)
    {
    aTop = Max(0, Min(Limit(), aTop));
    if (aTop == iTop) return;
    iTop = aTop;
    DrawDeferred();
    }

void CLyricsPage::Run() { if (!iTimer->IsActive()) iTimer->Start(KStepUs, KStepUs, TCallBack(TickCb, this)); }
TInt CLyricsPage::TickCb(TAny* aSelf) { static_cast<CLyricsPage*>(aSelf)->Tick(); return 0; }
void CLyricsPage::Tick()
    {
    TInt was = iTop;
    if (iSpeed)
        {
        ScrollTo(iTop + iSpeed);
        iSpeed = iSpeed * 15 / 16;
        }
    else if (iFollow)
        {
        TInt d = iGoal - iTop;
        ScrollTo(iTop + (Abs(d) > 4 ? d / 4 : d));
        }
    if (iTop == was || !IsVisible()) { iSpeed = 0; iTimer->Cancel(); }
    }

void CLyricsPage::SizeChanged()
    {
    if (iBg) iBg->SetRect(Rect());
    TRAP_IGNORE(WrapL());
    }

void CLyricsPage::Draw(const TRect&) const
    {
    CWindowGc& gc = SystemGc();
    MAknsSkinInstance* skin = AknsUtils::SkinInstance();
    AknsDrawUtils::Background(skin, iBg, this, gc, Rect());
    TRgb text = iEikonEnv->ControlColor(EColorLabelText, *this), lit = text;
    AknsUtils::GetCachedColor(skin, text, KAknsIIDQsnTextColors, EAknsCIQsnTextColorsCG6);
    AknsUtils::GetCachedColor(skin, lit, KAknsIIDQsnTextColors, EAknsCIQsnTextColorsCG10);
    gc.SetBrushStyle(CGraphicsContext::ENullBrush);
    if (iNote)
        {
        const CFont* f = Font(0);
        gc.UseFont(f);
        gc.SetPenColor(text);
        gc.DrawText(*iNote, Rect(), Size().iHeight / 2, CGraphicsContext::ECenter);
        gc.DiscardFont();
        return;
        }
    if (!iText) return;
    // the frame behind the line that is sung
    TInt y0 = 0, y1 = 0, wide = 0;
    for (TInt i = 0; i < iRows.Count(); i++)
        {
        const TRow& r = iRows[i];
        if (iLine < 0 || r.iLine != iLine || !r.iLen) continue;
        if (!y1) y0 = r.iY;
        y1 = r.iY + Font(0)->HeightInPixels();
        wide = Max(wide, Font(0)->TextWidthInPixels(iText->Mid(r.iAt, r.iLen)));
        }
    if (y1)
        {
        TInt edge = Font(0)->HeightInPixels() / 4;
        TRect in(TPoint((Size().iWidth - wide) / 2 - edge, y0 - iTop), TSize(wide + 2 * edge, y1 - y0)), out(in);
        out.Grow(edge, edge);
        AknsDrawUtils::DrawFrame(skin, gc, out, in, KAknsIIDQsnFrList, KAknsIIDQsnFrListCenter);
        }
    for (TInt i = 0; i < iRows.Count(); i++)
        {
        const TRow& r = iRows[i];
        const CFont* f = Font(r.iLine);
        TInt y = r.iY - iTop, h = f->HeightInPixels() * 5 / 4;
        if (y + h < 0 || !r.iLen) continue;
        if (y > Size().iHeight) break;
        gc.UseFont(f);
        gc.SetPenColor(r.iLine >= 0 && r.iLine == iLine ? lit : text);
        gc.DrawText(iText->Mid(r.iAt, r.iLen), TRect(0, y, Size().iWidth, y + h), f->AscentInPixels(), CGraphicsContext::ECenter);
        gc.DiscardFont();
        }
    }

TTypeUid::Ptr CLyricsPage::MopSupplyObject(TTypeUid aId)
    {
    if (iBg && aId.iUid == MAknsControlContext::ETypeId) return MAknsControlContext::SupplyMopObject(aId, iBg);
    return CCoeControl::MopSupplyObject(aId);
    }

// a drag scrolls, a tap on a line plays the song from there
void CLyricsPage::HandlePointerEventL(const TPointerEvent& aEvent)
    {
    TInt y = aEvent.iPosition.iY;
    if (aEvent.iType == TPointerEvent::EButton1Down)
        {
        iMoved = iSpeed != 0;               // a touch that only stops the page
        iSpeed = 0;
        iTimer->Cancel();
        iDownY = iLastY = y;
        iDownTop = iTop;
        }
    else if (aEvent.iType == TPointerEvent::EDrag)
        {
        if (!iMoved && Abs(y - iDownY) < Font(0)->HeightInPixels() / 2) return;
        iMoved = ETrue;
        iFollow = EFalse;
        iSpeed = (iSpeed + iLastY - y) / 2;
        iLastY = y;
        ScrollTo(iDownTop + iDownY - y);
        }
    else if (aEvent.iType == TPointerEvent::EButton1Up)
        {
        if (iMoved) { if (Abs(iSpeed) > 2) Run(); else iSpeed = 0; return; }
        for (TInt i = 0; i < iRows.Count(); i++)
            {
            const TRow& r = iRows[i];
            if (r.iLine < 0 || r.iLine >= iTimes.Count() || y + iTop < r.iY || y + iTop >= r.iY + Font(0)->HeightInPixels() * 3 / 2) continue;
            iFollow = ETrue;
            iObs.NowCommand(ECmdSeekMs, iTimes[r.iLine]);
            break;
            }
        }
    }

TKeyResponse CLyricsPage::OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType)
    {
    if (!IsVisible() || aType != EEventKey || (aKey.iCode != EKeyUpArrow && aKey.iCode != EKeyDownArrow)) return EKeyWasNotConsumed;
    iFollow = EFalse;
    iSpeed = 0;
    ScrollTo(iTop + (aKey.iCode == EKeyUpArrow ? -1 : 1) * Size().iHeight / 3);
    return EKeyWasConsumed;
    }

void CLyricsPage::HandleResourceChange(TInt aType)
    {
    CCoeControl::HandleResourceChange(aType);
    if (aType == KAknsMessageSkinChange) { TRAP_IGNORE(WrapL()); }
    }
