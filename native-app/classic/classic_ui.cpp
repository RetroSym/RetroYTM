// Symbian Classic: the interface made of the phone's own Avkon controls (retroytmcl.dll, built with the
// Belle SDK, loaded by retroytmn.exe only when this interface is picked). Colours, fonts and sizes come
// from the theme and the controls. The toolbar has to belong to an active view: one made with
// CAknToolbar::NewL is never drawn, and a view app UI without a view has no bars at all.
#include <eikenv.h>
#include <eikapp.h>
#include <eikbtgpc.h>
#include <eikclbd.h>
#include <eikspane.h>
#include <aknviewappui.h>
#include <aknview.h>
#include <akntitle.h>
#include <aknlists.h>
#include <aknnavi.h>
#include <aknnavide.h>
#include <aknnavilabel.h>
#include <akntabgrp.h>
#include <akntabobserver.h>
#include <akntoolbar.h>
#include <akntoolbarobserver.h>
#include <aknbutton.h>
#include <aknstyluspopupmenu.h>
#include <centralrepository.h>
#include <akninfopopupnotecontroller.h>
#include <eikmenup.h>
#include <apgtask.h>
#include <gulicon.h>
#include <aknsconstants.h>
#include <aknradiobuttonsettingpage.h>
#include <akncheckboxsettingpage.h>
#include <aknlistquerydialog.h>
#include <aknpopupheadingpane.h>
#include <aknquerydialog.h>
#include <aknnotewrappers.h>
#include <aknsutils.h>
#include <aknsdrawutils.h>
#include <aknsbasicbackgroundcontrolcontext.h>
#include <avkon.hrh>
#include <bautils.h>
#include <badesca.h>
#include <retroytmcl.rsg>
#include "classic.hrh"
#include "classic_if.h"
#include "cl_pages.h"
#include "ui_thumbs.h"
#include "uistyle.h"
#include "app.hrh"
#include <aknslidersettingpage.h>
#include <aknslider.h>

static void StyleText(TInt aStyle, TDes& aOut)
    { if (aStyle == yt::StyleModern) aOut.Copy(_L("Modern")); else aOut.Copy(_L("Symbian Classic")); }

// sent to the app when the keyboard over the lower half closes; not named in the SDK's headers
const TInt KClSplitInputEnabled = 0x2001E2C0, KClSplitInputDisabled = 0x2001E2C1;

const TInt KPageEq = 100;           // CClPage::iType: the equaliser, after the model's own TUiPageType

class MClViewHost
    {
public:
    virtual void ViewOnL(CAknToolbar* aBar) = 0;
    virtual void MenuL(CEikMenuPane& aPane) = 0;        // the Options menu is about to open
    };

class CClassicView : public CAknView
    {
public:
    CClassicView(MClViewHost& aHost) : iHost(aHost) {}
    void ConstructL() { BaseConstructL(R_CL_VIEW); }
    TUid Id() const { return TUid::Uid(1); }
    void DoActivateL(const TVwsViewId&, TUid, const TDesC8&) { iHost.ViewOnL(Toolbar()); }
    void DoDeactivate() {}
    // the softkeys: in a view app they are the view's, CAknAppUi::Cba() has none
    CCoeControl* Keys() { return Cba(); }
    void ShowKeys(TBool aOn) { if (Cba()) Cba()->MakeVisible(aOn); }
    void HandleCommandL(TInt aCmd) { AppUi()->HandleCommandL(aCmd); }
    void DynInitMenuPaneL(TInt aId, CEikMenuPane* aPane) { if (aId == R_CL_MENU) iHost.MenuL(*aPane); }
private:
    MClViewHost& iHost;
    };

// ------------------------------------------------------------------ settings
// The model's settings as a setting list. Its lines explain themselves ("On: related songs after the
// queue"); a setting list shows the value only.
static TPtrC ShortValue(const TDesC& aText)
    {
    if (aText.Left(3) == _L("On:")) return aText.Left(2);
    if (aText.Left(4) == _L("Off:")) return aText.Left(3);
    if (aText.Left(2) == _L(" (")) return aText.Mid(2, aText.Length() - 3);      // the sleep timer: " (15 min)"
    TInt i = aText.Find(_L(". "));
    return i > 0 ? aText.Left(i) : TPtrC(aText);
    }

static TInt ClDb(TInt aMb) { return (aMb + (aMb < 0 ? -50 : 50)) / 100; }

class MClSettingsHost
    {
public:
    virtual void SettingTapped() = 0;
    };

class CSettingsPage : public CCoeControl, public MEikListBoxObserver
    {
public:
    CSettingsPage(MClassicHost& aHost, MUiModel& aModel, MClSettingsHost& aObs, TBool aEq) : iHost(aHost), iModel(aModel), iObs(aObs), iEq(aEq) {}
    ~CSettingsPage() { delete iList; delete iBg; iRows.ResetAndDestroy(); iKeys.Close(); }
    enum { EEqOn = 0, EEqPreset, EEqBass, EEqLoud, EEqWide, EEqReset, EEqBand /* and the others after it */ };
    void ConstructL(const TRect& aRect, MObjectProvider* aParent)
        {
        SetMopParent(aParent);
        CreateWindowL();
        iBg = CAknsBasicBackgroundControlContext::NewL(KAknsIIDQsnBgAreaMain, aRect, EFalse);
        iList = new (ELeave) CAknSettingStyleListBox;
        iList->SetContainerWindowL(*this);
        iList->ConstructL(this, EAknListBoxSelectionList);
        iList->CreateScrollBarFrameL(ETrue);
        iList->ScrollBarFrame()->SetScrollBarVisibilityL(CEikScrollBarFrame::EOff, CEikScrollBarFrame::EAuto);
        iList->SetListBoxObserver(this);
        FillL();
        SetRect(aRect);
        ActivateL();
        }
    void FillL()
        {
        TInt at = iList->CurrentItemIndex(), top = iList->TopItemIndex();
        iRows.ResetAndDestroy();
        iKeys.Reset();
        if (!iEq) iModel.RowsL(EPageSettings, iRows);
        CDesCArray* text = static_cast<CDesCArray*>(iList->Model()->ItemTextArray());
        text->Reset();
        if (iEq) EqRowsL(*text);
        for (TInt i = 0; i < iRows.Count(); )
            {
            TInt k = iRows[i]->iArg;
            // headings, what Classic does not have (agreed) and what is in Options or on Back
            if (iRows[i]->iIcon < 0 || k == ESkScale || k == ESkStatusBar || k == ESkFake || k == KSetBench ||
                k == ESkAbout || k == KSetMinimize || k == KSetExit)
                {
                delete iRows[i];
                iRows.Remove(i);
                continue;
                }
            TBuf<220> row(_L(" \t"));
            row.Append(iRows[i]->iTitle->Left(60));
            row.Append(_L("\t\t"));
            TBuf<40> style;
            if (k == ESkInterface) { StyleText(iHost.ClassicStyle(), style); row.Append(style); }
            else if (k == ESkSignIn) row.Append(_L("Not signed in"));       // how to is in the query
            else if (iRows[i]->iSub) row.Append(ShortValue(*iRows[i]->iSub).Left(140));
            text->AppendL(row);
            iKeys.AppendL(k);
            i++;
            }
        iList->HandleItemAdditionL();
        if (iKeys.Count())
            {
            if (top > 0) iList->SetTopItemIndex(Min(top, iKeys.Count() - 1));
            iList->SetCurrentItemIndex(Max(0, Min(at, iKeys.Count() - 1)));
            }
        if (IsActivated()) DrawDeferred();
        }
    TInt Key() const                    // of the row that is on, -1: none
        {
        TInt i = iList->CurrentItemIndex();
        return i >= 0 && i < iKeys.Count() ? iKeys[i] : -1;
        }
    TBool Eq() const { return iEq; }
    const CUiRow* Current() const
        {
        TInt i = iList->CurrentItemIndex();
        return i >= 0 && i < iRows.Count() ? iRows[i] : NULL;
        }
    TKeyResponse OfferKeyEventL(const TKeyEvent& k, TEventCode t)
        { return IsVisible() ? iList->OfferKeyEventL(k, t) : EKeyWasNotConsumed; }
private:
    void EqRowL(CDesCArray& aText, TInt aKey, const TDesC& aName, const TDesC& aValue)
        {
        TBuf<120> row(_L(" \t"));
        row.Append(aName);
        row.Append(_L("\t\t"));
        row.Append(aValue.Left(60));
        aText.AppendL(row);
        iKeys.AppendL(aKey);
        }
    void EqRowsL(CDesCArray& aText)
        {
        TUiEq q;
        if (!iModel.Eq(q)) return;
        const RPointerArray<HBufC>* names = NULL;
        iModel.Strings(EStrEqPresets, names);
        TInt has = q.iHas < 0 ? 15 : q.iHas;            // not known before the first song
        TPtrC on(_L("On")), off(_L("Off")), none(_L("Not on this phone"));
        EqRowL(aText, EEqOn, _L("Equaliser"), q.iOn ? on : off);
        EqRowL(aText, EEqPreset, _L("Preset"), names && q.iPreset >= 0 && q.iPreset < names->Count() ? TPtrC(*(*names)[q.iPreset]) : TPtrC());
        EqRowL(aText, EEqBass, _L("Bass boost"), !(has & EUiEqBass) ? none : (q.iBass ? on : off));
        EqRowL(aText, EEqLoud, _L("Loudness"), !(has & EUiEqLoud) ? none : (q.iLoud ? on : off));
        TBuf<24> t;
        t.Format(_L("%d%%"), q.iWide);
        EqRowL(aText, EEqWide, _L("Wide stereo"), has & EUiEqWide ? TPtrC(t) : none);
        for (TInt i = 0; i < KUiEqBands; i++)
            {
            TBuf<24> hz;
            if (q.iHz[i] < 1000) hz.Format(_L("%d Hz"), q.iHz[i]);
            else if (q.iHz[i] % 1000 >= 100) hz.Format(_L("%d.%d kHz"), q.iHz[i] / 1000, q.iHz[i] % 1000 / 100);
            else hz.Format(_L("%d kHz"), q.iHz[i] / 1000);
            TInt db = ClDb(q.iLevel[i]);
            t.Format(db > 0 ? _L("+%d dB") : _L("%d dB"), db);
            EqRowL(aText, EEqBand + i, hz, t);
            }
        EqRowL(aText, EEqReset, _L("Reset"), _L("Flat, effects off"));
        }
    void SizeChanged() { if (iBg) iBg->SetRect(Rect()); if (iList) iList->SetRect(Rect()); }
    TInt CountComponentControls() const { return iList ? 1 : 0; }
    CCoeControl* ComponentControl(TInt) const { return iList; }
    void Draw(const TRect&) const { AknsDrawUtils::Background(AknsUtils::SkinInstance(), iBg, this, SystemGc(), Rect()); }
    TTypeUid::Ptr MopSupplyObject(TTypeUid aId)
        {
        if (iBg && aId.iUid == MAknsControlContext::ETypeId) return MAknsControlContext::SupplyMopObject(aId, iBg);
        return CCoeControl::MopSupplyObject(aId);
        }
    void HandleListBoxEventL(CEikListBox*, TListBoxEvent e)
        {
        if (e == EEventEnterKeyPressed || e == EEventItemSingleClicked) iObs.SettingTapped();
        }
    MClassicHost& iHost;
    MUiModel& iModel;
    MClSettingsHost& iObs;
    CAknSettingStyleListBox* iList;
    CAknsBasicBackgroundControlContext* iBg;
    RPointerArray<CUiRow> iRows;
    RArray<TInt> iKeys;                 // what each row sets
    TBool iEq;                          // the equaliser, not the model's settings
    };

