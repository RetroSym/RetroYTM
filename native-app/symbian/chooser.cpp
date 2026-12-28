// chooser: see chooser.h
#include <eikenv.h>
#include <eikapp.h>
#include <eikappui.h>
#include <eikclbd.h>
#include <aknlists.h>
#include <akniconarray.h>
#include <gulicon.h>
#include <fbs.h>
#include <badesca.h>
#include <aknsutils.h>
#include <aknsdrawutils.h>
#include <aknsbasicbackgroundcontrolcontext.h>
#include "chooser.h"
#include "uistyle.h"
#include "ui_log.h"

CStyleChooser* CStyleChooser::NewL(const TRect& aRect, MObjectProvider* aParent, MChooserObserver& aObs)
    {
    CStyleChooser* self = new (ELeave) CStyleChooser(aObs);
    CleanupStack::PushL(self);
    self->ConstructL(aRect, aParent);
    CleanupStack::Pop(self);
    return self;
    }

void CStyleChooser::ConstructL(const TRect& aRect, MObjectProvider* aParent)
    {
    SetMopParent(aParent);
    CreateWindowL();
    iBg = CAknsBasicBackgroundControlContext::NewL(KAknsIIDQsnBgAreaMain, aRect, EFalse);
    iList = new (ELeave) CAknDoubleLargeStyleListBox;
    iList->SetContainerWindowL(*this);
    iList->ConstructL(this, EAknListBoxSelectionList);
    iList->CreateScrollBarFrameL(ETrue);
    iList->ScrollBarFrame()->SetScrollBarVisibilityL(CEikScrollBarFrame::EOff, CEikScrollBarFrame::EOff);
    iList->SetListBoxObserver(this);
    CDesCArray* rows = static_cast<CDesCArray*>(iList->Model()->ItemTextArray());
    rows->AppendL(_L("0\tModern\tCover flow and animation\t"));         // in the order of yt::UiStyle
    rows->AppendL(_L("1\tSymbian Classic\tLike the phone's own apps\t"));
    // the previews: a missing file only leaves the rows without pictures
    CArrayPtr<CGulIcon>* icons = new (ELeave) CAknIconArray(2);
    CleanupStack::PushL(icons);
    TFileName f(iEikonEnv->EikAppUi()->Application()->AppFullName().Left(2));
    f.Append(_L("\\resource\\apps\\retroytmn_style.mbm"));
    for (TInt i = 0; i < 2; i++)
        {
        CFbsBitmap* b = new (ELeave) CFbsBitmap;
        CleanupStack::PushL(b);
        TInt e = b->Load(f, i);
        if (e != KErrNone) { UiLog(_L("chooser: picture %d of %S: %d"), i, &f, e); User::LeaveIfError(b->Create(TSize(1, 1), EColor16M)); }
        CGulIcon* ic = CGulIcon::NewL(b);
        CleanupStack::Pop(b);
        CleanupStack::PushL(ic);
        icons->AppendL(ic);
        CleanupStack::Pop(ic);
        }
    iList->ItemDrawer()->FormattedCellData()->SetIconArrayL(icons);
    CleanupStack::Pop(icons);
    iList->HandleItemAdditionL();
    iList->SetCurrentItemIndex(0);
    SetRect(aRect);
    ActivateL();
    }

CStyleChooser::~CStyleChooser()
    {
    delete iList;
    delete iBg;
    }

void CStyleChooser::SizeChanged()
    {
    if (iBg) iBg->SetRect(Rect());
    if (iList) iList->SetRect(Rect());
    }

TInt CStyleChooser::CountComponentControls() const { return iList ? 1 : 0; }
CCoeControl* CStyleChooser::ComponentControl(TInt) const { return iList; }

void CStyleChooser::Draw(const TRect&) const
    {
    AknsDrawUtils::Background(AknsUtils::SkinInstance(), iBg, this, SystemGc(), Rect());
    }

TTypeUid::Ptr CStyleChooser::MopSupplyObject(TTypeUid aId)
    {
    if (iBg && aId.iUid == MAknsControlContext::ETypeId) return MAknsControlContext::SupplyMopObject(aId, iBg);
    return CCoeControl::MopSupplyObject(aId);
    }

TKeyResponse CStyleChooser::OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType)
    {
    return iList ? iList->OfferKeyEventL(aKey, aType) : EKeyWasNotConsumed;
    }

void CStyleChooser::HandleListBoxEventL(CEikListBox*, TListBoxEvent aEvent)
    {
    const TInt KSingleClicked = 12;                 // EEventItemSingleClicked, not in the 3.2 SDK
    if (aEvent == EEventEnterKeyPressed || aEvent == EEventItemClicked || aEvent == EEventItemDoubleClicked ||
        (TInt)aEvent == KSingleClicked) Pick();
    }

void CStyleChooser::Pick()
    {
    TInt i = iList->CurrentItemIndex();
    if (iPicked || i < 0) return;
    iPicked = ETrue;
    iObs.StylePicked(i == 0 ? yt::StyleModern : yt::StyleClassic);
    }
