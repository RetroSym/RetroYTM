// Avkon control test for Symbian Classic on the Nokia 808. Answers, before the real UI is written:
// do navi pane tabs, a double-line list with icons, the fixed toolbar of a view made at run time (one
// made with CAknToolbar::NewL is never drawn), the long-press popup and the slider work, and how large is each pane?
// Log: E:\Data\classictest.txt
#include <eikstart.h>
#include <eikenv.h>
#include <eikbtgpc.h>
#include <eikapp.h>
#include <eikdoc.h>
#include <eikspane.h>
#include <aknviewappui.h>
#include <aknview.h>
#include <aknlongtapdetector.h>
#include <aknapp.h>
#include <akndoc.h>
#include <aknnavi.h>
#include <aknnavide.h>
#include <akntabgrp.h>
#include <akntabobserver.h>
#include <akntitle.h>
#include <aknlists.h>
#include <akniconarray.h>
#include <akntoolbar.h>
#include <akntoolbarobserver.h>
#include <aknbutton.h>
#include <aknstyluspopupmenu.h>
#include <aknslider.h>
#include <aknutils.h>
#include <aknsutils.h>
#include <aknsdrawutils.h>
#include <aknsbasicbackgroundcontrolcontext.h>
#include <akniconutils.h>
#include <aknnotewrappers.h>
#include <avkon.hrh>
#include <gulicon.h>
#include <barsread.h>
#include <f32file.h>
#include <classictest.rsg>
#include "classic.hrh"

const TUid KUidCt = { 0xE7A3D524 };
_LIT(KLogFile, "E:\\Data\\classictest.txt");

static void Log(TRefByValue<const TDesC> aFmt, ...)
    {
    RFs& fs = CEikonEnv::Static()->FsSession();
    TBuf<200> b;
    VA_LIST l; VA_START(l, aFmt); b.FormatList(aFmt, l); VA_END(l);
    b.Append('\n');
    TBuf8<200> n; n.Copy(b);
    RFile f;
    if (f.Open(fs, KLogFile, EFileWrite) != KErrNone && f.Create(fs, KLogFile, EFileWrite) != KErrNone) return;
    TInt p = 0; f.Seek(ESeekEnd, p); f.Write(n); f.Close();
    }

static void LogRect(const TDesC& aName, const TRect& r)
    { Log(_L("%S: %d,%d %dx%d"), &aName, r.iTl.iX, r.iTl.iY, r.Width(), r.Height()); }