// a level of the equaliser or the wide stereo: heard while the slider moves
class CSoundPage : public CAknSliderSettingPage, public MAknSettingPageObserver
    {
public:
    CSoundPage(MUiModel& aModel, const TDesC& aTitle, TInt aBand, TInt& aValue, TInt aMin, TInt aMax)
        : CAknSliderSettingPage(&aTitle, EAknSettingPageNoOrdinalDisplayed, EAknCtSlider, aBand < 0 ? R_CL_WIDE : R_CL_DB,
                                aBand < 0 ? R_CL_WIDE_PAGE : R_CL_DB_PAGE, aValue),
          iModel(aModel), iBand(aBand), iWas(aValue), iMin(aMin), iMax(aMax) {}
    void ConstructL()
        {
        CAknSliderSettingPage::ConstructL();
        SliderControl()->SetRange(iMin, iMax);
        if (iBand >= 0)
            {
            TBuf<16> t;
            t.Format(_L("%d dB"), iMin);
            SliderControl()->SetMinimumTextL(t);
            t.Format(_L("+%d dB"), iMax);
            SliderControl()->SetMaximumTextL(t);
            }
        SliderControl()->SetValueL(iWas);
        SetSettingPageObserver(this);
        }
private:
    void HandleSettingPageEventL(CAknSettingPage*, TAknSettingPageEvent aEvent)
        {
        if (aEvent != EEventSettingChanged) return;
        TInt v = SliderControl()->Value();
        if (iBand < 0) iModel.SetEq(EEqSetWide, 1, v);
        else iModel.SetEq(EEqSetBand, iBand, v * 100);
        }
    MUiModel& iModel;
    TInt iBand;                         // -1: wide stereo
    TInt iWas, iMin, iMax;
    };

// ------------------------------------------------------------------ the menu of a long press
class CHeldMenu : public CBase, public MEikMenuObserver
    {
public:
    // the row picked, -1: closed without
    TInt RunL(const MDesCArray& aRows, const TPoint& aAt)
        {
        CAknStylusPopUpMenu* m = CAknStylusPopUpMenu::NewL(this, aAt);
        CleanupStack::PushL(m);
        for (TInt i = 0; i < aRows.MdcaCount(); i++) m->AddMenuItemL(aRows.MdcaPoint(i), KFirst + i);
        m->SetPosition(aAt);
        iPick = KErrCancel;
        m->ShowMenu();
        if (!iDone) iWait.Start();
        iDone = EFalse;
        CleanupStack::PopAndDestroy(m);
        return iPick < 0 ? -1 : iPick;
        }
    TBool Open() const { return iWait.IsStarted(); }
    void Close() { ProcessCommandL(KErrCancel); }
    void SetEmphasis(CCoeControl*, TBool) {}
    void ProcessCommandL(TInt aCmd)
        {
        iPick = aCmd >= KFirst ? aCmd - KFirst : KErrCancel;
        if (iWait.IsStarted()) iWait.AsyncStop();
        else iDone = ETrue;
        }
private:
    enum { KFirst = 0x6400 };
    CActiveSchedulerWait iWait;
    TInt iPick;
    TBool iDone;
    };

// in avkon.dll of Anna and Belle, but its header is not in the SDK: the phone's own small message
class CAknDiscreetPopup
    {
public:
    IMPORT_C static TInt ShowLocalPopupL(const TDesC& aTitle, const TDesC& aText, CGulIcon* aIcon, const TAknsItemID& aSkinId,
        const TDesC& aBitmapFile, TInt aBitmap, TInt aMask, TInt aFlags, TInt aCommand, MEikCommandObserver* aObserver);
    };

// ------------------------------------------------------------------ app UI
class CClassicAppUi : public CAknViewAppUi, public MClViewHost, public MClListHost, public MClNowHost, public MClSettingsHost, public MAknTabObserver,
                      public MAknToolbarObserver, public MUiModelObserver, public MUiHost, public MUiThumbsObserver
    {
public:
    CClassicAppUi(MClassicHost& aHost) : iHost(aHost), iRow(-1), iHeldRow(-1), iPicked(-1) {}
    ~CClassicAppUi();
    void ConstructL();
    void HandleCommandL(TInt aCmd);
private:
    void PartsL();
    // pages
    CClPage& Top() { return iStack.Count() ? *iStack[iStack.Count() - 1] : *iRoot[iTab]; }
    void PushL(CClPage* aPage);                 // takes it from the cleanup stack
    void Leave(CClPage& aPage);                 // another page goes over it
    void Back();
    void ShowL();                               // what is on top now
    TBool OnQueue() const { return iNowOpen && iNowTab == ENowQueue; }
    CClPage& Listed() { return OnQueue() ? *iQueue : Top(); }      // the page the list shows
    void Keep() { Listed().iTop = iList->TopRow(); }
    void RefillL() { Keep(); FillL(); }
    CAknNavigationDecorator* TabsL(const TDesC* const* aNames, TInt aCount, TInt aWidth);
    void SearchL(TBool aOnline);                // what is in the search field
    void WordsL(const TDesC& aText);            // searches for this
    TInt ChoiceL(const TDesC& aTitle, const MDesCArray& aOptions, TInt aNow);      // a setting page; -1: cancelled
    TInt PickL(const TDesC& aTitle, const MDesCArray& aOptions);                   // a list query
    void SortL();
    void MoodL();
    void SelectL();
    TRect PageRect();
    void FillL();
    void FrameL();                              // title, tabs, buttons
    void ButtonL(const TAknsItemID& aId, TInt aCmd, const TDesC& aHelp);
    void TabL(TInt aTab);
    void NowL(TBool aOpen);
    void ChangeL();
    void OpenRowL(TInt aRow);
    void AboutL();
    void OpenEqL();
    static TBool IsSettings(const CClPage& aPage) { return aPage.iType == EPageSettings || aPage.iType == KPageEq; }
    TBool OnSettings() { return !iNowOpen && IsSettings(Top()); }
    void EqL(TInt aKey);
    void VideoL();                              // it came or went
    void FullL(TBool aOn, TBool aTurn);
    void PlaceVideo();
    void CloseVideo();
    void ResizeL();
    void Soon(TInt aWhat) { iSoon |= aWhat; iSoonCb->CallBack(); }
    static TInt SoonCb(TAny* aSelf);
    void SoonL();
    void SignInL();
    // MClViewHost, MClListHost, MClNowHost, tabs, toolbar
    void ViewOnL(CAknToolbar* aBar);
    void MenuL(CEikMenuPane& aPane);
    void RowTapped(TInt aRow) { iRow = aRow; Soon(ESoonOpen); }
    void RowHeld(TInt aRow, const TPoint& aScreen) { iHeldRow = aRow; iHeldAt = aScreen; Soon(ESoonHeld); }
    void WantMore() { Soon(ESoonMore); }
    void Typed(TBool aDone) { Soon(aDone ? ESoonSearch : ESoonTyped); }
    void SettingTapped() { Soon(ESoonSetting); }
    void NowCommand(TInt aCmd, TInt aArg) { iModel->Command(aCmd, NULL, aArg); }
    void TabChangedL(TInt aIndex);
    void OfferToolbarEventL(TInt aCmd) { HandleCommandL(aCmd); }
    // MUiModelObserver, MUiThumbsObserver
    void ModelChanged(TInt aWhat, TInt aFeed);
    void ThumbReady(const TDesC8& aUrl);
    // MUiHost
    void HostToast(const TDesC& aText);
    void VolumeL();
    void KeyboardUprightL();
    void HostListL(const TDesC& aTitle, const TDesC& aEmpty, RPointerArray<CUiItem>& aItems, TInt aKey, TBool aReplace);
    void HostOpenL(TInt aPageType, const CUiItem* aItem);
    void HostRefresh() { TRAP_IGNORE(FillL()); }
    void HostMinimize();
    void HostPlayerClose() { TRAP_IGNORE(NowL(EFalse)); }
    void HostPlayerOpen() { iFromList = ETrue; TRAP_IGNORE(NowL(ETrue)); }
    void HostBack() { Back(); }
    void HostExit();
    void HostEq() { TRAP_IGNORE(OpenEqL()); }
    TBool HostOwnVideo() { return ETrue; }
    void HostPointer(const TPointerEvent& aEvent)
        {
        if (iFull && iFullBar) iFullBar->PicturePointer(aEvent);
        else if (!iFull && aEvent.iType == TPointerEvent::EButton1Up) Soon(ESoonFull);
        }
    void NowSmall() { Soon(ESoonFull); }
    TInt HostPageType() { return Top().iType; }
    TInt HostPageKey() { return Top().iKey; }
    TInt HostChoose(const TDesC& aTitle, const MDesCArray& aOptions);
    void HostOfflineRoot(TBool aOn, TInt aKey, const TDesC& aTitle);
    TBool HostSelect(const CUiItem* aItem, TBool aDo);
    // framework
    TKeyResponse HandleKeyEventL(const TKeyEvent& aKey, TEventCode aType);
    void HandleResourceChangeL(TInt aType);
    void HandleForegroundEventL(TBool aFg);

    enum { ESoonOpen = 1, ESoonHeld = 2, ESoonMore = 4, ESoonFrame = 8, ESoonTyped = 16, ESoonSearch = 32, ESoonSetting = 64, ESoonSelect = 128, ESoonVideo = 256, ESoonFull = 512 };
    enum { ENowSong = 0, ENowLyrics, ENowQueue };   // the tabs of Now playing
    enum { KTabs = 3 };                 // EPageHome, EPageExplore, EPageLibrary
    MClassicHost& iHost;
    MUiModel* iModel;                   // the exe's
    TInt iRes;
    CClassicView* iView;                // the framework's
    CAknToolbar* iBar;                  // the view's, NULL until it is on
    TInt iBarHas;                       // which buttons it shows now
    CAknNavigationControlContainer* iNavi;
    CAknNavigationDecorator* iTabsDeco;
    CAknNavigationDecorator* iLineDeco;
    CAknTabGroup* iTabs;
    CAknNavigationDecorator* iFindDeco;
    CAknNavigationDecorator* iNowDeco;
    CClPage* iQueue;
    TInt iNowTab;
    TInt iPicked;                       // the song the select list starts with
    CListPage* iList;
    CNowPage* iNow;
    CLyricsPage* iLyrics;
    CCoeControl* iOnStack;              // the page that shows
    TBool iVideo;                       // the picture is in Now playing
    TBool iFull;                        // ... and over the whole screen
    CFullBar* iFullBar;                 // its controls, only then
    TBool iWantFull;                    // the phone is sideways: full screen once it plays
    TBool iTurned;                      // full screen turned the app sideways
    TBool iFromList;                    // it was picked in the list of videos: Back goes there
    CSettingsPage* iSettings;
    CClPage* iRoot[KTabs];
    CClPage* iOnlineHome;               // offline mode: iRoot[0] is the phone's music, this waits
    RPointerArray<CClPage> iStack;
    TInt iTab;
    TBool iNowOpen;
    TBool iFilling, iAgain;
    TBool iReady;
    CAsyncCallBack* iSoonCb;            // a tap is answered after the control's own event is over
    TInt iSoon;
    TInt iRow, iHeldRow;
    TPoint iHeldAt;
    TBool iHeld;                        // the next menu belongs at iHeldAt
    CHeldMenu* iMenu;
    TInt iVolume;
    CAknInfoPopupNoteController* iVolPop;
    TBool iKeysOpen;                    // the touch keyboard is on the screen
    };

