// cl_now: Now playing of Symbian Classic, see cl_pages.h
#include <aknsconstants.h>
#include <aknslider.h>
#include <eiklabel.h>
#include <gulutil.h>
#include <aknbutton.h>
#include <aknutils.h>
#include <aknsutils.h>
#include <aknsdrawutils.h>
#include <aknsbasicbackgroundcontrolcontext.h>
#include <barsread.h>
#include <gulicon.h>
#include <retroytmcl.rsg>
#include "cl_pages.h"

void CNowPage::ConstructL(const TRect& aRect, MObjectProvider* aParent)
    {
    SetMopParent(aParent);
    CreateWindowL();
    EnableDragEvents();
    iBg = CAknsBasicBackgroundControlContext::NewL(KAknsIIDQsnBgAreaMain, aRect, EFalse);
    iPane = new (ELeave) CCoverPane(iHost);
    iPane->ConstructL(*this);
    iSlider = new (ELeave) CAknSlider;
    iSlider->SetContainerWindowL(*this);
    iSlider->SetMopParent(this);
    TResourceReader r;
    iCoeEnv->CreateResourceReaderLC(r, R_CL_SLIDER);
    iSlider->ConstructFromResourceL(r);
    CleanupStack::PopAndDestroy();
    iSlider->SetObserver(this);
    iMax = 1;
    for (TInt i = 0; i < KTexts; i++)
        {
        iText[i] = new (ELeave) CEikLabel;
        iText[i]->SetContainerWindowL(*this);
        iText[i]->SetMopParent(this);
        iText[i]->SetTextL(KNullDesC);
        iText[i]->SetFont(AknLayoutUtils::FontFromId(i == 1 ? EAknLogicalFontPrimarySmallFont : EAknLogicalFontSecondaryFont));
        iText[i]->SetLabelAlignment(i == 0 ? ELayoutAlignLeft : (i == 1 ? ELayoutAlignCenter : ELayoutAlignRight));
        }
    ClTextColorL(iText, KTexts);
    ButtonsL();
    SetRect(aRect);
    ActivateL();
    }

CNowPage::~CNowPage()
    {
    for (TInt i = 0; i < 3; i++) delete iButton[i];
    for (TInt i = 0; i < KTexts; i++) delete iText[i];
    delete iSlider;
    delete iPane;
    delete iBg;
    }

void CNowPage::ButtonsL()
    {
    const TAknsItemID* id[3] = { &KAknsIIDQtgToolbarPrevious, iPlays ? &KAknsIIDQtgToolbarPause : &KAknsIIDQtgToolbarPlay, &KAknsIIDQtgToolbarNext };
    for (TInt i = 0; i < 3; i++)
        {
        CGulIcon* g = ClIconL(*id[i], 0);
        CleanupStack::PushL(g);
        CAknButton* b = CAknButton::NewL(g, NULL, NULL, NULL, KNullDesC, KNullDesC, 0, 0);
        CleanupStack::Pop(g);
        CleanupStack::PushL(b);
        b->SetContainerWindowL(*this);
        b->SetMopParent(this);
        b->SetObserver(this);
        CleanupStack::Pop(b);
        if (iButton[i]) b->SetRect(iButton[i]->Rect());
        delete iButton[i];
        iButton[i] = b;
        if (IsActivated()) b->ActivateL();
        }
    }

TInt CNowPage::CountComponentControls() const { return iButton[2] ? 5 + KTexts : 0; }
CCoeControl* CNowPage::ComponentControl(TInt aI) const
    {
    if (aI >= 5) return iText[aI - 5];
    return aI == 0 ? (CCoeControl*)iPane : (aI == 1 ? (CCoeControl*)iSlider : (CCoeControl*)iButton[aI - 2]);
    }