class CPage : public CCoeControl, public MAknLongTapDetectorCallBack, public MEikListBoxObserver, public MEikMenuObserver, public MCoeControlObserver
    {
public:
    void ConstructL(const TRect& aRect, TInt aTab)
        {
        iTab = aTab;
        CreateWindowL();
        iBg = CAknsBasicBackgroundControlContext::NewL(KAknsIIDQsnBgAreaMain, aRect, EFalse);
        iList = new (ELeave) CAknDoubleLargeStyleListBox;
        iList->SetContainerWindowL(*this);
        iList->ConstructL(this, EAknListBoxSelectionList);
        iList->CreateScrollBarFrameL(ETrue);
        iList->ScrollBarFrame()->SetScrollBarVisibilityL(CEikScrollBarFrame::EOff, CEikScrollBarFrame::EAuto);
        CDesCArray* a = static_cast<CDesCArray*>(iList->Model()->ItemTextArray());
        for (TInt i = 0; i < 40; i++)
            {
            TBuf<80> t; t.Format(_L("%d\tTab %d, song %d\tArtist %d\t"), i % 3, aTab, i + 1, i % 7);
            a->AppendL(t);
            }
        IconsL();
        iList->HandleItemAdditionL();
        iList->SetListBoxObserver(this);
        if (aTab == ECtTabLibrary)
            {
            iSlider = new (ELeave) CAknSlider;
            iSlider->SetContainerWindowL(*this);
            TResourceReader r; iCoeEnv->CreateResourceReaderLC(r, R_CT_SLIDER);
            iSlider->ConstructFromResourceL(r);
            CleanupStack::PopAndDestroy();
            iSlider->SetObserver(this);
            iSlider->SetValueL(90);
            }
        iPop = CAknStylusPopUpMenu::NewL(this, TPoint(0, 0));
        TResourceReader r; iCoeEnv->CreateResourceReaderLC(r, R_CT_POPUP);
        iPop->ConstructFromResourceL(r);
        CleanupStack::PopAndDestroy();
        iTap = CAknLongTapDetector::NewL(this);
        SetRect(aRect);
        ActivateL();
        }
    ~CPage() { delete iTap; delete iPop; delete iSlider; delete iList; delete iBg; }
    void IconsL()
        {
        CArrayPtr<CGulIcon>* ic = new (ELeave) CAknIconArray(3);
        CleanupStack::PushL(ic);
        const TDesC& f = AknIconUtils::AvkonIconFileName();
        MAknsSkinInstance* s = AknsUtils::SkinInstance();
        ic->AppendL(AknsUtils::CreateGulIconL(s, KAknsIIDQgnGrafMupNpvDefalbumart, f, EMbmAvkonQgn_menu_unknown_lst, EMbmAvkonQgn_menu_unknown_lst_mask));
        ic->AppendL(AknsUtils::CreateGulIconL(s, KAknsIIDQgnPropFolderLarge, f, EMbmAvkonQgn_prop_folder_large, EMbmAvkonQgn_prop_folder_large_mask));
        ic->AppendL(AknsUtils::CreateGulIconL(s, KAknsIIDQgnMenuUnknownLst, f, EMbmAvkonQgn_menu_unknown_lst, EMbmAvkonQgn_menu_unknown_lst_mask));
        TSize sz(58, 58);
        for (TInt i = 0; i < ic->Count(); i++) AknIconUtils::SetSize((*ic)[i]->Bitmap(), sz);
        CArrayPtr<CGulIcon>* old = iList->ItemDrawer()->FormattedCellData()->IconArray();
        iList->ItemDrawer()->FormattedCellData()->SetIconArrayL(ic);
        CleanupStack::Pop(ic);
        if (old) { old->ResetAndDestroy(); delete old; }
        }
    void SizeChanged()
        {
        if (!iList) return;
        TRect r = Rect();
        if (iBg) iBg->SetRect(r);
        if (iSlider)
            {
            TInt h = iSlider->MinimumSize().iHeight;
            TRect s(r.iTl.iX, r.iBr.iY - h, r.iBr.iX, r.iBr.iY);
            iSlider->SetRect(s); r.iBr.iY = s.iTl.iY;
            LogRect(_L("slider"), s);
            }
        iList->SetRect(r);
        LogRect(_L("page"), Rect());
        Log(_L("list row height %d"), iList->ItemHeight());
        }
    TInt CountComponentControls() const { return iSlider ? 2 : 1; }
    CCoeControl* ComponentControl(TInt i) const { return i ? (CCoeControl*)iSlider : (CCoeControl*)iList; }
    void Draw(const TRect&) const
        {
        AknsDrawUtils::Background(AknsUtils::SkinInstance(), iBg, this, SystemGc(), Rect());
        }
    TTypeUid::Ptr MopSupplyObject(TTypeUid aId)
        {
        if (iBg && aId.iUid == MAknsControlContext::ETypeId) return MAknsControlContext::SupplyMopObject(aId, iBg);
        return CCoeControl::MopSupplyObject(aId);
        }
    TKeyResponse OfferKeyEventL(const TKeyEvent& k, TEventCode t) { return iList->OfferKeyEventL(k, t); }
    void HandlePointerEventL(const TPointerEvent& e)
        {
        iTap->PointerEventL(e);
        CCoeControl::HandlePointerEventL(e);
        }
    void HandleResourceChange(TInt aType)
        {
        CCoeControl::HandleResourceChange(aType);
        if (aType == KAknsMessageSkinChange) { Log(_L("theme change")); TRAP_IGNORE(IconsL()); DrawDeferred(); }
        }
    void HandleListBoxEventL(CEikListBox* aList, TListBoxEvent e)
        {
        if (e == EEventPenDownOnItem) return;
        Log(_L("list event %d, row %d"), e, aList->CurrentItemIndex());
        }
    void HandleLongTapEventL(const TPoint& aAt, const TPoint& aScreen)
        {
        iPop->SetPosition(aAt);
        iPop->ShowMenu();
        Log(_L("popup shown at %d,%d (screen %d,%d), row %d"), aAt.iX, aAt.iY, aScreen.iX, aScreen.iY, iList->CurrentItemIndex());
        }
    void ProcessCommandL(TInt aCmd) { Log(_L("popup command 0x%x"), aCmd); }
    void SetEmphasis(CCoeControl*, TBool) {}
    void HandleControlEventL(CCoeControl* c, TCoeEvent e)
        { if (c == iSlider && e == EEventStateChanged) Log(_L("slider %d"), iSlider->Value()); }
private:
    TInt iTab;
    CAknLongTapDetector* iTap;
    CAknsBasicBackgroundControlContext* iBg;
    CAknDoubleLargeStyleListBox* iList;
    CAknSlider* iSlider;
    CAknStylusPopUpMenu* iPop;
    };