void CClassicAppUi::ConstructL()
    {
    BaseConstructL(EAknEnableSkin | EAknTouchCompatible | EAknSingleClickCompatible);
    { TBuf<40> v; v.Copy(_L8("RetroYTM " RYTMN_VERSION " start (classic)")); iHost.ClassicLog(v); }
    TRAPD(err, PartsL());
    TBuf<60> t;
    t.Format(_L("classic: started %d"), err);
    iHost.ClassicLog(t);
    User::LeaveIfError(err);
    }

void CClassicAppUi::PartsL()
    {
    TFileName f(Application()->AppFullName().Left(2));
    f.Append(_L("\\resource\\retroytmcl.rsc"));
    BaflUtils::NearestLanguageFile(iEikonEnv->FsSession(), f);
    iRes = iEikonEnv->AddResourceFileL(f);
    iSoonCb = new (ELeave) CAsyncCallBack(TCallBack(SoonCb, this), CActive::EPriorityStandard);
    iMenu = new (ELeave) CHeldMenu;
    _LIT(KApp, "RetroYTM");
    for (TInt i = 0; i < KTabs; i++) { iRoot[i] = CClPage::NewLC(i, KApp); CleanupStack::Pop(iRoot[i]); }

    iNavi = static_cast<CAknNavigationControlContainer*>(StatusPane()->ControlL(TUid::Uid(EEikStatusPaneUidNavi)));
    _LIT(KHome, "Home"); _LIT(KExplore, "Explore"); _LIT(KLib, "Library");
    _LIT(KSongs, "Songs"); _LIT(KVideos, "Videos"); _LIT(KAlbums, "Albums"); _LIT(KArtists, "Artists"); _LIT(KLists, "Playlists");
    _LIT(KSong, "Song"); _LIT(KLyrics, "Lyrics"); _LIT(KQueue, "Queue");
    const TDesC* main[KTabs] = { &KHome, &KExplore, &KLib };
    const TDesC* find[5] = { &KSongs, &KVideos, &KAlbums, &KArtists, &KLists };     // as the model numbers them
    const TDesC* now[3] = { &KSong, &KLyrics, &KQueue };
    iTabsDeco = TabsL(main, KTabs, EAknTabWidthWithThreeTabs);
    iTabs = static_cast<CAknTabGroup*>(iTabsDeco->DecoratedControl());
    iFindDeco = TabsL(find, 5, EAknTabWidthWithThreeTabs);
    iNowDeco = TabsL(now, 3, EAknTabWidthWithThreeTabs);
    iQueue = CClPage::NewLC(EPageList, KQueue);
    CleanupStack::Pop(iQueue);
    iQueue->iKey = KListKeyQueue;
    iLineDeco = iNavi->CreateNavigationLabelL(KNullDesC);

    CClassicView* v = new (ELeave) CClassicView(*this);
    CleanupStack::PushL(v);
    v->ConstructL();
    AddViewL(v);                    // takes it
    CleanupStack::Pop(v);
    iView = v;
    SetDefaultViewL(*v);

    iModel = &iHost.ClassicModelL(*this, *this, *this);
    iVolume = iModel->VolumePermille();
    iList = new (ELeave) CListPage(iHost, *this);
    iList->ConstructL(PageRect(), this);
    iHost.ClassicStartL();          // may open a page: offline mode, or no network the last time
    iReady = ETrue;
    ShowL();
    }

// a row of tabs, the first one on; their ids are 0, 1, 2...
CAknNavigationDecorator* CClassicAppUi::TabsL(const TDesC* const* aNames, TInt aCount, TInt aWidth)
    {
    CAknNavigationDecorator* d = iNavi->CreateTabGroupL(this);
    CleanupStack::PushL(d);
    CAknTabGroup* g = static_cast<CAknTabGroup*>(d->DecoratedControl());
    g->SetTabFixedWidthL(aWidth);
    for (TInt i = 0; i < aCount; i++) g->AddTabL(i, *aNames[i]);
    g->SetActiveTabById(0);
    CleanupStack::Pop(d);
    return d;
    }

CClassicAppUi::~CClassicAppUi()
    {
    if (iMenu && iMenu->Open()) iMenu->Close();
    iReady = EFalse;
    delete iVolPop;
    delete iFullBar;
    delete iSoonCb;
    if (iList) iList->Drop();
    if (iOnStack) RemoveFromStack(iOnStack);
    delete iSettings;
    delete iLyrics;
    delete iNow;
    delete iList;
    iStack.ResetAndDestroy();
    for (TInt i = 0; i < KTabs; i++) delete iRoot[i];
    delete iOnlineHome;
    delete iQueue;
    delete iTabsDeco;
    delete iFindDeco;
    delete iNowDeco;
    delete iLineDeco;
    iHost.ClassicStop();
    delete iMenu;
    if (iRes) iEikonEnv->DeleteResourceFile(iRes);
    iHost.ClassicLog(_L("exit (classic app ui destroyed)"));
    }

// ------------------------------------------------------------------ pages
// the model's feed for albums and playlists is one for all: a page that is covered takes its rows along
void CClassicAppUi::Leave(CClPage& aPage)
    {
    Keep();
    TInt feed = aPage.Feed();
    if ((feed != EFeedDetail && feed != EFeedSearch) || aPage.iKeep) return;
    iList->Drop();
    aPage.iKeep = iModel->KeepFeed(feed);
    aPage.iAsked = EFalse;              // nothing to keep: asked again when it is back
    }

void CClassicAppUi::PushL(CClPage* aPage)
    {
    iStack.ReserveL(iStack.Count() + 1);
    if (iList) Leave(Top());
    if (iVideo) CloseVideo();
    aPage->iOverNow = iNowOpen && !(iVideo && iFromList);
    iStack.AppendL(aPage);
    CleanupStack::Pop(aPage);
    iNowOpen = EFalse;
    if (iReady) ShowL();
    }