void CNowPage::TextL(TInt aI, const TDesC& aText)
    {
    TBuf<80> t(aText.Left(80));
    TextUtils::ClipToFit(t, *iText[aI]->Font(), iText[aI]->Size().iWidth);
    if (*iText[aI]->Text() == t) return;
    iText[aI]->SetTextL(t);
    if (IsVisible()) iText[aI]->DrawDeferred();
    }

void CNowPage::SizeChanged()
    {
    TRect r = Rect();
    if (iBg) iBg->SetRect(r);
    if (!iButton[2]) return;
    // the slider asks for twice the height it draws well in
    TInt bar = iSlider->MinimumSize().iHeight / 2, row = AknLayoutUtils::FontFromId(EAknLogicalFontPrimaryFont)->HeightInPixels() * 5 / 2;
    TInt line = iText[0]->Font()->HeightInPixels() * 5 / 4;
    iPane->SetStyle(r.Width() > r.Height(), line + bar + row);
    iPane->SetRect(r);
    r = iPane->Room();
    TInt edge = line / 4, side = iText[0]->Font()->TextWidthInPixels(_L("00:00:")) + edge;
    iText[0]->SetRect(TRect(r.iTl.iX + edge, r.iTl.iY, r.iTl.iX + side, r.iTl.iY + line));
    iText[1]->SetRect(TRect(r.iTl.iX + side, r.iTl.iY, r.iBr.iX - side, r.iTl.iY + line));
    iText[2]->SetRect(TRect(r.iBr.iX - side, r.iTl.iY, r.iBr.iX - edge, r.iTl.iY + line));
    r.iTl.iY += line;
    iSlider->SetRect(TRect(r.iTl, TSize(r.Width(), bar)));
    r.iTl.iY += bar;
    for (TInt i = 0; i < 3; i++)
        iButton[i]->SetRect(TRect(r.iTl.iX + r.Width() * i / 3, r.iTl.iY, r.iTl.iX + r.Width() * (i + 1) / 3, r.iBr.iY));
    }

void CNowPage::SongL(MUiModel& aModel)
    {
    const CUiItem* it = aModel.Current();
    TBuf<80> f;
    aModel.PlayerFormat(f);
    if (iVideo != aModel.VideoBar())
        {
        iVideo = !iVideo;
        iPane->SetVideo(iVideo);
        SizeChanged();
        DrawDeferred();
        }
    if (it) iPane->SetL(*it->iThumb, *it->iTitle, *it->iArtist, *it->iAlbum, KNullDesC);
    else iPane->SetL(KNullDesC8, _L("No song yet"), KNullDesC, KNullDesC, KNullDesC);
    TextL(1, iVideo ? KNullDesC() : f);
    PlayL(aModel);
    iShown = -1;
    PositionL(aModel);
    }

void CNowPage::PlayL(MUiModel& aModel)
    {
    TInt st = aModel.PlayState();
    TBool on = st == EUiPlaying || st == EUiLoading;
    if (on != iPlays)
        {
        // the picture only: this may run inside the button's own event
        CGulIcon* g = ClIconL(on ? KAknsIIDQtgToolbarPause : KAknsIIDQtgToolbarPlay, 0);
        iPlays = on;
        iButton[1]->State()->SetIcon(g);
        iButton[1]->SetRect(TRect(iButton[1]->Rect()));
        if (IsVisible()) iButton[1]->DrawDeferred();
        }
    }

void CNowPage::PositionL(MUiModel& aModel)
    {
    if (iVideo)                             // what it waits for (its quality is over the page)
        {
        TBuf<80> f;
        aModel.VideoText(f);
        TextL(1, f);
        PlayL(aModel);                      // a video tells only this way that it paused
        }
    if (iDrag) return;
    TInt max = Max(1, aModel.DurationMs() / 1000), at = Max(0, Min(max, aModel.PositionMs() / 1000));
    if (at == iShown && max == iMax) return;
    TBuf<16> t;
    if (max != iMax || iShown < 0)
        {
        if (max < iMax) iSlider->SetValueL(0);          // never outside the range
        iMax = max;
        iSlider->SetRange(0, max);
        ClTime(aModel.DurationMs() / 1000, t);
        TextL(2, t);
        }
    iShown = at;
    ClTime(at, t);
    TextL(0, t);
    iSlider->SetValueL(at);
    if (IsVisible()) iSlider->DrawDeferred();
    }