class MBarHost { public: virtual void BarL(CAknToolbar* aBar) = 0; };
// the framework draws the status pane, softkeys and toolbar only once a view is active
class CCtView : public CAknView
    {
public:
    CCtView(MBarHost& aHost) : iHost(aHost) {}
    TUid Id() const { return TUid::Uid(1); }
    void DoActivateL(const TVwsViewId&, TUid, const TDesC8&) { Log(_L("view on, toolbar %d"), Toolbar() != NULL); iHost.BarL(Toolbar()); }
    void DoDeactivate() {}
    void HandleCommandL(TInt aCmd) { AppUi()->HandleCommandL(aCmd); }
private:
    MBarHost& iHost;
    };

class CCtAppUi : public CAknViewAppUi, public MBarHost, public MAknTabObserver, public MAknToolbarObserver
    {
public:
    void ConstructL()
        {
        BaseConstructL(EAknEnableSkin | EAknTouchCompatible | EAknSingleClickCompatible);
        Log(_L("--- start"));
        TRAPD(e, PartsL());
        Log(_L("parts %d"), e);
        User::LeaveIfError(e);
        }
    void PartsL()
        {
        iNavi = static_cast<CAknNavigationControlContainer*>(StatusPane()->ControlL(TUid::Uid(EEikStatusPaneUidNavi)));
        iDeco = iNavi->CreateTabGroupL(this);
        iTabs = static_cast<CAknTabGroup*>(iDeco->DecoratedControl());
        iTabs->SetTabFixedWidthL(EAknTabWidthWithThreeTabs);
        iTabs->AddTabL(ECtTabHome, _L("Home"));
        iTabs->AddTabL(ECtTabExplore, _L("Explore"));
        iTabs->AddTabL(ECtTabLibrary, _L("Library"));
        iTabs->SetActiveTabById(ECtTabHome);
        iNavi->PushL(*iDeco);
        Panes();
        PageL(ECtTabHome);
        CCtView* v = new (ELeave) CCtView(*this);
        CleanupStack::PushL(v);
        v->BaseConstructL(R_CT_VIEW);
        AddViewL(v);                    // takes it
        CleanupStack::Pop(v);
        SetDefaultViewL(*v);
        }
    void BarL(CAknToolbar* aBar)
        {
        iBar = aBar;
        if (!iBar) return;
        iBar->SetToolbarObserver(this);
        BarNowL();
        }
    void BarNowL()
        {
        if (!iBar) return;
        ButtonsL(iTabs->TabIdFromIndex(iTabs->ActiveTabIndex()) == ECtTabLibrary);
        iBar->SetToolbarVisibility(ETrue);
        iBar->DrawNow();
        Log(_L("bar: shown %d, visible %d, current %d"), iBar->IsShown(), iBar->IsVisible(), CurrentFixedToolbar() == iBar);
        Panes();
        }
    ~CCtAppUi()
        {
        if (iPage) { RemoveFromStack(iPage); delete iPage; }
        delete iDeco;
        }
    void Panes()
        {
        LogRect(_L("application"), ApplicationRect());
        LogRect(_L("client"), ClientRect());
        LogRect(_L("navi"), TRect(iNavi->PositionRelativeToScreen(), iNavi->Size()));
        LogRect(_L("cba"), TRect(Cba()->PositionRelativeToScreen(), Cba()->Size()));
        if (iBar) LogRect(_L("toolbar"), TRect(iBar->PositionRelativeToScreen(), iBar->Size()));
        }
    void ButtonL(const TAknsItemID& aId, TInt aCmd, const TDesC& aHelp)
        {
        CGulIcon* ic = AknsUtils::CreateGulIconL(AknsUtils::SkinInstance(), aId, AknIconUtils::AvkonIconFileName(),
            EMbmAvkonQtg_toolbar_other, EMbmAvkonQtg_toolbar_other_mask);
        CleanupStack::PushL(ic);
        CAknButton* b = CAknButton::NewL(ic, NULL, NULL, NULL, KNullDesC, aHelp, 0, 0);
        CleanupStack::Pop(ic);
        CleanupStack::PushL(b);
        iBar->AddItemL(b, EAknCtButton, aCmd, 0);
        CleanupStack::Pop(b);
        }
    // the buttons of a page: swapped at run time, as Classic will do when a page opens
    void ButtonsL(TBool aPlayer)
        {
        static const TInt all[] = { ECtSearch, ECtNow, ECtShuffle, ECtLike, ECtRepeat };
        for (TInt i = 0; i < 5; i++) if (iBar->ControlOrNull(all[i])) iBar->RemoveItem(all[i]);
        if (aPlayer)
            {
            ButtonL(KAknsIIDQtgToolbarShuffle, ECtShuffle, _L("Shuffle"));
            ButtonL(KAknsIIDQtgToolbarFavouriteAdd, ECtLike, _L("Like"));
            ButtonL(KAknsIIDQtgToolbarRepeat, ECtRepeat, _L("Repeat"));
            }
        else
            {
            ButtonL(KAknsIIDQtgToolbarSearch, ECtSearch, _L("Search"));
            ButtonL(KAknsIIDQtgToolbarNowplay, ECtNow, _L("Now playing"));
            }
        }
    void PageL(TInt aTab)
        {
        if (iPage) { RemoveFromStack(iPage); delete iPage; iPage = NULL; }
        CPage* p = new (ELeave) CPage;
        CleanupStack::PushL(p);
        p->SetMopParent(this);
        p->ConstructL(ClientRect(), aTab);
        AddToStackL(p);
        CleanupStack::Pop(p);
        iPage = p;
        CAknTitlePane* t = static_cast<CAknTitlePane*>(StatusPane()->ControlL(TUid::Uid(EEikStatusPaneUidTitle)));
        t->SetTextL(aTab == ECtTabLibrary ? _L("Now playing") : _L("Classic test"));
        }
    void TabChangedL(TInt aIndex)
        {
        TInt id = iTabs->TabIdFromIndex(aIndex);
        Log(_L("tab %d"), id);
        PageL(id);
        BarNowL();
        }
    void OfferToolbarEventL(TInt aCmd) { Log(_L("toolbar command 0x%x"), aCmd); HandleCommandL(aCmd); }
    TKeyResponse HandleKeyEventL(const TKeyEvent& k, TEventCode t)
        {
        if (t == EEventKey && (k.iCode == EKeyLeftArrow || k.iCode == EKeyRightArrow)) return iTabs->OfferKeyEventL(k, t);
        return EKeyWasNotConsumed;
        }
    void HandleResourceChangeL(TInt aType)
        {
        CAknViewAppUi::HandleResourceChangeL(aType);
        if (aType == KEikDynamicLayoutVariantSwitch)
            {
            Log(_L("layout switch"));
            if (iPage) iPage->SetRect(ClientRect());
            Panes();
            }
        if (iPage) iPage->HandleResourceChange(aType);
        }
    void HandleForegroundEventL(TBool aFg) { CAknViewAppUi::HandleForegroundEventL(aFg); Log(_L("foreground %d"), aFg); }
    void HandleCommandL(TInt aCmd)
        {
        Log(_L("command 0x%x"), aCmd);
        switch (aCmd)
            {
        case EEikCmdExit: case EAknCmdExit: case EAknSoftkeyExit: case EAknSoftkeyBack:
            Exit();
            break;
        case ECtNow:
            iTabs->SetActiveTabById(ECtTabLibrary);
            TabChangedL(iTabs->ActiveTabIndex());
            break;
        case ECtAbout:
            {
            CAknInformationNote* n = new (ELeave) CAknInformationNote(ETrue);
            n->ExecuteLD(_L("Classic control test"));
            }
            break;
        default: break;
            }
        }
private:
    CAknNavigationControlContainer* iNavi;
    CAknNavigationDecorator* iDeco;
    CAknTabGroup* iTabs;
    CAknToolbar* iBar;          // the view's
    CPage* iPage;
    };

class CCtDoc : public CAknDocument
    {
public:
    CCtDoc(CEikApplication& a) : CAknDocument(a) {}
    CEikAppUi* CreateAppUiL() { return new (ELeave) CCtAppUi; }
    };
class CCtApp : public CAknApplication
    {
    CApaDocument* CreateDocumentL() { return new (ELeave) CCtDoc(*this); }
    TUid AppDllUid() const { return KUidCt; }
    };
LOCAL_C CApaApplication* NewApplication() { return new CCtApp; }
GLDEF_C TInt E32Main() { return EikStart::RunApplication(NewApplication); }