void CClassicAppUi::Back()
    {
    if (iFull) { TRAP_IGNORE(FullL(EFalse, EFalse)); return; }
    if (iNowOpen && iVideo) { CloseVideo(); return; }           // to the song, or to the list of videos
    if (iNowOpen) { TRAP_IGNORE(NowL(EFalse)); return; }
    if (iStack.Count())
        {
        iList->Drop();
        iNowOpen = Top().iOverNow && iNow;
        delete iStack[iStack.Count() - 1];
        iStack.Remove(iStack.Count() - 1);
        CClPage& p = Top();
        if (p.iKeep)
            {
            iModel->RestoreFeed(p.Feed(), p.iKeep);
            p.iKeep = NULL;
            p.iAsked = ETrue;
            }
        if (p.iType == EPageSearch && p.iQuery) { TRAP_IGNORE(iList->SetFindTextL(*p.iQuery)); }
        TRAP_IGNORE(ShowL());
        return;
        }
    // the first page: music goes on in the background, as in the phone's own player, else the app closes
    TInt st = iModel->PlayState();
    if (st == EUiPlaying || st == EUiLoading) HostMinimize();
    else HostExit();
    }

void CClassicAppUi::FillL()
    {
    if (!iReady || IsSettings(Listed())) return;
    if (iFilling) { iAgain = ETrue; return; }       // the model answered while the rows are being made
    iFilling = ETrue;
    TInt err = KErrNone;
    for (TInt i = 0; i < 4; i++)
        {
        iAgain = EFalse;
        TRAP(err, iList->FillL(Listed(), *iModel));
        if (err != KErrNone || !iAgain) break;
        }
    iFilling = EFalse;
    if (err != KErrNone)
        {
        iList->Drop();
        TBuf<40> t;
        t.Format(_L("classic: page failed %d"), err);
        iHost.ClassicLog(t);
        }
    }

void CClassicAppUi::ShowL()
    {
    if (!iReady) return;
    TBool settings = OnSettings();
    TBool eq = Top().iType == KPageEq;
    if (iSettings && (!IsSettings(Top()) || iSettings->Eq() != eq))
        {
        if (iOnStack == iSettings) { RemoveFromStack(iSettings); iOnStack = NULL; }
        delete iSettings;
        iSettings = NULL;
        }
    if (settings && !iSettings)
        {
        iSettings = new (ELeave) CSettingsPage(iHost, *iModel, *this, eq);
        iSettings->ConstructL(PageRect(), this);
        }
    if (iSettings) iSettings->MakeVisible(settings);
    TBool song = iNowOpen && iNowTab == ENowSong, words = iNowOpen && iNowTab == ENowLyrics;
    if (iNow) iNow->MakeVisible(song);
    if (song) iNow->SongL(*iModel);
    if (words && !iLyrics)
        {
        CLyricsPage* l = new (ELeave) CLyricsPage(*this);
        CleanupStack::PushL(l);
        l->ConstructL(PageRect(), this);
        CleanupStack::Pop(l);
        iLyrics = l;
        }
    if (words && !iLyrics->IsVisible()) iLyrics->Follow();
    if (iLyrics) iLyrics->MakeVisible(words);
    if (words) iLyrics->FillL(*iModel);
    PlaceVideo();
    if (!iNowOpen && Top().iType == EPageSearch) { TRAP_IGNORE(KeyboardUprightL()); }
    if (!IsSettings(Listed())) FillL();
    else iList->Drop();                         // its feed may change while it is not looked at
    iList->MakeVisible(!song && !words && !settings);
    // only the page that shows gets keys and focus: a hidden one above it would keep the keyboard from the search field
    CCoeControl* on = song ? (CCoeControl*)iNow : (words ? (CCoeControl*)iLyrics : (settings ? (CCoeControl*)iSettings : (CCoeControl*)iList));
    if (on != iOnStack)
        {
        if (iOnStack) RemoveFromStack(iOnStack);
        iOnStack = NULL;
        AddToStackL(on);
        iOnStack = on;
        }
    FrameL();
    }

// what the panes and the bottom bar leave; ClientRect() counts the bar only in some states
TRect CClassicAppUi::PageRect()
    {
    TRect r = ClientRect();
    if (iBar && iBar->IsShown() && iBar->Size().iWidth > 0)
        {
        TRect b(iBar->PositionRelativeToScreen(), iBar->Size());
        if (b.Width() > b.Height()) { if (b.iTl.iY > r.iTl.iY) r.iBr.iY = Min(r.iBr.iY, b.iTl.iY); }
        else if (b.iTl.iX > r.iTl.iX) r.iBr.iX = Min(r.iBr.iX, b.iTl.iX);
        }
    // a bar without buttons has no size, its softkeys do; they are at the edge, the place they report is wrong
    CCoeControl* keys = iView->Keys();
    if (!keys || !keys->IsVisible()) return r;
    TSize k = keys->Size(), s = iCoeEnv->ScreenDevice()->SizeInPixels();
    if (k.iWidth > k.iHeight) { if (k.iHeight < s.iHeight / 2) r.iBr.iY = Min(r.iBr.iY, s.iHeight - k.iHeight); }
    else if (k.iWidth < s.iWidth / 2) r.iBr.iX = Min(r.iBr.iX, s.iWidth - k.iWidth);
    return r;
    }

void CClassicAppUi::NowL(TBool aOpen)
    {
    if (aOpen == iNowOpen || !iReady) return;
    if (!aOpen && iVideo) CloseVideo();
    if (aOpen && !iNow)
        {
        CNowPage* n = new (ELeave) CNowPage(iHost, *this);
        CleanupStack::PushL(n);
        n->ConstructL(PageRect(), this);
        CleanupStack::Pop(n);
        iNow = n;
        }
    if (aOpen) Keep();
    iNowOpen = aOpen;
    iNowTab = ENowSong;
    static_cast<CAknTabGroup*>(iNowDeco->DecoratedControl())->SetActiveTabById(ENowSong);
    ShowL();
    }

void CClassicAppUi::TabL(TInt aTab)
    {
    if (aTab == iTab || iOnlineHome) return;
    if (!iStack.Count()) Keep();
    iTab = aTab;
    if (iTabs->ActiveTabId() != aTab) iTabs->SetActiveTabById(aTab);
    ShowL();
    }

void CClassicAppUi::TabChangedL(TInt aIndex)
    {
    if (iNowOpen)
        {
        if (aIndex == iNowTab) return;
        if (OnQueue()) Keep();
        iNowTab = aIndex;
        const RPointerArray<CUiItem>* q = NULL;
        if (OnQueue()) iQueue->iTop = Max(0, iModel->Queue(q) - 1);     // the song that plays, in its place
        ShowL();
        return;
        }
    CClPage& p = Top();
    if (p.iType != EPageSearch) { TabL(aIndex); return; }
    if (aIndex == p.iFilter) return;
    p.iFilter = aIndex;
    p.iTop = 0;
    p.iAsked = EFalse;                  // the same words, another kind
    if (p.iOnline) FillL();
    else SearchL(ETrue);
    }

void CClassicAppUi::ButtonL(const TAknsItemID& aId, TInt aCmd, const TDesC& aHelp)
    {
    CGulIcon* ic = ClIconL(aId, 0);
    CleanupStack::PushL(ic);
    CAknButton* b = CAknButton::NewL(ic, NULL, NULL, NULL, KNullDesC, aHelp, 0, 0);
    CleanupStack::Pop(ic);
    CleanupStack::PushL(b);
    iBar->AddItemL(b, EAknCtButton, aCmd, 0);
    CleanupStack::Pop(b);
    }

void CClassicAppUi::FrameL()
    {
    CClPage& p = Top();
    TBool settings = OnSettings();
    TPtrC title(iNowOpen ? TPtrC(iVideo ? _L("Video") : _L("Now playing")) : TPtrC(*p.iTitle));
    TBuf<40> of;
    if (OnQueue())
        {
        const RPointerArray<CUiItem>* q = NULL;
        TInt at = iModel->Queue(q);
        if (q && q->Count()) { of.Format(_L("%d of %d"), at + 1, q->Count()); title.Set(of); }
        }
    static_cast<CAknTitlePane*>(StatusPane()->ControlL(TUid::Uid(EEikStatusPaneUidTitle)))->SetTextL(title);
    const RPointerArray<CUiItem>* songs = iNowOpen || settings ? NULL : iList->Tracks();
    TBool offline = iModel->Setting(ESetOfflineMode);
    if (iNowOpen && !iVideo) iNavi->PushL(*iNowDeco);
    else if (!iNowOpen && p.iType == EPageSearch && !offline)
        {
        CAknTabGroup* g = static_cast<CAknTabGroup*>(iFindDeco->DecoratedControl());
        if (g->ActiveTabId() != p.iFilter) g->SetActiveTabById(p.iFilter);
        iNavi->PushL(*iFindDeco);
        }
    else if (!iNowOpen && !iStack.Count() && !iOnlineHome) iNavi->PushL(*iTabsDeco);
    else
        {
        TBuf<60> t;
        if (iNowOpen) iModel->PlayerFormat(t);              // Video 360p
        else if (offline && (p.iType == EPageSearch || !iStack.Count())) t.Copy(_L("Offline"));
        else if (songs) t.Format(songs->Count() == 1 ? _L("%d song") : _L("%d songs"), songs->Count());
        static_cast<CAknNaviLabel*>(iLineDeco->DecoratedControl())->SetTextL(t);
        iNavi->PushL(*iLineDeco);
        iNavi->DrawDeferred();
        }
    if (!iBar) return;
    // the bottom bar: only touched when its buttons change
    TBool files = p.iKey == KListKeyLocal || p.iKey == KListKeyLocalSel || p.iKey == KListKeyHires || p.iKey == KListKeyDownloads ||
                  p.iKey == KListKeyCached || p.iKey == KListKeyVideos || p.iKey == KListKeyLocalFind;
    TInt has;
    if (iFull) return;                      // no bar over the picture
    if (iNowOpen && iVideo) has = 0x800;
    else if (iNowOpen)
        {
        const CUiItem* it = iModel->Current();
        has = 0x100 | (iModel->Shuffle() ? 1 : 0) | (it && iModel->Liked(*it) ? 2 : 0) | (iModel->Repeat() << 2);
        }
    else if (settings) has = 0x200;
    else if (p.iType == EPageSearch) has = 0x400;
    else if (iStack.Count() && songs) has = 0x400 | 1 | (files ? 4 : 2);
    else has = 0x400 | 8;
    if (has == iBarHas) return;
    static const TInt all[] = { ECmdBarNow, ECmdBarShuffleAll, ECmdBarDownload, ECmdBarShuffle, ECmdBarLike, ECmdBarRepeat, ECmdBarSearch,
                                ECmdBarSong, ECmdBarFull };
    for (TInt i = 0; i < 9; i++) if (iBar->ControlOrNull(all[i])) iBar->RemoveItem(all[i]);
    iBarHas = 0;                        // if a button cannot be made, the next call tries again
    if (has & 0x100)
        {
        ButtonL(has & 1 ? KAknsIIDQtgToolbarShuffle : KAknsIIDQtgToolbarShuffleOff, ECmdBarShuffle, _L("Shuffle"));
        ButtonL(has & 2 ? KAknsIIDQtgToolbarFavouriteRemove : KAknsIIDQtgToolbarFavouriteAdd, ECmdBarLike, _L("Like"));
        TInt r = has >> 2 & 3;
        ButtonL(r == EUiRepeatOne ? KAknsIIDQtgToolbarRepeatOne : (r == EUiRepeatAll ? KAknsIIDQtgToolbarRepeat : KAknsIIDQtgToolbarRepeatOff),
                ECmdBarRepeat, _L("Repeat"));
        }
    else if (has & 0x800)
        {
        ButtonL(KAknsIIDQtgToolbarAudioOn, ECmdBarSong, _L("Song"));
        ButtonL(KAknsIIDQgnIndiTbFullscreen, ECmdBarFull, _L("Full screen"));
        }
    else if (has & 0x400)
        {
        if (has & 8) ButtonL(KAknsIIDQtgToolbarSearch, ECmdBarSearch, _L("Search"));
        if (has & 1) ButtonL(KAknsIIDQtgToolbarShuffle, ECmdBarShuffleAll, _L("Shuffle"));
        ButtonL(KAknsIIDQtgToolbarNowplay, ECmdBarNow, _L("Now playing"));
        if (has & 2) ButtonL(KAknsIIDQgnPropPhoneMemcLarge, ECmdBarDownload, _L("Download"));
        if (has & 4) ButtonL(KAknsIIDQtgToolbarSearch, ECmdBarSearch, _L("Search"));
        }
    iBar->SetToolbarVisibility(ETrue);
    iBar->DrawDeferred();
    iBarHas = has;
    }