TRect CNowPage::VideoRect() const
    {
    TRect r = iPane->Cover();
    r.Move(PositionRelativeToScreen());
    return r;
    }

void CNowPage::CoverReady(const TDesC8& aUrl) { iPane->CoverReady(aUrl); }

void CNowPage::Draw(const TRect&) const { AknsDrawUtils::Background(AknsUtils::SkinInstance(), iBg, this, SystemGc(), Rect()); }

TTypeUid::Ptr CNowPage::MopSupplyObject(TTypeUid aId)
    {
    if (iBg && aId.iUid == MAknsControlContext::ETypeId) return MAknsControlContext::SupplyMopObject(aId, iBg);
    return CCoeControl::MopSupplyObject(aId);
    }

// The thumb goes to the finger and follows it; the song jumps once, when the finger lets go.
// (CAknSlider itself only moves one step towards a touch beside its thumb.)
void CNowPage::HandlePointerEventL(const TPointerEvent& aEvent)
    {
    TRect r = iSlider->Rect();
    if (aEvent.iType == TPointerEvent::EButton1Down)
        {
        iDrag = r.Contains(aEvent.iPosition);
        if (iDrag) ClaimPointerGrab(EFalse);
        }
    if (!iDrag)
        {
        CCoeControl::HandlePointerEventL(aEvent);
        return;
        }
    TInt half = r.Height() / 4, wide = Max(1, r.Width() - 2 * half);    // half: of the thumb
    TInt at = Max(0, Min(wide, aEvent.iPosition.iX - r.iTl.iX - half));
    TInt v = (TInt)((TInt64)at * iMax / wide);
    if (v != iSlider->Value())
        {
        iSlider->SetValueL(v);
        iSlider->DrawDeferred();
        TBuf<16> t;
        ClTime(v, t);
        TextL(0, t);
        }
    if (aEvent.iType == TPointerEvent::EButton1Up)
        {
        iDrag = EFalse;
        iShown = -1;
        iObs.NowCommand(ECmdSeekMs, v * 1000);
        }
    }

void CNowPage::HandleControlEventL(CCoeControl* aControl, TCoeEvent aEvent)
    {
    if (aEvent != EEventStateChanged) return;
    if (aControl == iSlider)
        {
        TBuf<16> t;
        ClTime(iSlider->Value(), t);
        TextL(0, t);
        }
    else if (aControl == iButton[0]) iObs.NowCommand(ECmdPrev, 0);
    else if (aControl == iButton[1]) iObs.NowCommand(ECmdToggle, 0);
    else if (aControl == iButton[2]) iObs.NowCommand(ECmdNext, 0);
    }

TKeyResponse CNowPage::OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType)
    {
    if (!IsVisible() || aType != EEventKey) return EKeyWasNotConsumed;
    TInt c = aKey.iCode == EKeyLeftArrow ? ECmdPrev : (aKey.iCode == EKeyRightArrow ? ECmdNext :
             (aKey.iCode == EKeyDevice3 || aKey.iCode == EKeyEnter || aKey.iCode == ' ' ? ECmdToggle : 0));
    if (!c) return EKeyWasNotConsumed;
    iObs.NowCommand(c, 0);
    return EKeyWasConsumed;
    }

void CNowPage::HandleResourceChange(TInt aType)
    {
    CCoeControl::HandleResourceChange(aType);
    if (aType == KAknsMessageSkinChange) { TRAP_IGNORE(ButtonsL(); iPane->ThemeL(); ClTextColorL(iText, KTexts)); DrawDeferred(); }
    }