// ------------------------------------------------------------------ taps
TInt CClassicAppUi::SoonCb(TAny* aSelf)
    {
    CClassicAppUi* self = static_cast<CClassicAppUi*>(aSelf);
    TRAPD(err, self->SoonL());
    if (err != KErrNone)
        {
        TBuf<40> t;
        t.Format(_L("classic: tap failed %d"), err);
        self->iHost.ClassicLog(t);
        }
    return 0;
    }

void CClassicAppUi::SoonL()
    {
    TInt what = iSoon;
    iSoon = 0;
    if (what & ESoonFrame) FrameL();
    if (what & ESoonMore)
        {
        TInt feed = Top().Feed();
        if (feed >= 0 && iModel->CanMore(feed) && !iModel->MoreBusy(feed)) iModel->More(feed);
        }
    if (what & ESoonHeld)
        {
        const TClRow* r = iList->Row(iHeldRow);
        if (r && r->iKind == ERowItem)
            {
            iPicked = r->iIndex;
            iHeld = ETrue;                  // HostChoose: the menu opens at the finger
            if (OnQueue()) iModel->Command(ECmdQueueMenu, NULL, r->iIndex);
            else iModel->Command(ECmdItemMenu, r->iItem, 0);
            iHeld = EFalse;
            }
        }
    else if (what & ESoonOpen) OpenRowL(iRow);
    if (what & (ESoonTyped | ESoonSearch)) SearchL(what & ESoonSearch);
    if (what & ESoonSetting && iSettings && iSettings->Key() >= 0)
        {
        TInt k = iSettings->Key();
        if (iSettings->Eq()) EqL(k);
        else if (k == ESkInterface) ChangeL();
        else if (k == ESkSignIn) SignInL();
        else iModel->UiAction(EActSetting, k, NULL);
        }
    if (what & ESoonSelect) SelectL();
    if (what & ESoonVideo) VideoL();
    if (what & ESoonFull && iVideo) FullL(!iFull, ETrue);
    }

void CClassicAppUi::OpenRowL(TInt aRow)
    {
    const TClRow* r = iList->Row(aRow);
    if (!r) return;
    CClPage& p = Top();
    switch (r->iKind)
        {
    case ERowHead:
        {
        if (!r->iShelf) break;
        CClPage* n = CClPage::NewLC(EPageList, *r->iShelf->iTitle);
        for (TInt i = 0; i < r->iShelf->iItems.Count(); i++)
            {
            CUiItem* c = iHost.ClassicCloneL(*r->iShelf->iItems[i]);
            CleanupStack::PushL(c);
            n->iOwn.AppendL(c);
            CleanupStack::Pop(c);
            }
        PushL(n);
        break;
        }
    case ERowItem:
        {
        if (OnQueue()) iModel->Command(ECmdJump, NULL, r->iIndex);
        else if (r->iItem->IsTrack())
            {
            iModel->PlayItemsL(*r->iList, r->iIndex, EFalse);
            if (iModel->Current()) NowL(ETrue);
            }
        else if (!iModel->UiAction(EActOpen, 0, r->iItem)) HostOpenL(EPageDetail, r->iItem);
        break;
        }
    case ERowLib:
        if (r->iArg == KLibSignIn) SignInL(); else iModel->UiAction(EActLib, r->iArg, NULL);
        break;
    case ERowWords: WordsL(*r->iText); break;
    case ERowOnline: SearchL(ETrue); break;
    case ERowSimilar:
        {
        const RPointerArray<HBufC>* s = NULL;
        iModel->Strings(EStrSuggest, s);
        CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(4);
        CleanupStack::PushL(o);
        for (TInt i = 0; s && i < s->Count(); i++) o->AppendL(*(*s)[i]);
        TInt k = PickL(_L("Similar searches"), *o);
        if (k >= 0) WordsL((*o)[k]);
        CleanupStack::PopAndDestroy(o);
        break;
        }
    case ERowFound: iModel->UiAction(EActFindLocal, 1, NULL); break;
    case ERowError:
        if (p.iType == EPageSearch) { p.iAsked = EFalse; FillL(); break; }
        p.iAsked = ETrue;
        iModel->Request(p.Feed(), p.iItem, KNullDesC, 0);
        FillL();
        break;
    default: break;
        }
    }

void CClassicAppUi::HandleCommandL(TInt aCmd)
    {
    switch (aCmd)
        {
    case EEikCmdExit: case EAknCmdExit: case EAknSoftkeyExit:
        iHost.ClassicLog(_L("exit requested"));
        iHost.ClassicExiting();
        Exit();
        break;
    case EAknSoftkeyBack: Back(); break;
    case ECmdSort: SortL(); break;
    case ECmdSelect: iPicked = -1; SelectL(); break;
    case ECmdMood: MoodL(); break;
    case ECmdBarSearch: HostOpenL(EPageSearch, NULL); break;
    case ECmdAbout: AboutL(); break;
    case ECmdEq: OpenEqL(); break;
    case ECmdVideo:
    case ECmdBarSong:
        if (iVideo || iModel->AvMode() == 2) { CloseVideo(); break; }
        iFromList = EFalse;
        iModel->UiAction(EActAvMode, 1, NULL);
        if (iModel->AvMode() == 2) HostToast(_L("Looking for the video..."));
        break;
    case ECmdBarFull: Soon(ESoonFull); break;
    case ECmdOffline: iModel->UiAction(EActOffline, 0, NULL); break;
    case ECmdSleep: iModel->UiAction(EActSetting, KSetSleep, NULL); break;
    case ECmdSettings: HostOpenL(EPageSettings, NULL); break;
    case ECmdSong: iModel->Command(ECmdPlayerMenu, iModel->Current(), 0); break;
    case ECmdBarNow: NowL(ETrue); break;
    case ECmdBarShuffle: iModel->Command(ECmdShuffle, NULL, 0); break;
    case ECmdBarRepeat: iModel->Command(ECmdRepeat, NULL, 0); break;
    case ECmdBarLike: iModel->Command(ECmdLike, iModel->Current(), 0); Soon(ESoonFrame); break;
    case ECmdBarShuffleAll:
        {
        const RPointerArray<CUiItem>* t = iList->Tracks();
        if (!t) break;
        iModel->PlayItemsL(*t, 0, ETrue);
        if (iModel->Current()) NowL(ETrue);
        break;
        }
    case ECmdBarDownload:
        {
        const RPointerArray<CUiItem>* t = iList->Tracks();
        if (t) iModel->Bulk(EBulkDownload, *t);
        break;
        }
    default: break;
        }
    }

void CClassicAppUi::MenuL(CEikMenuPane& aPane)
    {
    TBool settings = OnSettings();
    aPane.SetItemTextL(ECmdOffline, iModel->Setting(ESetOfflineMode) ? _L("Go online") : _L("Go offline"));
    aPane.SetItemDimmed(ECmdOffline, settings || iNowOpen);
    aPane.SetItemDimmed(ECmdSleep, settings);
    aPane.SetItemDimmed(ECmdSong, !iNowOpen || !iModel->Current());
    aPane.SetItemDimmed(ECmdSettings, settings);
    aPane.SetItemDimmed(ECmdEq, settings);
    TInt av = iNowOpen ? iModel->AvMode() : -1;
    aPane.SetItemDimmed(ECmdVideo, av < 0);
    aPane.SetItemTextL(ECmdVideo, av == 1 ? (iFromList ? _L("Close video") : _L("Back to the song")) : (av == 2 ? _L("Stop looking for the video") : _L("Show video")));
    const RPointerArray<HBufC>* moods = NULL;
    iModel->Strings(EStrChips, moods);
    aPane.SetItemDimmed(ECmdSort, settings || iNowOpen || !iList->Sortable());
    aPane.SetItemDimmed(ECmdSelect, !HostSelect(NULL, EFalse));
    aPane.SetItemDimmed(ECmdMood, iNowOpen || Top().iType != EPageHome || !moods || !moods->Count());
    }

void CClassicAppUi::AboutL()
    {
    TBuf<120> t;
    t.Copy(_L8("RetroYTM " RYTMN_VERSION "\nMade by Manoj Anasuri\ngithub.com/RetroSym/RetroYTM"));
    CAknQueryDialog* d = CAknQueryDialog::NewL();
    d->ExecuteLD(R_CL_CONFIRM, t);
    }

// ------------------------------------------------------------------ search, sort, select
void CClassicAppUi::SearchL(TBool aOnline)
    {
    CClPage& p = Top();
    if (iNowOpen || p.iType != EPageSearch) return;
    TBuf<100> t;
    iList->FindText(t);
    t.TrimLeft();
    if (iModel->Setting(ESetOfflineMode) || !t.Length()) aOnline = EFalse;
    TBool same = p.iQuery && *p.iQuery == t;
    if (same && (p.iOnline || !aOnline)) return;
    iList->Drop();
    p.SetTextL(p.iQuery, t);
    p.iOnline = aOnline;
    p.iAsked = EFalse;
    p.iTop = 0;
    FillL();
    }

void CClassicAppUi::WordsL(const TDesC& aText)
    {
    TBuf<100> t(aText.Left(100));           // aText is a row of the list that is filled again
    iList->SetFindTextL(t);
    SearchL(ETrue);
    }

TInt CClassicAppUi::ChoiceL(const TDesC& aTitle, const MDesCArray& aOptions, TInt aNow)
    {
    TInt at = aNow;
    CAknRadioButtonSettingPage* page = new (ELeave) CAknRadioButtonSettingPage(&aTitle, EAknSettingPageNoOrdinalDisplayed, EAknSetListBox, R_CL_RADIO_LIST,
                                                                             R_CL_RADIO_PAGE, at, &aOptions);
    return page->ExecuteLD(CAknSettingPage::EUpdateWhenChanged) ? at : -1;
    }

TInt CClassicAppUi::PickL(const TDesC& aTitle, const MDesCArray& aOptions)
    {
    TInt at = -1;
    CAknListQueryDialog* d = new (ELeave) CAknListQueryDialog(&at);
    d->PrepareLC(R_CL_LIST_QUERY);
    d->SetItemTextArray(const_cast<MDesCArray*>(&aOptions));
    d->SetOwnershipType(ELbmDoesNotOwnItemArray);
    if (d->QueryHeading()) d->QueryHeading()->SetTextL(aTitle);
    return d->RunLD() ? at : -1;
    }

void CClassicAppUi::SortL()
    {
    TInt key = ClSortKey(Top());
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(ESortCount);
    CleanupStack::PushL(o);
    o->AppendL(key == ESetSortLiked ? _L("Recently liked") : _L("Default"));
    o->AppendL(_L("Oldest"));
    o->AppendL(_L("Title"));
    o->AppendL(_L("Artist"));
    o->AppendL(_L("Album"));
    o->AppendL(_L("Time"));
    o->AppendL(_L("Quality"));
    TInt now = iModel->Setting(key), k = ChoiceL(_L("Sort by"), *o, Max(0, Min(now, ESortCount - 1)));
    CleanupStack::PopAndDestroy(o);
    if (k < 0 || k == now) return;
    iModel->SetSetting(key, k);
    Listed().iTop = 0;
    FillL();
    }

void CClassicAppUi::MoodL()
    {
    const RPointerArray<HBufC>* s = NULL;
    TInt now = iModel->Strings(EStrChips, s);
    if (!s || !s->Count()) return;
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(8);
    CleanupStack::PushL(o);
    o->AppendL(_L("All"));
    for (TInt i = 0; i < s->Count(); i++) o->AppendL(*(*s)[i]);
    TInt k = ChoiceL(_L("Moods"), *o, now + 1);
    CleanupStack::PopAndDestroy(o);
    if (k < 0 || k == now + 1) return;
    Top().iTop = 0;
    iModel->UiAction(EActChip, k ? k - 1 : now, NULL);         // the one that is on, again: off
    }

static void DestroyItems(TAny* aItems) { static_cast<RPointerArray<CUiItem>*>(aItems)->ResetAndDestroy(); }

// many songs at once: a list with check boxes, then what to do with them
void CClassicAppUi::SelectL()
    {
    TInt first = iPicked;
    iPicked = -1;
    const RPointerArray<CUiItem>* t = iList->Tracks();
    if (!t) return;
    // copies: the page may be filled again while the list is open
    RPointerArray<CUiItem> all;
    CleanupStack::PushL(TCleanupItem(DestroyItems, &all));
    CSelectionItemList* rows = new (ELeave) CSelectionItemList(16);
    CleanupStack::PushL(rows);
    for (TInt i = -1; i < t->Count(); i++)
        {
        TBuf<100> name(_L("All songs"));
        if (i >= 0)
            {
            if (!(*t)[i]->IsTrack()) continue;
            CUiItem* c = iHost.ClassicCloneL(*(*t)[i]);
            CleanupStack::PushL(c);
            all.AppendL(c);
            CleanupStack::Pop(c);
            name.Copy(c->iTitle->Left(100));
            }
        CSelectableItem* s = new (ELeave) CSelectableItem(name, i >= 0 && i == first);
        CleanupStack::PushL(s);
        s->ConstructL();
        rows->AppendL(s);
        CleanupStack::Pop(s);
        }
    TPtrC title(_L("Select songs"));
    CAknCheckBoxSettingPage* page = new (ELeave) CAknCheckBoxSettingPage(&title, EAknSettingPageNoOrdinalDisplayed, EAknSetListBox, R_CL_CHECK_LIST, R_CL_CHECK_PAGE, rows);
    TInt ok = page->ExecuteLD(CAknSettingPage::EUpdateWhenChanged);
    RPointerArray<CUiItem> some;            // not owned
    CleanupClosePushL(some);
    TBool every = rows->Count() && (*rows)[0]->SelectionStatus();
    for (TInt i = 1; ok && i < rows->Count(); i++) if (every || (*rows)[i]->SelectionStatus()) some.AppendL(all[i - 1]);
    if (some.Count())
        {
        // files on the phone go to no playlist and need no download
        TBool online = EFalse;
        if (!iModel->Setting(ESetOfflineMode))
            for (TInt i = 0; i < some.Count(); i++) if (some[i]->iId->Left(4) != _L8("loc:")) online = ETrue;
        CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(3);
        CleanupStack::PushL(o);
        o->AppendL(_L("Add to queue"));
        if (online) { o->AppendL(_L("Add to playlist")); o->AppendL(_L("Download")); }
        TBuf<40> n;
        n.Format(some.Count() == 1 ? _L("%d song") : _L("%d songs"), some.Count());
        TInt k = PickL(n, *o);
        CleanupStack::PopAndDestroy(o);
        if (k >= 0) iModel->Bulk(k == 0 ? EBulkQueue : (k == 1 ? EBulkPlaylist : EBulkDownload), some);
        }
    CleanupStack::PopAndDestroy(&some);
    rows->ResetAndDestroy();
    CleanupStack::PopAndDestroy(2);         // rows, all
    }

TBool CClassicAppUi::HostSelect(const CUiItem*, TBool aDo)
    {
    if (iNowOpen || !iStack.Count() || OnSettings() || !iList->Tracks()) return EFalse;     // Home: many lists
    if (aDo) Soon(ESoonSelect);             // after the menu it was picked from
    return ETrue;
    }

void CClassicAppUi::ChangeL()
    {
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(2);
    CleanupStack::PushL(o);
    o->AppendL(_L("Modern"));
    o->AppendL(_L("Symbian Classic"));
    TInt was = iHost.ClassicStyle(), at = ChoiceL(_L("Interface"), *o, was == yt::StyleModern ? 0 : 1);
    CleanupStack::PopAndDestroy(o);
    TInt style = at == 0 ? yt::StyleModern : yt::StyleClassic;
    if (at < 0 || style == was) return;
    if (style == yt::StyleModern)
        {
        CAknQueryDialog* d = CAknQueryDialog::NewL();
        if (!d->ExecuteLD(R_CL_CONFIRM, _L("Change the interface to Modern? It changes the next time you start RetroYTM. Music, downloads and sign-in stay."))) return;
        }
    TInt err = iHost.ClassicSetStyle(style);
    if (err != KErrNone)
        {
        CAknErrorNote* n = new (ELeave) CAknErrorNote(ETrue);
        n->ExecuteLD(_L("Could not save the setting"));
        }
    if (iSettings) iSettings->FillL();
    }

// ------------------------------------------------------------------ equaliser, sign-in
void CClassicAppUi::OpenEqL()
    {
    if (Top().iType == KPageEq) { NowL(EFalse); return; }
    PushL(CClPage::NewLC(KPageEq, _L("Equaliser")));
    }

void CClassicAppUi::EqL(TInt aKey)
    {
    TUiEq q;
    if (!iModel->Eq(q)) return;
    TInt has = q.iHas < 0 ? 15 : q.iHas;
    if ((aKey == CSettingsPage::EEqBass && !(has & EUiEqBass)) || (aKey == CSettingsPage::EEqLoud && !(has & EUiEqLoud)) ||
        (aKey == CSettingsPage::EEqWide && !(has & EUiEqWide))) return;
    switch (aKey)
        {
    case CSettingsPage::EEqOn: iModel->SetEq(EEqSetOn, 0, !q.iOn); break;
    case CSettingsPage::EEqBass: iModel->SetEq(EEqSetBass, 0, !q.iBass); break;
    case CSettingsPage::EEqLoud: iModel->SetEq(EEqSetLoud, 0, !q.iLoud); break;
    case CSettingsPage::EEqReset: iModel->SetEq(EEqSetReset, 0, 0); break;
    case CSettingsPage::EEqPreset:
        {
        const RPointerArray<HBufC>* s = NULL;
        TInt now = iModel->Strings(EStrEqPresets, s);
        if (!s) break;
        CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(12);
        CleanupStack::PushL(o);
        for (TInt i = 0; i < s->Count(); i++) o->AppendL(*(*s)[i]);
        TInt k = ChoiceL(_L("Preset"), *o, Max(0, now));
        CleanupStack::PopAndDestroy(o);
        if (k >= 0 && k != now) iModel->SetEq(EEqSetPreset, 0, k);
        break;
        }
    default:
        {
        TInt band = aKey == CSettingsPage::EEqWide ? -1 : aKey - CSettingsPage::EEqBand;
        TInt v = band < 0 ? q.iWide : ClDb(q.iLevel[band]);
        TBuf<24> t(_L("Wide stereo"));
        if (band >= 0) t.Format(_L("%d Hz"), q.iHz[band]);
        CSoundPage* p = band < 0 ? new (ELeave) CSoundPage(*iModel, t, band, v, 0, 100)
                                 : new (ELeave) CSoundPage(*iModel, t, band, v, q.iMinMb / 100, q.iMaxMb / 100);
        if (!p->ExecuteLD(CAknSettingPage::EUpdateWhenChanged))
            {
            // cancelled: all as it was, a preset too
            if (band < 0) iModel->SetEq(EEqSetWide, 1, q.iWide);
            else iModel->SetEq(EEqSetBand, band, q.iLevel[band]);
            TUiEq n;
            if (iModel->Eq(n) && n.iPreset != q.iPreset) iModel->SetEq(EEqSetPreset, 0, q.iPreset);
            if (!q.iOn) iModel->SetEq(EEqSetOn, 0, EFalse);
            }
        iModel->SetEq(EEqCommit, 0, 0);
        break;
        }
        }
    if (iSettings) iSettings->FillL();
    }

void CClassicAppUi::SignInL()
    {
    CAknQueryDialog* d = CAknQueryDialog::NewL();
    if (d->ExecuteLD(R_CL_CONFIRM, _L("Sign in to YouTube Music: put cookie.txt from your computer's browser in E:\\Data\\RetroYTM on this phone, then select OK.")))
        iModel->UiAction(EActSetting, ESkSignIn, NULL);
    }

// ------------------------------------------------------------------ video
// The picture is a window of its own (CVideoScreen) that lies where the cover was. Leaving it goes
// back to the song; there is no small video over the other pages.
void CClassicAppUi::CloseVideo()
    {
    iModel->UiAction(EActAvMode, iFromList ? 4 : 0, NULL);
    // offline with only the video on the phone, the model does not go back to the song
    if (iModel->VideoBar()) iModel->UiAction(EActAvMode, 4, NULL);
    }

void CClassicAppUi::VideoL()
    {
    TBool on = iModel->VideoBar();
    if (on == iVideo) return;
    iVideo = on;
    if (!on)
        {
        FullL(EFalse, EFalse);
        if (iFromList) { iFromList = EFalse; NowL(EFalse); }
        ShowL();
        return;
        }
    if (iNowOpen && iNowTab != ENowSong)
        {
        iNowTab = ENowSong;
        static_cast<CAknTabGroup*>(iNowDeco->DecoratedControl())->SetActiveTabById(ENowSong);
        }
    if (!iNowOpen) NowL(ETrue);
    else ShowL();
    TSize s = iCoeEnv->ScreenDevice()->SizeInPixels();
    iWantFull = s.iWidth > s.iHeight;           // when its picture is there: until then the page says what it waits for
    }

void CClassicAppUi::PlaceVideo()
    {
    if (!iModel || !iModel->VideoBar()) return;
    TRect r;
    if (iFull) r = TRect(iCoeEnv->ScreenDevice()->SizeInPixels());
    else if (iNow && iNow->IsVisible()) r = iNow->VideoRect();
    iModel->PlaceVideoBar(r);
    // the picture goes just under the window in front, which must not be the page
    if (iNow && iNow->DrawableWindow()->OrdinalPosition() == 0) iNow->DrawableWindow()->SetOrdinalPosition(1);
    }

// aTurn: and sideways, if the phone is upright
void CClassicAppUi::FullL(TBool aOn, TBool aTurn)
    {
    iWantFull = EFalse;
    if (aOn == iFull || (aOn && !iVideo)) return;
    iFull = aOn;
    StatusPane()->MakeVisible(!aOn);
    iView->ShowKeys(!aOn);
    if (iBar) iBar->SetToolbarVisibility(!aOn);
    TSize s = iCoeEnv->ScreenDevice()->SizeInPixels();
    if (aOn && aTurn && s.iWidth < s.iHeight)
        {
        iTurned = ETrue;
        SetOrientationL(EAppUiOrientationLandscape);
        }
    else if (!aOn && iTurned)
        {
        iTurned = EFalse;
        TInt r = iModel->Setting(ESetRotation);
        SetOrientationL(r == 1 ? EAppUiOrientationPortrait : (r == 2 ? EAppUiOrientationLandscape : EAppUiOrientationAutomatic));
        }
    delete iFullBar;
    iFullBar = NULL;
    if (!aOn) { iBarHas = 0; FrameL(); }
    ResizeL();
    if (!aOn) return;
    iFullBar = new (ELeave) CFullBar(*iModel, *this);
    TRAPD(err, iFullBar->ConstructL(this));
    if (err != KErrNone) { delete iFullBar; iFullBar = NULL; User::Leave(err); }
    PlaceVideo();                           // under the bar's window
    }

// ------------------------------------------------------------------ the model
void CClassicAppUi::ModelChanged(TInt aWhat, TInt aFeed)
    {
    if (!iList) return;
    CClPage& p = Top();
    if (aWhat & EChgFeed && p.Feed() >= 0 && (aFeed == p.Feed() || aFeed < 0))
        {
        // the rows point into the feed that was replaced: made again now, also under Now playing
        if (iReady && !iFilling) Keep();
        if (iReady) { TRAP_IGNORE(FillL()); }
        else iList->Drop();
        Soon(ESoonFrame);
        }
    if (aWhat & EChgLibrary && iReady)
        {
        if (p.iType == EPageLibrary && !OnQueue()) { TRAP_IGNORE(RefillL()); }
        else iList->Redraw();                   // the marks of downloads
        if (iSettings) { TRAP_IGNORE(iSettings->FillL()); }
        }
    if (aWhat & EChgEq && iSettings && iSettings->Eq()) { TRAP_IGNORE(iSettings->FillL()); }
    if (aWhat & EChgPlayer && iModel && iVideo != iModel->VideoBar()) Soon(ESoonVideo);
    if (iWantFull && iVideo && iModel->PlayState() == EUiPlaying) { iWantFull = EFalse; if (!iFull) Soon(ESoonFull); }
    if (aWhat & EChgQueue && OnQueue()) { TRAP_IGNORE(RefillL()); }
    if (aWhat & EChgPlayer) iList->SetPlaying(iModel->Current());
    if (iNow && iNowOpen)
        {
        if (OnQueue()) ;
        else if (iNowTab == ENowLyrics)
            {
            if (aWhat & EChgLyrics) { TRAP_IGNORE(iLyrics->FillL(*iModel)); }
            else if (aWhat & (EChgPosition | EChgPlayer)) iLyrics->Position(*iModel);
            }
        else if (aWhat & EChgPlayer) { TRAP_IGNORE(iNow->SongL(*iModel)); }
        else if (aWhat & EChgPosition) { TRAP_IGNORE(iNow->PositionL(*iModel)); }
        if (aWhat & (EChgPlayer | EChgQueue)) Soon(ESoonFrame);
        }
    if (iFullBar && aWhat & (EChgPosition | EChgPlayer)) { TRAP_IGNORE(iFullBar->PositionL()); }
    if (aWhat & EChgVolume && iReady)
        {
        iVolume = iModel->VolumePermille() / 10;
        TRAPD(err, VolumeL());
        if (err != KErrNone)
            {
            TBuf<40> t;
            t.Format(_L("classic: volume failed %d"), err);
            iHost.ClassicLog(t);
            }
        }
    }

// one popup whose text follows the keys: small messages would queue, one for every press
void CClassicAppUi::VolumeL()
    {
    if (!iVolPop)
        {
        iVolPop = CAknInfoPopupNoteController::NewL();
        iVolPop->SetTimeDelayBeforeShow(0);
        iVolPop->SetTimePopupInView(1500);
        }
    TBuf<24> t;
    t.Format(_L("Volume %d%%"), iVolume);
    iVolPop->SetTextL(t);
    iVolPop->SetPositionAndAlignment(TPoint(iCoeEnv->ScreenDevice()->SizeInPixels().iWidth / 2, ClientRect().iTl.iY), EHCenterVTop);
    iVolPop->ShowInfoPopupNote();
    }

// The phone keeps the last touch keyboard for all apps, and its sideways one turns an upright screen. This
// is the setting behind the keyboard's own "Edit in portrait mode".
void CClassicAppUi::KeyboardUprightL()
    {
    const TUid KFep = { 0x101F876D };
    const TUint32 KLast = 0x13, KLastUpright = 0x26;    // read off a Nokia 808
    const TInt KSideways = 4, KKeypad = 1, KUprightQwerty = 0x80;
    TSize s = iCoeEnv->ScreenDevice()->SizeInPixels();
    if (s.iWidth >= s.iHeight || iKeysOpen) return;
    CRepository* r = CRepository::NewLC(KFep);
    TInt last = 0, upright = 0;
    if (r->Get(KLast, last) == KErrNone && last == KSideways)
        {
        if (r->Get(KLastUpright, upright) != KErrNone || (upright != KKeypad && upright != KUprightQwerty)) upright = KUprightQwerty;
        TInt err = r->Set(KLast, upright);
        TBuf<60> t;
        t.Format(_L("classic: keyboard %d -> %d (%d)"), last, upright, err);
        iHost.ClassicLog(t);
        // the input module of this app has its own copy: it reads the setting when it is loaded
        TUid fep = iCoeEnv->FepUid();
        if (err == KErrNone && fep != KNullUid) { iCoeEnv->InstallFepL(KNullUid); iCoeEnv->InstallFepL(fep); }
        }
    CleanupStack::PopAndDestroy(r);
    }

void CClassicAppUi::ThumbReady(const TDesC8& aUrl)
    {
    if (iList) iList->CoverReady(aUrl);
    if (iNow) iNow->CoverReady(aUrl);
    }

void CClassicAppUi::HostToast(const TDesC& aText)
    {
    TRAPD(err, CAknDiscreetPopup::ShowLocalPopupL(KNullDesC, aText, NULL, KAknsIIDNone, KNullDesC, 0, 0, 0, 0, NULL));
    if (err == KErrNone) return;
    TBuf<40> t;
    t.Format(_L("classic: message failed %d"), err);
    iHost.ClassicLog(t);
    }

void CClassicAppUi::HostListL(const TDesC& aTitle, const TDesC& aEmpty, RPointerArray<CUiItem>& aItems, TInt aKey, TBool aReplace)
    {
    CleanupStack::PushL(TCleanupItem(DestroyItems, &aItems));       // what is left in it at the end
    CClPage* p = NULL;
    if (aReplace)
        {
        // the page on top, or the start page of offline mode under any page
        if (aKey && Top().iType == EPageList && Top().iKey == aKey) p = &Top();
        else if (aKey && iOnlineHome && iRoot[0]->iKey == aKey) p = iRoot[0];
        if (!p) { CleanupStack::PopAndDestroy(); return; }
        if (p == &Top()) { if (iReady) Keep(); iList->Drop(); }
        p->iOwn.ResetAndDestroy();
        if (aTitle.Length()) p->SetTextL(p->iTitle, aTitle);
        }
    else
        {
        p = CClPage::NewLC(EPageList, aTitle);
        p->iKey = aKey;
        }
    if (aEmpty.Length()) p->SetTextL(p->iEmpty, aEmpty);
    p->iOwn.ReserveL(aItems.Count());
    for (TInt i = 0; i < aItems.Count(); i++) p->iOwn.AppendL(aItems[i]);
    aItems.Reset();
    if (!aReplace) PushL(p);
    else if (p == &Top()) { FillL(); if (iReady) FrameL(); }
    CleanupStack::PopAndDestroy();
    }

void CClassicAppUi::HostOpenL(TInt aPageType, const CUiItem* aItem)
    {
    if (aPageType == EPageExplore && !iOnlineHome)
        {
        while (iStack.Count()) Back();
        NowL(EFalse);
        TabL(EPageExplore);
        return;
        }
    if (aPageType == EPageSettings && Top().iType == EPageSettings) { NowL(EFalse); return; }
    if (aPageType != EPageSettings && aPageType != EPageSearch && (aPageType != EPageDetail || !aItem)) return;
    if (aPageType == EPageSearch) aItem = NULL;
    CClPage* p = CClPage::NewLC(aPageType, aItem ? TPtrC(*aItem->iTitle) : (aPageType == EPageSearch ? TPtrC(_L("Search")) : TPtrC(_L("Settings"))));
    if (aItem) p->iItem = iHost.ClassicCloneL(*aItem);
    PushL(p);
    if (aPageType == EPageSearch) iList->SetFindTextL(KNullDesC);
    }

void CClassicAppUi::HostOfflineRoot(TBool aOn, TInt aKey, const TDesC& aTitle)
    {
    if (aOn == (iOnlineHome != NULL)) return;
    iList->Drop();
    if (aOn)
        {
        CClPage* p = NULL;
        TRAPD(err, p = CClPage::NewLC(EPageList, aTitle); CleanupStack::Pop(p);
                   p->SetTextL(p->iEmpty, _L("Looking for music on this phone...")));
        if (err != KErrNone) { delete p; return; }
        p->iKey = aKey;
        iOnlineHome = iRoot[0];
        iRoot[0] = p;
        }
    else
        {
        delete iRoot[0];
        iRoot[0] = iOnlineHome;
        iOnlineHome = NULL;
        }
    iTab = 0;
    iTabs->SetActiveTabById(0);
    TRAP_IGNORE(ShowL());
    }

TInt CClassicAppUi::HostChoose(const TDesC& aTitle, const MDesCArray& aOptions)
    {
    // the choices of a setting: its own setting page, when what is set now can be found in them
    const CUiRow* row = OnSettings() && iSettings ? iSettings->Current() : NULL;
    if (row && row->iSub && row->iTitle->CompareF(aTitle) == 0)
        {
        TInt now = -1, best = 0;
        for (TInt i = 0; i < aOptions.MdcaCount(); i++)
            {
            TPtrC o(aOptions.MdcaPoint(i));
            TInt n = o.Left(4) == _L("Auto") ? 4 : o.Length();
            if (n > best && n <= row->iSub->Length() && row->iSub->Left(n) == o.Left(n)) { now = i; best = n; }
            }
        TInt k = KErrNotSupported;
        if (now >= 0) { TRAPD(err, k = ChoiceL(aTitle, aOptions, now)); if (err != KErrNone) k = KErrNotSupported; }
        if (k != KErrNotSupported) return k;
        }
    if (!iHeld || iMenu->Open()) return KErrNotSupported;       // the model's own Avkon list dialog
    iHeld = EFalse;
    TInt pick = KErrNotSupported;
    TRAPD(err, pick = iMenu->RunL(aOptions, iHeldAt));
    return err == KErrNone ? pick : KErrNotSupported;
    }

void CClassicAppUi::HostMinimize()
    {
    TApaTask t(iEikonEnv->WsSession());
    t.SetWgId(iEikonEnv->RootWin().Identifier());
    t.SendToBackground();
    }

void CClassicAppUi::HostExit()
    {
    // by a message to itself, as the task list does it: the exit is a leave, and the callers trap those
    TApaTask t(iEikonEnv->WsSession());
    t.SetWgId(iEikonEnv->RootWin().Identifier());
    t.EndTask();
    }

// ------------------------------------------------------------------ framework
void CClassicAppUi::ViewOnL(CAknToolbar* aBar)
    {
    iBar = aBar;
    iBarHas = 0;
    if (iBar) iBar->SetToolbarObserver(this);
    if (!iReady) return;
    FrameL();                           // shows the bar, which takes its place from the page
    ResizeL();
    }

void CClassicAppUi::ResizeL()
    {
    CCoeControl* c[4] = { iList, iNow, iSettings, iLyrics };
    for (TInt i = 0; i < 4; i++) if (c[i])
        {
        c[i]->SetRect(PageRect());
        if (c[i]->IsVisible()) c[i]->DrawDeferred();        // the panes that came or went leave their traces
        }
    if (iFullBar) iFullBar->Place();
    PlaceVideo();
    }

TKeyResponse CClassicAppUi::HandleKeyEventL(const TKeyEvent& aKey, TEventCode aType)
    {
    if (aType == EEventKey && iReady && (aKey.iCode == EKeyLeftArrow || aKey.iCode == EKeyRightArrow))
        {
        if (iNowOpen && iNowTab != ENowSong) return static_cast<CAknTabGroup*>(iNowDeco->DecoratedControl())->OfferKeyEventL(aKey, aType);
        if (!iNowOpen && !iStack.Count() && !iOnlineHome) return iTabs->OfferKeyEventL(aKey, aType);
        }
    return EKeyWasNotConsumed;
    }

void CClassicAppUi::HandleResourceChangeL(TInt aType)
    {
    CAknViewAppUi::HandleResourceChangeL(aType);
    CCoeControl* c[4] = { iList, iNow, iSettings, iLyrics };
    for (TInt i = 0; i < 4; i++) if (c[i]) c[i]->HandleResourceChange(aType);
    if (iFullBar) iFullBar->HandleResourceChange(aType);
    if (aType == KEikDynamicLayoutVariantSwitch)
        {
        ResizeL();
        if (!iNowOpen && iReady && Top().iType == EPageSearch) { TRAP_IGNORE(KeyboardUprightL()); }
        // the phone was turned: sideways the video takes the whole screen, as in the phone's own player
        TSize s = iCoeEnv->ScreenDevice()->SizeInPixels();
        if (iVideo && !iTurned && iFull != (s.iWidth > s.iHeight)) FullL(!iFull, EFalse);
        }
    if (aType == KAknsMessageSkinChange && iReady) { iBarHas = 0; FrameL(); }
    if (aType == KClSplitInputEnabled || aType == KClSplitInputDisabled) iKeysOpen = aType == KClSplitInputEnabled;
    if (aType == KClSplitInputDisabled && iReady) Soon(ESoonSearch);       // the keyboard closed: now YouTube Music
    }

void CClassicAppUi::HandleForegroundEventL(TBool aFg)
    {
    CAknViewAppUi::HandleForegroundEventL(aFg);
    if (iModel) iHost.ClassicForeground(aFg);
    }

IMPORT_C CEikAppUi* ClassicUiNewL(MClassicHost& aHost);
EXPORT_C CEikAppUi* ClassicUiNewL(MClassicHost& aHost) { return new (ELeave) CClassicAppUi(aHost); }
