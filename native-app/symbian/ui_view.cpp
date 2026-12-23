// ui_view: see ui_view.h
#include <coemain.h>
#include <eikenv.h>
#include <eikappui.h>
#include <eikon.hrh>
#include <e32keys.h>
#include <apgtask.h>
#include <aknquerydialog.h>
#include <badesca.h>
#include <hal.h>
#include <retroytmn.rsg>
#include "ui_view.h"
#include "ui_page.h"
#include "ui_player.h"
#include "ui_eq.h"
#include "ui_text.h"
#include "ui_log.h"
#include "app.hrh"
#include "../core/kfocus.h"

const TInt KFramePeriodUs = 16667;     // 60 Hz
_LIT(KSelAll, "Select all");
_LIT(KSelNone, "Select none");
const TInt KStatPeriodUs = 2000000;    // frame stats every 2 s while animating

// ------------------------------------------------------------------ life
CUiView* CUiView::NewL(MUiModel& aModel, MUiThumbSource* aThumbSource, RFs& aFs)
    {
    CUiView* self = new (ELeave) CUiView(aModel, aFs);
    CleanupStack::PushL(self);
    self->ConstructL(aThumbSource);
    CleanupStack::Pop(self);
    return self;
    }

CUiView::CUiView(MUiModel& aModel, RFs& aFs) : iModel(aModel), iFs(aFs)
    {
    iThumbFetch = ETrue;
    }

void CUiView::ConstructL(MUiThumbSource* aThumbSource)
    {
    CreateWindowL();
    CWsScreenDevice* sd = CCoeEnv::Static()->ScreenDevice();
    iSize = sd->SizeInPixels();
    iWin = iSize;
    KeypadInit();                // keypad phones: the softkey bar takes the bottom of the screen
    // every buffer is 32-bit whatever the screen is: smooth (anti-aliased)
    // shapes, text and artwork need it, and the window server converts on the
    // one blit to the screen
    iMode = KUiMode;
    SetUnit();
    UiLog(_L("view: screen %dx%d, display mode %d, buffers mode %d, unit %d"), iSize.iWidth, iSize.iHeight,
          sd->DisplayMode(), iMode, iUnit);
    EnableDragEvents();
    Window().SetPointerGrab(ETrue);
    UiLog(_L("boot: view buffers"));
    iFontCanvas = CUiCanvas::NewL(TSize(4, 4), iMode);
    iFonts = CUiFonts::NewL(iFontCanvas->Device());
    CreateBuffersL();
    UiLog(_L("boot: view thumbs"));
    iThumbs = CUiThumbs::NewL(iFs, *this, iMode);
    iThumbs->SetSource(aThumbSource);
    iTimer = CUiFrameTimer::NewL(*this, KFramePeriodUs);
    iIdle = CIdle::NewL(CActive::EPriorityIdle);
    iToastTimer = CPeriodic::NewL(CActive::EPriorityStandard);
    UiLog(_L("boot: view pages"));
    iRoots[ETabHome] = CUiPage::NewL(*this, EPageHome);
    iRoots[ETabExplore] = CUiPage::NewL(*this, EPageExplore);
    iRoots[ETabLibrary] = CUiPage::NewL(*this, EPageLibrary);
    iPlayer = CUiPlayer::NewL(*this);
    iEq = CUiEq::NewL(*this, *iPlayer);
    UiLog(_L("boot: view hook model"));
    iModel.SetObserver(this);
    iModel.SetHost(this);
    SetExtentToWholeScreen();
    ActivateL();
    iTopDirty = iBottomDirty = ETrue;
    UiLog(_L("boot: view home page activated"));
    iRoots[ETabHome]->Activated();
    Redraw();
    UiLog(_L("boot: view ready"));
    }

void CUiView::SetUnit()
    {
    iUnit = Min(iSize.iWidth, iSize.iHeight);
    if (iUnit <= 0) iUnit = 360;
    gUiUnitBase = iUnit;
    }

void CUiView::CreateBuffersL()
    {
    delete iBack; iBack = NULL;
    delete iTop; iTop = NULL;
    delete iBottom; iBottom = NULL;
    delete iVeilWhite; iVeilWhite = NULL;
    delete iVeilMask; iVeilMask = NULL;
    delete iDimBlack; iDimBlack = NULL;
    delete iDimMask; iDimMask = NULL;
    iBack = CUiCanvas::NewL(iWin, iMode, ETrue);       // the window: the softkey bar is under iSize
    iBack->Gc().SetBrushColor(UiRgb(KUiBg));      // the window may show it before the first frame
    iBack->Gc().Clear();
    iTop = CUiCanvas::NewL(TSize(iSize.iWidth, U(56)), iMode);
    iBottom = CUiCanvas::NewL(TSize(iSize.iWidth, U(52) + U(56)), iMode);
    TSize vs(iSize.iWidth, U(240));
    iVeilWhite = CUiCanvas::NewL(vs, iMode);
    iVeilWhite->Gc().SetBrushColor(KRgbWhite);
    iVeilWhite->Gc().Clear();
    iVeilMask = CUiCanvas::NewL(vs, EGray256);
    iVeilMask->Gc().SetBrushColor(TRgb::Gray256(0x40));
    iVeilMask->Gc().Clear();
    iDimBlack = CUiCanvas::NewL(vs, iMode);
    iDimBlack->Gc().SetBrushColor(KRgbBlack);
    iDimBlack->Gc().Clear();
    iDimMask = CUiCanvas::NewL(vs, EGray256);
    iDimMask->Gc().SetBrushColor(TRgb::Gray256(0xA0));
    iDimMask->Gc().Clear();
    iSheetBase = EFalse;         // new back buffer: the screen under a sheet is drawn again
    iTopDirty = iBottomDirty = ETrue;
    }

CUiView::~CUiView()
    {
    if (iSheetWait.IsStarted()) iSheetWait.AsyncStop();
    delete iSheetTitle;
    iModel.SetObserver(NULL);
    iModel.SetHost(NULL);
    delete iTimer;
    delete iIdle;
    delete iToastTimer;
    delete iEq;
    delete iPlayer;
    iStack.ResetAndDestroy();
    for (TInt i = 0; i < ETabCount; i++) delete iRoots[i];
    delete iThumbs;
    delete iBack;
    delete iTop;
    delete iBottom;
    delete iVeilWhite;
    delete iVeilMask;
    delete iDimBlack;
    delete iDimMask;
    delete iFonts;          // releases fonts on the font canvas device
    delete iFontCanvas;
    delete iToast;
    iKeyTargets.Close();
    }

// ------------------------------------------------------------------ screens
CUiPage* CUiView::TopPage()
    {
    if (iStack.Count()) return iStack[iStack.Count() - 1];
    return iRoots[iTab];
    }

CUiScreen* CUiView::Active()
    {
    if (iEqMode != EEqClosed) return iEq;
    if (iPlayerOpen) return iPlayer;
    return TopPage();
    }

TBool CUiView::HasMini()
    {
    return iModel.Current() != NULL;
    }

// bottom chrome: portrait = mini player (52) over the tabs (56); landscape = one 56 bar,
// the tabs on the left (this wide) and the mini player beside them
TInt CUiView::TabsW() const
    {
    if (Land() && const_cast<CUiView*>(this)->HasMini()) return Min(U(192), iSize.iWidth / 2);
    return iSize.iWidth;
    }

TRect CUiView::ContentRect() const
    {
    if (Land()) return TRect(0, U(56), iSize.iWidth, iSize.iHeight - U(56));
    TInt tabs = iSize.iHeight - U(56);
    TInt bottom = const_cast<CUiView*>(this)->HasMini() ? tabs - U(52) : tabs;
    return TRect(0, U(56), iSize.iWidth, bottom);
    }

void CUiView::PushL(CUiPage* aPage)
    {
    CleanupStack::PushL(aPage);
    iStack.AppendL(aPage);
    CleanupStack::Pop(aPage);
    CloseEqQuiet();
    if (iPlayerOpen) { iPlayer->Deactivated(); iPlayerOpen = EFalse; }
    CUiPage* under = iStack.Count() > 1 ? iStack[iStack.Count() - 2] : iRoots[iTab];
    under->Deactivated();
    aPage->Activated();
    ChromeChanged();
    }

void CUiView::Back()
    {
    if (iEqMode != EEqClosed)
        {
        OpenEq(iEqMode == EEqFull && iEqFromSheet ? EEqSheet : EEqClosed);
        return;
        }
    if (iPlayerOpen)
        {
        if (iPlayer->Tab() != ENowPlayer) iPlayer->SetTab(ENowPlayer);
        else OpenPlayer(EFalse);
        return;
        }
    if (TopPage()->LeaveSelect()) return;      // Back first leaves select mode
    if (iStack.Count())
        {
        CUiPage* p = iStack[iStack.Count() - 1];
        p->Deactivated();
        iStack.Remove(iStack.Count() - 1);
        delete p;
        TopPage()->Activated();
        ChromeChanged();
        return;
        }
    if (iTab != ETabHome) { SetTab(ETabHome); return; }
    // at the root: to the background, keep playing (pys60 behaviour)
    TApaTask task(CEikonEnv::Static()->WsSession());
    task.SetWgId(CEikonEnv::Static()->RootWin().Identifier());
    task.SendToBackground();
    }

void CUiView::SetTab(TInt aTab)
    {
    if (iPlayerOpen) OpenPlayer(EFalse);
    TopPage()->Deactivated();
    iStack.ResetAndDestroy();
    iTab = aTab;
    iRoots[iTab]->Activated();
    ChromeChanged();
    }

void CUiView::OpenPlayer(TBool aOpen)
    {
    if (aOpen == iPlayerOpen) return;
    if (aOpen)
        {
        TopPage()->Deactivated();
        iPlayerOpen = ETrue;
        iPlayer->Activated();
        }
    else
        {
        CloseEqQuiet();
        iPlayer->Deactivated();
        iPlayerOpen = EFalse;
        TopPage()->Activated();
        }
    ChromeChanged();
    }

// the equaliser opens over the player (the sheet) or as its own screen (full)
void CUiView::OpenEq(TInt aMode)
    {
    if (aMode == iEqMode) return;
    if (aMode != EEqClosed)
        {
        TUiEq e;
        if (!iModel.Eq(e)) return;               // this model has no equaliser
        iEqFromSheet = aMode == EEqFull && iEqMode == EEqSheet;
        if (iEqMode == EEqClosed)
            {
            if (!iPlayerOpen) TopPage()->Deactivated();
            iEq->Activated();
            }
        iEqMode = aMode;
        iEq->SetMode(aMode);
        }
    else
        {
        CloseEqQuiet();
        if (!iPlayerOpen) TopPage()->Activated();
        }
    ChromeChanged();
    }

void CUiView::CloseEqQuiet()
    {
    if (iEqMode == EEqClosed) return;
    iEq->Deactivated();
    iEqMode = EEqClosed;
    iEqFromSheet = EFalse;
    }

void CUiView::Exit()
    {
    TRAP_IGNORE(CEikonEnv::Static()->EikAppUi()->HandleCommandL(EEikCmdExit));
    }

void CUiView::ShowBenchL()
    {
    _LIT(KTitle, "Scroll test");
    TBuf<16> t(KTitle);
    CUiPage* p = CUiPage::NewL(*this, EPageList, NULL, &t);
    CleanupStack::PushL(p);
    static const char* const KArtists[] =
        { "Arijit Singh", "A. R. Rahman", "Shreya Ghoshal", "Anirudh Ravichander", "Sid Sriram",
          "Daft Punk", "Nils Frahm", "Radiohead", "Ilaiyaraaja", "Bombay Jayashri" };
    static const TUint32 KCols[] =
        { 0xE0574A, 0xF0A030, 0xE8D04A, 0x6CC04A, 0x3FB8A8, 0x4A90E0, 0x7A5CE0, 0xC050C0, 0xE05A8A, 0x8A8A8A };
    for (TInt i = 0; i < 60; i++)
        {
        TBuf8<64> title;
        title.Format(_L8("Song title number %d"), i + 1);
        title.Append('\0');
        TBuf8<16> id;
        id.Format(_L8("bench%d"), i);
        id.Append('\0');
        CUiItem* it = CUiItem::NewL(EKindSong, (const char*)id.Ptr(), (const char*)title.Ptr(),
                                    KArtists[i % 10], "Fake album", NULL, NULL, 150 + (i * 37) % 200);
        it->iColor = KCols[(i * 3) % 10];
        CleanupStack::PushL(it);
        p->AdoptItemL(it);
        CleanupStack::Pop(it);
        }
    p->SetSubL(_L("60 rows: fling it. Stats in E:\\retroytmn_log.txt"));
    CleanupStack::Pop(p);
    PushL(p);
    }

// ------------------------------------------------------------------ actions
void CUiView::DoAction(const TUiAction& a)
    {
    HB_STAGE("action");
    // the model does menus, library / settings rows and chips itself
    if (a.iType != EActBack && a.iType != EActTab && iModel.UiAction(a.iType, a.iArg, a.iItem))
        {
        ChromeChanged();
        return;
        }
    switch (a.iType)
        {
    case EActBack: Back(); break;
    case EActTab: SetTab(a.iArg); break;
    case EActSearch:
        {
        CUiPage* p = NULL;
        TRAPD(err, p = CUiPage::NewL(*this, EPageSearch); PushL(p));
        if (err == KErrNone) { TRAP(err, QueryL()); }
        break;
        }
    case EActQuery: { TRAP_IGNORE(QueryL()); break; }
    case EActAppMenu:
        {
        TRAP_IGNORE(PushL(CUiPage::NewL(*this, EPageSettings)));
        break;
        }
    case EActOpen:
        {
        if (!a.iItem) break;
        if (a.iItem->IsTrack())
            {
            TInt err = KErrNone;
            if (a.iList) { TRAP(err, iModel.PlayItemsL(*a.iList, a.iArg, EFalse)); }
            else
                {
                RPointerArray<CUiItem> one;
                err = one.Append(const_cast<CUiItem*>(a.iItem));
                if (err == KErrNone) { TRAP(err, iModel.PlayItemsL(one, 0, EFalse)); }
                one.Close();
                }
            if (err != KErrNone) UiLog(_L("play failed %d"), err);
            }
        else
            {
            TRAPD(err, PushL(CUiPage::NewL(*this, EPageDetail, a.iItem)));
            if (err != KErrNone) UiLog(_L("open failed %d"), err);
            }
        break;
        }
    case EActItemMenu:
        iModel.Command(ECmdItemMenu, a.iItem, 0);
        break;
    case EActToggle: iModel.Command(ECmdToggle, NULL, 0); break;
    case EActNext: iModel.Command(ECmdNext, NULL, 0); break;
    case EActPrev: iModel.Command(ECmdPrev, NULL, 0); break;
    case EActNowOpen: OpenPlayer(ETrue); break;
    case EActNowClose: OpenPlayer(EFalse); break;
    case EActNowTab: iPlayer->SetTab(a.iArg); break;
    case EActLike: iModel.Command(ECmdLike, a.iItem, 0); break;
    case EActDislike: iModel.Command(ECmdDislike, a.iItem, 0); break;
    case EActShuffle: iModel.Command(ECmdShuffle, NULL, 0); break;
    case EActRepeat: iModel.Command(ECmdRepeat, NULL, 0); break;
    case EActVol: iModel.Command(ECmdVolume, NULL, a.iArg); break;
    case EActJump: iModel.Command(ECmdJump, NULL, a.iArg); break;
    case EActQMenu: iModel.Command(ECmdQueueMenu, NULL, a.iArg); break;
    case EActPlayerMenu: iModel.Command(ECmdPlayerMenu, iModel.Current(), 0); break;
    case EActEq: OpenEq(a.iArg); break;
    case EActLib:
        if (a.iArg == ELibSettings) { TRAP_IGNORE(PushL(CUiPage::NewL(*this, EPageSettings))); }
        else if (a.iArg == ELibBench) { TRAP_IGNORE(ShowBenchL()); }
        else Toast(_L("Not wired yet (fake data)"));
        break;
    case EActSetting:
        if (a.iArg == KSetExit) Exit();
        else if (a.iArg == KSetBench) { TRAP_IGNORE(ShowBenchL()); }
        else
            {
            TInt v = iModel.Setting(a.iArg) ? 0 : 1;
            iModel.SetSetting(a.iArg, v);
            if (a.iArg == ESetRomanize)
                {
                UiSetRomanize(v);
                Toast(_L("Applies to newly loaded titles"));
                }
            TopPage()->Rebuild();
            }
        break;
    case EActSelect:
    case EActBulk:
        if (!iPlayerOpen) TopPage()->HandleAction(a);   // the select mode top bar
        break;
    case EActShelfMore:
        {
        if (!a.iShelf) break;
        CUiPage* p = NULL;
        TRAPD(err,
            p = CUiPage::NewL(*this, EPageList, NULL, a.iShelf->iTitle);
            CleanupStack::PushL(p);
            for (TInt i = 0; i < a.iShelf->iItems.Count(); i++)
                {
                CUiItem* c = a.iShelf->iItems[i]->CloneL();
                CleanupStack::PushL(c);
                p->AdoptItemL(c);
                CleanupStack::Pop(c);
                }
            CleanupStack::Pop(p);
            PushL(p));
        if (err != KErrNone) UiLog(_L("shelf open failed %d"), err);
        break;
        }
    default:
        break;
        }
    Redraw();
    }

// ------------------------------------------------------------------ MUiHost
void CUiView::HostToast(const TDesC& aText) { Toast(aText); }

static void DestroyItems(TAny* aItems)
    {
    static_cast<RPointerArray<CUiItem>*>(aItems)->ResetAndDestroy();
    }

void CUiView::HostListL(const TDesC& aTitle, const TDesC& aEmpty, RPointerArray<CUiItem>& aItems,
                        TInt aKey, TBool aReplace)
    {
    CleanupStack::PushL(TCleanupItem(DestroyItems, &aItems));
    CUiPage* top = TopPage();
    if (aReplace)
        {
        if (top->Type() == EPageList && top->Key() == aKey && aKey != 0)
            {
            top->ResetItems();
            while (aItems.Count())
                {
                top->AdoptItemL(aItems[0]);
                aItems.Remove(0);
                }
            top->Rebuild();
            }
        CleanupStack::PopAndDestroy();     // whatever was not adopted
        Redraw();
        return;
        }
    CUiPage* p = CUiPage::NewL(*this, EPageList, NULL, &aTitle);
    CleanupStack::PushL(p);
    p->SetKey(aKey);
    if (aEmpty.Length()) p->SetEmptyL(aEmpty);
    while (aItems.Count())
        {
        p->AdoptItemL(aItems[0]);
        aItems.Remove(0);
        }
    CleanupStack::Pop(p);
    CleanupStack::PopAndDestroy();         // items (empty now)
    PushL(p);
    Redraw();
    }

void CUiView::HostOpenL(TInt aPageType, const CUiItem* aItem)
    {
    if (aPageType == EPageSearch)
        {
        TUiAction a;
        a.iType = EActSearch;
        DoAction(a);
        return;
        }
    CUiPage* p = CUiPage::NewL(*this, aPageType, aItem);
    if (aPageType == EPageSettings)
        {
        CleanupStack::PushL(p);
        TBuf<32> v;
        v.Copy(_L8("RetroYTM " RYTMN_VERSION));
        p->SetSubL(v);
        CleanupStack::Pop(p);
        }
    PushL(p);
    Redraw();
    }

void CUiView::HostRefresh()
    {
    if (!iPlayerOpen) TopPage()->Rebuild();
    ChromeChanged();
    }

void CUiView::HostBack() { Back(); Redraw(); }
void CUiView::HostExit() { Exit(); }
TInt CUiView::HostPageType() { return TopPage()->Type(); }
TInt CUiView::HostPageKey() { return TopPage()->Key(); }

// ------------------------------------------------------------------ menu sheet
// The model's menus (song, queue, player, app, sleep timer, choosers) come up
// as a dark sheet from the bottom instead of the phone's own list pop-up.
static TBool SheetStarts(const TDesC& aText, const TDesC& aWord)
    {
    return aText.Length() >= aWord.Length() && aText.Left(aWord.Length()).Compare(aWord) == 0;
    }

// an icon for the options the app's menus use; EIcNone for the rest
static TInt SheetIcon(const TDesC& aText)
    {
    if (SheetStarts(aText, _L("Play now")) || aText.Compare(_L("Play")) == 0) return EIcPlay;
    if (SheetStarts(aText, _L("Play next"))) return EIcNext;
    if (SheetStarts(aText, _L("Add to queue"))) return EIcQueue;
    if (SheetStarts(aText, _L("Start radio"))) return EIcRadio;
    if (SheetStarts(aText, _L("Remove from Liked"))) return EIcHeartOn;
    if (aText.Compare(_L("Like")) == 0) return EIcHeart;
    if (SheetStarts(aText, _L("Add to playlist"))) return EIcPlus;
    if (aText.Compare(_L("Download")) == 0) return EIcDl;
    if (SheetStarts(aText, _L("Cancel download")) || SheetStarts(aText, _L("Remove download")) ||
        SheetStarts(aText, _L("Remove from queue"))) return EIcClose;
    if (SheetStarts(aText, _L("Sleep timer"))) return EIcClock;
    if (SheetStarts(aText, _L("Autoplay"))) return EIcRepeat;
    if (SheetStarts(aText, _L("Settings"))) return EIcGear;
    if (SheetStarts(aText, _L("Open"))) return EIcLibrary;
    return EIcNone;
    }

TRect CUiView::SheetRect() const
    {
    TInt n = iSheetOpts ? iSheetOpts->MdcaCount() : 0;
    TInt sh = Min(SheetHeadH() + n * SheetRowH() + U(12), H() - U(72));
    TInt sw = Min(W(), U(400));
    TInt x1 = (W() - sw) / 2;
    return TRect(x1, H() - sh, x1 + sw, H());
    }

TRect CUiView::SheetList() const
    {
    TRect r = SheetRect();
    return TRect(r.iTl.iX, r.iTl.iY + SheetHeadH(), r.iBr.iX, r.iBr.iY - U(12));
    }

TInt CUiView::SheetRowAt(const TPoint& aPt) const
    {
    TRect l = SheetList();
    l.Move(0, iSheetSlide);
    if (!l.Contains(aPt) || !iSheetOpts) return -1;
    TInt i = (aPt.iY - l.iTl.iY + iSheetScroll) / SheetRowH();
    return i >= 0 && i < iSheetOpts->MdcaCount() ? i : -1;
    }

TInt CUiView::HostChoose(const TDesC& aTitle, const MDesCArray& aOptions)
    {
    if (iSheetOpen || iSheetWait.IsStarted() || !iBack || aOptions.MdcaCount() <= 0) return KErrNotSupported;
    HBufC* t = aTitle.Left(80).Alloc();
    if (!t) return KErrNotSupported;
    delete iSheetTitle;
    iSheetTitle = t;
    iSheetOpts = &aOptions;
    TInt n = aOptions.MdcaCount();
    iSheetIcons = EFalse;
    for (TInt i = 0; i < n; i++)
        if (SheetIcon(aOptions.MdcaPoint(i)) != EIcNone) { iSheetIcons = ETrue; break; }
    iSheetResult = -1;
    iSheetOpen = ETrue;
    iSheetBase = EFalse;
    iSheetScroll = 0;
    iSheetMaxScroll = Max(0, n * SheetRowH() - SheetList().Height());
    iSheetFocus = iKeypad && aOptions.MdcaCount() > 0 ? 0 : -1;   // keypad: the first row is chosen
    iSheetPress = -1;
    iSheetDown = EFalse;
    iSheetMoved = EFalse;
    iSheetSlide = SheetRect().Height();
    iSheetT0 = UiNowUs();
    // the screen below lets go of any touch it was following
    iFingerDown = EFalse;
    iChromeTouch = EFalse;
    iChromeAct.iType = EActNone;
    Redraw();
    iSheetWait.Start();             // until SheetClose (the frame clock keeps running)
    iSheetOpts = NULL;
    iSheetOpen = EFalse;
    iSheetBase = EFalse;
    iSheetDown = EFalse;
    iTopDirty = iBottomDirty = ETrue;
    Redraw();
    return iSheetResult;
    }

void CUiView::SheetClose(TInt aResult)
    {
    if (!iSheetOpen) return;
    iSheetResult = aResult;
    iSheetOpen = EFalse;
    iSheetBase = EFalse;
    iSheetDown = EFalse;
    if (iSheetWait.IsStarted()) iSheetWait.AsyncStop();
    Redraw();
    }

// black veil over the whole back buffer (the screen under the sheet)
void CUiView::DimScreen()
    {
    if (!iDimBlack || !iDimMask) return;
    CFbsBitGc& gc = iBack->Gc();
    TInt vh = iDimBlack->Size().iHeight;
    if (vh <= 0) return;
    for (TInt y = 0; y < H(); y += vh)
        gc.BitBltMasked(TPoint(0, y), iDimBlack->Bitmap(), TRect(0, 0, W(), Min(vh, H() - y)),
                        iDimMask->Bitmap(), EFalse);
    }

// slide in over 180 ms, easing out
TBool CUiView::SheetAnimate(TInt64 aNow)
    {
    if (iSheetSlide <= 0) return EFalse;
    const TInt KDur = 180000;
    TInt64 t = aNow - iSheetT0;
    TInt h = SheetRect().Height();
    TInt slide = 0;
    if (t < KDur)
        {
        TInt e = KDur - (TInt)t;                     // time left, 0..KDur
        TInt64 f = (TInt64)e * e / KDur * e / KDur;  // (left/dur)^3 * dur
        slide = (TInt)((TInt64)h * f / KDur);
        }
    TBool changed = slide != iSheetSlide;
    iSheetSlide = slide;
    return changed;
    }

void CUiView::RenderSheet(TUiPainter& p)
    {
    if (!iSheetOpts) return;
    TRect r = SheetRect();
    r.Move(0, iSheetSlide);
    TInt x1 = r.iTl.iX, x2 = r.iBr.iX, y0 = r.iTl.iY;
    p.RRect(x1, y0, x2, H() + U(24), U(18), KUiSheet);       // the lower corners fall off the screen
    TInt cx = (x1 + x2) / 2;
    p.RRect(cx - U(18), y0 + U(8), cx + U(18), y0 + U(12), U(2), 0x4A4A4A);
    if (iSheetTitle)
        p.TextFit(x1 + U(20), y0 + U(24), *iSheetTitle, KUiFg, U(16), x2 - x1 - U(40), ETrue);
    p.Rect(x1, y0 + SheetHeadH() - 1, x2, y0 + SheetHeadH(), 0x2A2A2A);
    TRect l = SheetList();
    l.Move(0, iSheetSlide);
    TRect clip = l;
    clip.Intersection(TRect(iSize));
    if (clip.IsEmpty()) return;
    CFbsBitGc& gc = p.Gc();
    UiGcSetClip(gc, clip);
    TInt n = iSheetOpts->MdcaCount(), rh = SheetRowH();
    for (TInt i = 0; i < n; i++)
        {
        TInt ry = l.iTl.iY - iSheetScroll + i * rh;
        if (ry + rh <= clip.iTl.iY) continue;
        if (ry >= clip.iBr.iY) break;
        if (i == iSheetPress || (iSheetPress < 0 && i == iSheetFocus))
            p.RRect(x1 + U(8), ry + U(2), x2 - U(8), ry + rh - U(2), U(10), 0x2C2C2C);
        TPtrC lab = iSheetOpts->MdcaPoint(i);
        TInt tx = x1 + U(20);
        if (iSheetIcons)
            {
            TInt ic = SheetIcon(lab);
            if (ic != EIcNone) p.Icon(ic, x1 + U(32), ry + rh / 2, U(20), KUiFg);
            tx = x1 + U(60);
            }
        p.TextFit(tx, ry + (rh - U(16)) / 2, lab, KUiFg, U(15), x2 - tx - U(20));
        }
    if (iSheetMaxScroll > 0)
        {
        // where the list is: a thin bar on the right
        TInt total = n * rh, lh = l.Height();
        TInt bh = Max(U(24), lh * lh / Max(1, total));
        TInt by = l.iTl.iY + (lh - bh) * iSheetScroll / iSheetMaxScroll;
        p.Pill(x2 - U(7), by, x2 - U(3), by + bh, 0x4A4A4A);
        }
    UiGcNoClip(gc);
    }

void CUiView::SheetPointer(const TPointerEvent& aEvent)
    {
    TPoint pt = aEvent.iPosition;
    TRect r = SheetRect();
    r.Move(0, iSheetSlide);
    switch (aEvent.iType)
        {
    case TPointerEvent::EButton1Down:
        iSheetDown = ETrue;
        iSheetMoved = EFalse;
        iSheetDownPt = pt;
        iSheetDownScroll = iSheetScroll;
        iSheetPress = r.Contains(pt) ? SheetRowAt(pt) : -2;      // -2: down on the dimmed screen
        Redraw();
        break;
    case TPointerEvent::EDrag:
        {
        if (!iSheetDown || iSheetPress == -2) break;
        TInt dy = pt.iY - iSheetDownPt.iY;
        if (!iSheetMoved && (Abs(dy) > U(8) || Abs(pt.iX - iSheetDownPt.iX) > U(8)))
            {
            iSheetMoved = ETrue;
            iSheetPress = -1;
            Redraw();
            }
        if (iSheetMoved && iSheetMaxScroll > 0)
            {
            TInt sc = Max(0, Min(iSheetMaxScroll, iSheetDownScroll - dy));
            if (sc != iSheetScroll) { iSheetScroll = sc; Redraw(); }
            }
        break;
        }
    case TPointerEvent::EButton1Up:
        {
        if (!iSheetDown) break;                 // the lift of the tap that opened the menu
        iSheetDown = EFalse;
        TInt press = iSheetPress;
        iSheetPress = -1;
        if (press == -2) { if (!r.Contains(pt)) SheetClose(-1); else Redraw(); break; }
        if (!iSheetMoved && press >= 0 && SheetRowAt(pt) == press) { SheetClose(press); break; }
        Redraw();
        break;
        }
    default:
        break;
        }
    }

TBool CUiView::SheetKey(TUint aCode)
    {
    TInt n = iSheetOpts ? iSheetOpts->MdcaCount() : 0;
    switch (aCode)
        {
    case EKeyUpArrow:
    case EKeyDownArrow:
        {
        if (n <= 0) return ETrue;
        TInt f = iSheetFocus;
        if (aCode == EKeyDownArrow) f = f < 0 ? 0 : Min(n - 1, f + 1);
        else f = f < 0 ? n - 1 : Max(0, f - 1);
        iSheetFocus = f;
        TInt top = f * SheetRowH(), lh = SheetList().Height();
        if (top < iSheetScroll) iSheetScroll = top;
        else if (top + SheetRowH() > iSheetScroll + lh) iSheetScroll = Min(iSheetMaxScroll, top + SheetRowH() - lh);
        Redraw();
        return ETrue;
        }
    case EKeyDevice3:
    case EKeyEnter:
        if (iSheetFocus >= 0 && iSheetFocus < n) SheetClose(iSheetFocus);
        return ETrue;
    case EKeyBackspace:
    case EKeyEscape:
    case EKeyDevice1:           // right soft key
        SheetClose(-1);
        return ETrue;
    default:
        return EFalse;
        }
    }

void CUiView::QueryL()
    {
    CUiPage* page = TopPage();
    if (iPlayerOpen || page->Type() != EPageSearch) return;
    TBuf<128> q;
    q.Copy(page->Query().Left(128));
    CAknTextQueryDialog* dlg = CAknTextQueryDialog::NewL(q);
    if (dlg->ExecuteLD(R_RYTMN_QUERY))
        {
        q.Trim();
        page->SetQueryL(q);
        }
    ChromeChanged();
    DrawNow();
    }

void CUiView::Toast(const TDesC& aText)
    {
    delete iToast;
    iToast = aText.Alloc();
    iToastUntil = UiNowUs() + 2500000;
    iToastTimer->Cancel();
    iToastTimer->Start(2600000, 2600000, TCallBack(ToastCb, this));
    Redraw();
    }

TInt CUiView::ToastCb(TAny* aSelf)
    {
    CUiView* v = static_cast<CUiView*>(aSelf);
    v->iToastTimer->Cancel();
    v->Redraw();
    return 0;
    }

// ------------------------------------------------------------------ drawing helpers
TInt CUiView::ArtRadius(TInt aSize) const
    {
    // soft corners that grow with the picture: small rows 6, shelves 8, big art 14
    if (aSize >= U(200)) return U(14);
    if (aSize >= U(100)) return U(10);
    if (aSize >= U(48)) return U(8);
    return U(6);
    }

void CUiView::ArtUrl(TUiPainter& aP, const TDesC8& aUrl, TUint32 aColor, TInt x, TInt y, TInt s, TInt aR)
    {
    TInt r = aR >= 0 ? aR : ArtRadius(s);
    CFbsBitmap* b = NULL;
    if (aUrl.Length() == 5 && aUrl.Left(4) == _L8("ico:"))
        {
        // a coloured tile with a glyph (local music sections)
        static const TInt KGlyph[] = { EIcNote, EIcPerson, EIcLibrary, EIcQueue, EIcShuffle, EIcDl, EIcPlus };
        TInt gi = aUrl[4] - '0';
        if (gi < 0 || gi > 6) gi = 0;
        TUint32 tc2 = aColor ? aColor : KUiCard2;
        aP.RRect(x, y, x + s, y + s, aR >= 0 ? r : Max(r, U(12)), tc2);
        aP.Icon(KGlyph[gi], x + s / 2, y + s / 2, s * 11 / 20, 0xFFFFFF);
        return;
        }
    if (aUrl.Length())
        {
        b = iThumbs->Get(aUrl, s, iThumbFetch);
        if (!b && !iThumbFetch && !iThumbs->Failed(aUrl)) iThumbMissed = ETrue;
        }
    if (b) { aP.ImageRound(b, x, y, r); return; }
    TUint32 c = aColor ? aColor : KUiCard2;
    aP.RRect(x, y, x + s, y + s, r, c);
    aP.Icon(EIcNote, x + s / 2, y + s / 2, s / 2, aColor ? UiBlend(aColor, 0xFFFFFF, 550) : KUiDim);
    }

void CUiView::Art(TUiPainter& aP, const CUiItem* aItem, TInt x, TInt y, TInt s, TBool aRound)
    {
    TInt r = aRound ? -1 : s / 2;      // artists: a circle
    if (!aItem) { ArtUrl(aP, KNullDesC8, 0, x, y, s, r); return; }
    ArtUrl(aP, *aItem->iThumb, aItem->iColor, x, y, s, r);
    }

void CUiView::Veil(CFbsBitGc& aGc, const TRect& aBox)
    {
    TUiPainter p(aGc, *iFonts, W());
    if (p.Smooth())
        {
        // a soft round highlight: a circle-like one on a square button,
        // a rounded card on a row or tile
        TInt w = aBox.Width(), h = aBox.Height();
        TInt m = Min(w, h) / 2;
        TInt r = Abs(w - h) * 4 < Max(w, h) ? m : Min(m, U(12));
        p.Wash(aBox.iTl.iX, aBox.iTl.iY, aBox.iBr.iX, aBox.iBr.iY, r, 0xFFFFFF, 0x40);
        return;
        }
    if (!iVeilWhite || !iVeilMask) return;
    TRect b = aBox;
    b.Intersection(TRect(iSize));
    if (b.IsEmpty() || b.Height() > iVeilWhite->Size().iHeight) return;
    TRect src(TPoint(0, 0), b.Size());
    aGc.BitBltMasked(b.iTl, iVeilWhite->Bitmap(), src, iVeilMask->Bitmap(), EFalse);
    }

void CUiView::PlayButton(TUiPainter& aP, TInt cx, TInt cy, TInt aSize, TBool aBig, TUint32 aBg, TUint32 aFg)
    {
    TInt st = iModel.PlayState();
    TUint32 col = KUiFg;
    if (aBig) { aP.Circle(cx, cy, aSize / 2, aBg); col = aFg; }
    TInt is = aSize * (aBig ? 42 : 75) / 100;
    if (st == EUiPlaying) aP.Icon(EIcPause, cx, cy, is, col);
    else if (st == EUiLoading)
        {
        for (TInt k = -1; k <= 1; k++)
            aP.Circle(cx + k * aSize / 5, cy, Max(2, aSize * 6 / 100), col);
        }
    else aP.Icon(EIcPlay, cx + aSize * 4 / 100, cy, is, col);
    }

// ------------------------------------------------------------------ chrome
void CUiView::RenderTop()
    {
    iTopDirty = EFalse;
    CFbsBitGc& gc = iTop->Gc();
    UiGcReset(gc);
    TUiPainter p(gc, *iFonts, W());
    TInt w = W(), hh = U(56);
    p.Rect(0, 0, w, hh, KUiBg);
    CUiPage* pg = TopPage();
    if (pg->Selecting())
        {
        // select mode: X, "3 selected", Select all / none
        p.Icon(EIcClose, U(28), hh / 2, U(20), KUiFg);
        TBuf<32> t;
        t.Format(_L("%d selected"), pg->SelCount());
        TInt px1 = SelPillX();
        p.TextFit(U(56), hh / 2 - U(11), t, KUiFg, U(18), px1 - U(64), ETrue);
        const TDesC& lab = pg->AllSelected() ? KSelNone() : KSelAll();
        p.RRect(px1, U(11), w - U(12), hh - U(11), U(17), 0x5A5A5A);
        p.RRect(px1 + 1, U(11) + 1, w - U(12) - 1, hh - U(11) - 1, U(17) - 1, KUiBg);
        p.TextCentre((px1 + w - U(12)) / 2, hh / 2 - U(8), lab, KUiFg, U(13));
        return;
        }
    TInt x = U(16);
    if (iStack.Count())
        {
        p.Icon(EIcBack, U(28), hh / 2, U(22), KUiFg);
        x = U(56);
        }
    if (pg->Type() == EPageSearch)
        {
        TInt bx1 = x, bx2 = w - U(52);
        p.RRect(bx1, U(9), bx2, hh - U(9), U(19), KUiChip);
        p.Icon(EIcSearch, bx1 + U(20), hh / 2, U(18), KUiSub);
        _LIT(KHint, "Search songs, artists...");
        if (pg->Query().Length())
            p.TextFit(bx1 + U(38), hh / 2 - U(9), pg->Query(), KUiFg, U(15), bx2 - bx1 - U(44));
        else
            p.Text(bx1 + U(38), hh / 2 - U(9), KHint, KUiDim, U(15));
        }
    else
        {
        if (!iStack.Count())
            {
            p.Icon(EIcLogo, x + U(13), hh / 2, U(26), KUiAcc);
            _LIT(KName, "RetroYTM");
            p.Text(x + U(34), hh / 2 - U(11), KName, KUiFg, U(20), ETrue);
            }
        else
            p.TextFit(x, hh / 2 - U(11), pg->Title(), KUiFg, U(20), w - x - U(100), ETrue);
        p.Icon(EIcSearch, w - U(70), hh / 2, U(22), KUiFg);
        }
    p.Icon(EIcMore, w - U(24), hh / 2, U(20), KUiFg);
    }

void CUiView::RenderBottom()
    {
    iBottomDirty = EFalse;
    CFbsBitGc& gc = iBottom->Gc();
    UiGcReset(gc);
    TUiPainter p(gc, *iFonts, W());
    TInt w = W();
    if (Land()) { RenderBottomLand(p); return; }
    p.Rect(0, 0, w, U(52) + U(56), KUiBg);
    const CUiItem* it = iModel.Current();
    if (it) DrawMini(p, it, 0, 0, w, U(52));
    // tabs
    TInt ty = U(52);
    p.Rect(0, ty, w, ty + 1, KUiLine);
    for (TInt i = 0; i < ETabCount; i++)
        DrawTab(p, i, w * i / ETabCount, w * (i + 1) / ETabCount, ty);
    }

// one bottom tab: the chosen tab gets an amber icon on a soft amber pill
void CUiView::DrawTab(TUiPainter& p, TInt i, TInt x1, TInt x2, TInt ty)
    {
    _LIT(KHome, "Home"); _LIT(KExplore, "Explore"); _LIT(KLibrary, "Library");
    const TDesC& label = i == 0 ? KHome() : (i == 1 ? KExplore() : KLibrary());
    TInt icon = i == 0 ? EIcHomeO : (i == 1 ? EIcExploreO : EIcLibraryO);
    TBool on = iTab == i && iStack.Count() == 0;
    TInt cx = (x1 + x2) / 2, cy = ty + U(20);
    if (on) p.RRect(cx - U(28), cy - U(14), cx + U(28), cy + U(14), U(14), KUiAccTint);
    p.Icon(icon, cx, cy, U(21), on ? KUiAcc : KUiDim);
    p.TextCentre(cx, ty + U(37), label, on ? KUiFg : KUiDim, U(11), on);
    }

// the mini player: a rounded card tinted with the song's colour, the progress
// as a thin amber line along its bottom edge. Box (x1, y1)-(x2, y2) is its slot.
void CUiView::DrawMini(TUiPainter& p, const CUiItem* it, TInt x1, TInt y1, TInt x2, TInt y2)
    {
    TInt cx1 = x1 + U(8), cx2 = x2 - U(8), cy1 = y1 + U(3), cy2 = y2 - U(3);
    TUint32 card = it->iColor ? UiBlend(it->iColor, 0x141414, 820) : KUiMini;
    p.RRect(cx1, cy1, cx2, cy2, U(12), card);
    TInt dur = iModel.DurationMs();
    if (dur <= 0) dur = 1;
    TInt pos = Min(iModel.PositionMs(), dur);
    TInt lx1 = cx1 + U(12), lx2 = cx2 - U(12), ly = cy2 - U(3);
    p.Pill(lx1, ly, lx2, ly + U(2), UiBlend(card, KUiFg, 150));
    p.Pill(lx1, ly, lx1 + (TInt)((TInt64)(lx2 - lx1) * pos / dur), ly + U(2), KUiAcc);
    TInt a = U(36);
    TInt ax = cx1 + U(6), ay = cy1 + (cy2 - cy1 - a) / 2 - U(1);
    Art(p, it, ax, ay, a);
    TInt tx = ax + a + U(10);
    TInt tw = cx2 - tx - U(92);
    p.TextFit(tx, cy1 + U(6), *it->iTitle, KUiFg, U(14), tw, ETrue);
    TBuf<64> sub;
    TUint32 sc = UiBlend(card, KUiFg, 720);
    TInt st = iModel.PlayState();
    if (st == EUiError) { sub.Copy(_L("Cannot play")); sc = KUiErr; }
    else if (st == EUiLoading)
        {
        TInt b = iModel.BufferingPercent();
        if (b >= 0) sub.Format(_L("Loading %d%%"), b);
        else sub.Copy(_L("Loading..."));
        }
    else sub.Copy((it->iArtist->Length() ? *it->iArtist : *it->iSub).Left(64));
    p.TextFit(tx, cy1 + U(24), sub, sc, U(12), tw);
    TInt my = (cy1 + cy2) / 2 - U(1);
    PlayButton(p, x2 - U(76), my, U(28), EFalse, KUiFg, KUiFg);
    p.Icon(EIcNext, x2 - U(32), my, U(20), KUiFg);
    }

// landscape: one bar, the tabs on the left, the mini player on the right
void CUiView::RenderBottomLand(TUiPainter& p)
    {
    TInt w = W(), bh = U(56);
    TInt tw = TabsW();
    p.Rect(0, 0, w, bh, KUiBar);
    p.Rect(0, 0, w, 1, KUiLine);
    for (TInt i = 0; i < ETabCount; i++)
        DrawTab(p, i, tw * i / ETabCount, tw * (i + 1) / ETabCount, 0);
    const CUiItem* it = iModel.Current();
    if (!it) return;
    DrawMini(p, it, tw, U(1), w, bh);
    }

// left edge of the Select all / none pill (select mode top bar)
TInt CUiView::SelPillX()
    {
    CUiPage* pg = TopPage();
    const TDesC& lab = pg->AllSelected() ? KSelNone() : KSelAll();
    return W() - U(12) - (iFonts->Font(U(13), EFalse)->TextWidthInPixels(lab) + U(28));
    }

TBool CUiView::ChromeHit(const TPoint& aPt, TUiAction& a)
    {
    a = TUiAction();
    TInt w = W(), hh = U(56);
    TInt x = aPt.iX, y = aPt.iY;
    if (y < hh && TopPage()->Selecting())
        {
        if (x < U(56)) { a.iType = EActBack; a.iBox = TRect(0, 0, U(56), hh); }
        else if (x >= SelPillX() - U(6)) { a.iType = EActSelect; a.iArg = 1; a.iBox = TRect(SelPillX(), U(11), w - U(12), hh - U(11)); }
        return ETrue;
        }
    if (y < hh)
        {
        CUiPage* pg = TopPage();
        TInt x0 = U(16);
        if (iStack.Count())
            {
            x0 = U(56);
            if (x < U(56)) { a.iType = EActBack; a.iBox = TRect(0, 0, U(56), hh); return ETrue; }
            }
        if (x >= w - U(46)) { a.iType = EActAppMenu; a.iBox = TRect(w - U(46), 0, w, hh); return ETrue; }
        if (pg->Type() == EPageSearch)
            {
            if (x >= x0 && x < w - U(52)) { a.iType = EActQuery; a.iBox = TRect(x0, U(9), w - U(52), hh - U(9)); }
            }
        else if (x >= w - U(94)) { a.iType = EActSearch; a.iBox = TRect(w - U(94), 0, w - U(46), hh); }
        return ETrue;
        }
    TInt tabs = H() - U(56);
    if (Land() && y >= tabs)
        {
        TInt tw = TabsW();
        if (x < tw)
            {
            TInt i = x * ETabCount / tw;
            if (i >= ETabCount) i = ETabCount - 1;
            a.iType = EActTab; a.iArg = i;
            a.iBox = TRect(tw * i / ETabCount, tabs, tw * (i + 1) / ETabCount, H());
            return ETrue;
            }
        TInt bx = w - U(76);
        if (x >= w - U(52)) { a.iType = EActNext; a.iBox = TRect(w - U(52), tabs + U(4), w - U(8), H() - U(3)); }
        else if (x >= bx - U(24) && x < bx + U(24)) { a.iType = EActToggle; a.iBox = TRect(bx - U(24), tabs + U(4), bx + U(24), H() - U(3)); }
        else { a.iType = EActNowOpen; a.iBox = TRect(tw + U(8), tabs + U(4), bx - U(24), H() - U(3)); }
        return ETrue;
        }
    if (y >= tabs)
        {
        TInt i = x * ETabCount / w;
        if (i >= ETabCount) i = ETabCount - 1;
        a.iType = EActTab; a.iArg = i;
        a.iBox = TRect(w * i / ETabCount, tabs, w * (i + 1) / ETabCount, H());
        return ETrue;
        }
    if (HasMini() && y >= tabs - U(52))
        {
        TInt y1 = tabs - U(52);
        TInt bx = w - U(76);
        TInt c1 = y1 + U(3), c2 = tabs - U(3);       // the card (the veil stays inside it)
        if (x >= w - U(52)) { a.iType = EActNext; a.iBox = TRect(w - U(52), c1, w - U(8), c2); }
        else if (x >= bx - U(24) && x < bx + U(24)) { a.iType = EActToggle; a.iBox = TRect(bx - U(24), c1, bx + U(24), c2); }
        else { a.iType = EActNowOpen; a.iBox = TRect(U(8), c1, bx - U(24), c2); }
        return ETrue;
        }
    return EFalse;
    }

// ------------------------------------------------------------------ frames
void CUiView::KickIdle()
    {
    if (iTimer && iTimer->Running()) return;      // the frame end starts it
    if (iIdle && !iIdle->IsActive()) iIdle->Start(TCallBack(IdleCb, this));
    }

void CUiView::Redraw()
    {
    iDirty = ETrue;
    if (iIdle && iIdle->IsActive()) iIdle->Cancel();
    if (iTimer && !iTimer->Running()) iTimer->Start();
    }

void PcmUiActive();

void CUiView::Render()
    {
    PcmUiActive();
    if (!iBack || !iTop || !iBottom) return;     // buffers lost (no memory after a rotation)
    CFbsBitGc& gc = iBack->Gc();
    TUiPainter p(gc, *iFonts, W());
    if (iSheetOpen && iSheetBase)
        {
        // the dimmed screen stays as it was; only the sheet is drawn again (it only
        // ever grows upwards, so it covers whatever it drew before)
        RenderSheet(p);
        RenderKeyBar(p);
        return;
        }
    CUiScreen* s = Active();
    if (s->FullScreen())
        s->Draw(p, TRect(iSize));
    else
        {
        if (iTopDirty) RenderTop();
        if (iBottomDirty) RenderBottom();
        TRect c = ContentRect();
        s->Draw(p, c);
        gc.BitBlt(TPoint(0, 0), iTop->Bitmap());
        if (Land())
            gc.BitBlt(TPoint(0, H() - U(56)), iBottom->Bitmap(), TRect(0, 0, W(), U(56)));
        else if (HasMini())
            gc.BitBlt(TPoint(0, H() - U(108)), iBottom->Bitmap());
        else
            gc.BitBlt(TPoint(0, H() - U(56)), iBottom->Bitmap(), TRect(0, U(52), W(), U(108)));
        if (iFingerDown && iChromeTouch && iChromeAct.iType != EActNone)
            Veil(gc, iChromeAct.iBox);
        }
    RenderFocus(p);
    if (iToast && UiNowUs() < iToastUntil)
        {
        TInt s13 = U(13);
        TBuf<80> t;
        p.Fit(*iToast, s13, W() - U(48), EFalse, t);
        TInt tw = p.Width(t, s13);
        TInt y = Land() ? H() - U(104) : H() - U(160);
        if (!iPlayerOpen && TopPage()->Selecting()) y -= U(64);    // above the select bar
        p.RRect((W() - tw) / 2 - U(14), y, (W() + tw) / 2 + U(14), y + U(34), U(17), 0x2E2E2E);
        p.Text((W() - tw) / 2, y + U(9), t, KUiFg, s13);
        }
    if (iSheetOpen)
        {
        DimScreen();
        iSheetBase = ETrue;
        RenderSheet(p);
        }
    RenderKeyBar(p);
    // keypad: a new screen gets its highlight once it has something to stand on
    if (iKeypad && iFocusAuto && !iSheetOpen)
        {
        TInt64 now = UiNowUs();
        if (now - iFocusAutoT > 300000)
            {
            iFocusAutoT = now;
            KeyShowFirst();
            if (iFocusOn) iFocusAuto = EFalse;
            }
        }
    }

void CUiView::Frame()
    {
    HB_STAGE("frame");
    TInt64 now = UiNowUs();
    CUiScreen* s = Active();
    TBool anim = iSheetOpen ? SheetAnimate(now) : s->Animate(now);
    TBool busy = anim || (!iSheetOpen && s->Busy()) || iFingerDown || iSheetDown;
    TInt64 renderUs = -1;
    if (iDirty || anim)
        {
        iDirty = EFalse;
        TInt64 t0 = UiNowUs();
        if (!iFirstDrawn) UiLog(_L("boot: first draw"));
        HB_STAGE("frame render");
        Render();
        HB_STAGE("frame drawnow");
        DrawNow();
        gHbFrames++;
        if (!iFirstDrawn) { iFirstDrawn = ETrue; UiLog(_L("boot: first draw done")); }
        renderUs = UiNowUs() - t0;
        }
    if (busy) Stats(now, renderUs);
    iThumbs->SetPaused(busy);
    if (!busy && !iDirty)
        {
        iTimer->Stop();
        StatsFlush(now, ETrue);
        if (!iIdle->IsActive()) iIdle->Start(TCallBack(IdleCb, this));
        }
    HB_STAGE("frame done");
    }

TInt CUiView::IdleCb(TAny* aSelf)
    {
    CUiView* v = static_cast<CUiView*>(aSelf);
    if (v->iTimer->Running()) return 0;
    HB_STAGE("idle prerender");
    gHbIdle++;
    TInt more = v->Active()->Idle() ? 1 : 0;
    HB_STAGE("idle done");
    return more;
    }

void CUiView::Stats(TInt64 aNow, TInt64 aRenderUs)
    {
    if (!iAnimating)
        {
        iAnimating = ETrue;
        iStatStart = aNow;
        iLastFrame = 0;
        iStatFrames = 0;
        iStatWorst = 0;
        iStatRender = 0;
        iStatRenderWorst = 0;
        iStatTiles = 0;
        iStatGapSum = 0;
        iStatGaps = 0;
        }
    if (aRenderUs < 0) { iLastFrame = 0; return; }     // nothing to draw this tick
    if (iLastFrame > 0)
        {
        TInt64 gap = aNow - iLastFrame;
        if (gap > iStatWorst) iStatWorst = gap;
        iStatGapSum += gap;
        iStatGaps++;
        }
    iLastFrame = aNow;
    iStatFrames++;
    iStatRender += aRenderUs;
    if (aRenderUs > iStatRenderWorst) iStatRenderWorst = aRenderUs;
    if (aNow - iStatStart >= KStatPeriodUs) StatsFlush(aNow, EFalse);
    }

void CUiView::StatsFlush(TInt64 aNow, TBool aFinal)
    {
    if (!iAnimating) return;
    TInt ms = (TInt)((aNow - iStatStart) / 1000);
    if (iStatGaps > 0 && iStatGapSum > 0)
        {
        // fps from the gaps between back-to-back frames (a finger resting on
        // the screen draws nothing and does not count)
        TInt fps10 = (TInt)((TInt64)iStatGaps * 10000000 / iStatGapSum);
        _LIT(KEnd, " (end)");
        const TDesC* tail = aFinal ? &KEnd() : &KNullDesC();
        UiLog(_L("frames: %d in %d ms, %d.%d fps, worst gap %d ms, render avg %d us max %d us%S"),
              iStatFrames, ms, fps10 / 10, fps10 % 10, (TInt)(iStatWorst / 1000),
              (TInt)(iStatRender / iStatFrames), (TInt)iStatRenderWorst, tail);
        }
    iStatStart = aNow;
    iStatFrames = 0;
    iStatWorst = 0;
    iStatRender = 0;
    iStatRenderWorst = 0;
    iStatGapSum = 0;
    iStatGaps = 0;
    if (aFinal) iAnimating = EFalse;
    }

// ------------------------------------------------------------------ CCoeControl
void CUiView::Draw(const TRect& /*aRect*/) const
    {
    CWindowGc& gc = SystemGc();
    if (iBack) gc.BitBlt(TPoint(0, 0), iBack->Bitmap());
    }

void CUiView::SizeChanged()
    {
    if (!iBack) return;
    TSize s = Size();
    if (s.iWidth == 0) return;
    TSize win = s;
    if (iKeypad)
        {
        iKeyBarH = KeyBarHeight(win);
        s.iHeight -= iKeyBarH;
        }
    if (s == iSize && win == iWin) return;
    UiLog(_L("view: size changed to %dx%d"), s.iWidth, s.iHeight);
    iSize = s;
    iWin = win;
    iFocusOn = EFalse;           // every box moved
    iKeyAdjust = EFalse;
    if (iKeypad) iFocusAuto = ETrue;
    SetUnit();
    TRAPD(err, CreateBuffersL());
    if (err != KErrNone) UiLog(_L("view: buffers for the new size failed %d"), err);
    Relayout();
    }

// rotation: every screen lays itself out again for the new size (pages keep their
// scroll, the player its tab); playback is not touched
void CUiView::Relayout()
    {
    HB_STAGE("relayout");
    for (TInt i = 0; i < ETabCount; i++)
        if (iRoots[i]) iRoots[i]->SizeChanged();
    for (TInt i = 0; i < iStack.Count(); i++) iStack[i]->SizeChanged();
    if (iPlayer) iPlayer->SizeChanged();
    if (iEq) iEq->SizeChanged();
    iFingerDown = EFalse;
    iChromeTouch = EFalse;
    iChromeAct.iType = EActNone;
    iSheetBase = EFalse;
    iSheetDown = EFalse;
    iSheetPress = -1;
    if (iSheetOpen)
        {
        iSheetScroll = 0;
        TInt n = iSheetOpts ? iSheetOpts->MdcaCount() : 0;
        iSheetMaxScroll = Max(0, n * SheetRowH() - SheetList().Height());
        }
    ChromeChanged();
    }

void CUiView::HandleResourceChange(TInt aType)
    {
    CCoeControl::HandleResourceChange(aType);
    if (aType == KEikDynamicLayoutVariantSwitch) SetExtentToWholeScreen();
    }

void CUiView::HandlePointerEventL(const TPointerEvent& aEvent)
    {
    PcmUiActive();
    HB_STAGE("pointer");
    TInt64 t = UiNowUs();
    TPoint pt = aEvent.iPosition;
    if (iKeyBarH > 0 && pt.iY >= H() && !iFingerDown && !iSheetDown)
        {
        // the softkey bar (keypad.txt on a touch phone): its thirds are the three keys
        if (aEvent.iType == TPointerEvent::EButton1Up && iSheetOpen)
            {
            if (pt.iX < W() / 3) SheetKey(EKeyDevice3);          // Select (the row the keys chose)
            else if (pt.iX >= W() * 2 / 3) SheetKey(EKeyDevice1); // Cancel
            }
        else if (aEvent.iType == TPointerEvent::EButton1Up)
            {
            if (pt.iX < W() / 3) KeyOptions();
            else if (pt.iX >= W() * 2 / 3) KeyBack();
            else KeySelect();
            }
        return;
        }
    if (aEvent.iType == TPointerEvent::EButton1Down && (iFocusOn || iKeyAdjust))
        {
        if (iKeyAdjust) KeyAdjustEnd();
        iFocusOn = EFalse;          // a finger: no highlight until the next arrow key
        Redraw();
        }
    iFocusAuto = EFalse;
    if (iSheetOpen) { SheetPointer(aEvent); return; }
    switch (aEvent.iType)
        {
    case TPointerEvent::EButton1Down:
        iFingerDown = ETrue;
        iDownPt = pt;
        iChromeTouch = !Active()->FullScreen() && ChromeHit(pt, iChromeAct);
        if (!iChromeTouch) Active()->PointerDown(pt, t);
        Redraw();
        break;
    case TPointerEvent::EDrag:
        if (!iFingerDown) break;
        if (iChromeTouch)
            {
            if (iChromeAct.iType != EActNone && (Abs(pt.iX - iDownPt.iX) > U(10) || Abs(pt.iY - iDownPt.iY) > U(10)))
                { iChromeAct.iType = EActNone; Redraw(); }
            }
        else Active()->PointerDrag(pt, t);
        break;
    case TPointerEvent::EButton1Up:
        if (!iFingerDown) break;
        iFingerDown = EFalse;
        if (iChromeTouch)
            {
            iChromeTouch = EFalse;
            TUiAction a = iChromeAct;
            iChromeAct.iType = EActNone;
            if (a.iType != EActNone) DoAction(a);
            }
        else Active()->PointerUp(pt, t);
        Redraw();
        break;
    default:
        break;
        }
    }

TKeyResponse CUiView::OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType)
    {
    if (aType != EEventKey) return EKeyWasNotConsumed;
    PcmUiActive();
    TUint code = aKey.iCode;
    if (iKeypad) UiLog(_L("key: code %d scan %d"), (TInt)code, aKey.iScanCode);
    if (iSheetOpen)
        {
        if (code == EKeyDevice0) code = EKeyDevice3;     // left softkey: Select on a menu
        return SheetKey(code) ? EKeyWasConsumed : EKeyWasNotConsumed;
        }
    if (iKeyAdjust)
        {
        // a grabbed slider takes the arrows; the centre key or a softkey lets go
        CUiScreen* s = Active();
        switch (code)
            {
        case EKeyUpArrow: s->KeyAdjust(iFocus, 0, -1); break;
        case EKeyDownArrow: s->KeyAdjust(iFocus, 0, 1); break;
        case EKeyLeftArrow: s->KeyAdjust(iFocus, -1, 0); break;
        case EKeyRightArrow: s->KeyAdjust(iFocus, 1, 0); break;
        case EKeyDevice0:
        case EKeyDevice1:
        case EKeyDevice3:
        case EKeyEnter:
        case EKeyBackspace:
        case EKeyEscape:
            KeyAdjustEnd();
            break;
        default:
            return KeyGlobal(code) ? EKeyWasConsumed : EKeyWasNotConsumed;
            }
        Redraw();
        return EKeyWasConsumed;
        }
    switch (code)
        {
    case EKeyUpArrow: KeyMove(yt::KFocusUp); return EKeyWasConsumed;
    case EKeyDownArrow: KeyMove(yt::KFocusDown); return EKeyWasConsumed;
    case EKeyLeftArrow: KeyMove(yt::KFocusLeft); return EKeyWasConsumed;
    case EKeyRightArrow: KeyMove(yt::KFocusRight); return EKeyWasConsumed;
    case EKeyDevice3:
    case EKeyEnter:
        // a touch phone with a centre key (E6) keeps play / pause until an arrow shows the highlight
        if (iKeypad || iFocusOn) KeySelect();
        else iModel.Command(ECmdToggle, NULL, 0);
        return EKeyWasConsumed;
    case EKeyDevice0:               // left softkey
        KeyOptions();
        return EKeyWasConsumed;
    case EKeyDevice1:               // right softkey
    case EKeyBackspace:
    case EKeyEscape:
        KeyBack();
        Redraw();
        return EKeyWasConsumed;
    default:
        break;
        }
    return KeyGlobal(code) ? EKeyWasConsumed : EKeyWasNotConsumed;
    }

// ------------------------------------------------------------------ keypad
// Phones without a touch screen (S60 3rd Edition: N95, E71, N79 ...) get a highlight
// that the arrows move over the very boxes a finger taps: every screen answers
// Probe(point) with the action a tap there would run, the view probes a grid over the
// screen and yt::FocusPick (core/kfocus) chooses the next box. The centre key runs the
// box (CUiScreen::KeyActivate), the left softkey is Options, the right one Back.
_LIT(KKeypadFlag, "E:\\Data\\RetroYTMN\\keypad.txt");      // test: keypad mode on a touch phone
_LIT(KTouchFlag, "E:\\Data\\RetroYTMN\\touch.txt");        // escape hatch: never keypad mode
const TInt KMaxKeyTargets = 160;

void CUiScreen::KeyActivate(const TUiAction& aAct)
    {
    iView.DoAction(aAct);
    }

void CUiView::KeypadInit()
    {
    TInt pen = 1;
    TInt err = HAL::Get(HALData::EPen, pen);
    TEntry e;
    TBool flag = iFs.Entry(KKeypadFlag, e) == KErrNone;
    TBool touch = iFs.Entry(KTouchFlag, e) == KErrNone;
    iKeypad = !touch && (flag || (err == KErrNone && pen == 0));
    iKeyBarH = iKeypad ? KeyBarHeight(iWin) : 0;
    iSize.iHeight -= iKeyBarH;
    iFocusAuto = iKeypad;
    UiLog(_L("keypad: pen %d (err %d), flag %d, touch flag %d -> keypad mode %d, softkey bar %d px"),
          pen, err, flag, touch, iKeypad, iKeyBarH);
    }

TInt CUiView::KeyBarHeight(const TSize& aWin) const
    {
    return Max(18, Min(aWin.iWidth, aWin.iHeight) * 30 / 360);
    }

static TBool KeySame(const TUiAction& a, const TUiAction& b)
    {
    return a.iType == b.iType && a.iArg == b.iArg && a.iItem == b.iItem && a.iList == b.iList && a.iShelf == b.iShelf;
    }

static yt::FRect KeyF(const TRect& r)
    {
    yt::FRect f;
    f.x1 = r.iTl.iX; f.y1 = r.iTl.iY; f.x2 = r.iBr.iX; f.y2 = r.iBr.iY;
    return f;
    }

// every box on the screen: probe a grid (a tap's worth apart) and keep each action once
void CUiView::KeyCollect()
    {
    iKeyTargets.Reset();
    CUiScreen* s = Active();
    TBool full = s->FullScreen();
    TInt step = Max(4, U(10));
    for (TInt y = step / 2; y < H(); y += step)
        for (TInt x = step / 2; x < W(); x += step)
            {
            TPoint pt(x, y);
            TUiAction a;
            TBool chrome = EFalse;
            if (!full && ChromeHit(pt, a))
                {
                if (a.iType == EActNone) continue;
                chrome = ETrue;
                }
            else if (!s->Probe(pt, a))
                continue;
            if (a.iType == EActNone || (a.iType == EActNop && !full)) continue;
            TRect cell(x - step / 2, y - step / 2, x + step - step / 2, y + step - step / 2);
            TInt j = 0;
            for (; j < iKeyTargets.Count(); j++)
                if (iKeyTargets[j].iChrome == chrome && KeySame(iKeyTargets[j].iAct, a)) break;
            if (j < iKeyTargets.Count())
                {
                if (iKeyTargets[j].iUnion) iKeyTargets[j].iAct.iBox.BoundingRect(cell);
                continue;
                }
            if (iKeyTargets.Count() >= KMaxKeyTargets) continue;
            TUiKeyTarget t;
            t.iAct = a;
            t.iChrome = chrome;
            t.iUnion = a.iBox.IsEmpty();
            if (t.iUnion) t.iAct.iBox = cell;
            if (iKeyTargets.Append(t) != KErrNone) return;
            }
    }

TInt CUiView::KeyFind() const
    {
    if (!iFocusOn) return -1;
    for (TInt i = 0; i < iKeyTargets.Count(); i++)
        if (iKeyTargets[i].iChrome == iFocusChrome && KeySame(iKeyTargets[i].iAct, iFocus)) return i;
    return -1;
    }

void CUiView::SetFocus(const TUiKeyTarget& aT, CUiScreen* aScreen)
    {
    iFocus = aT.iAct;
    iFocusChrome = aT.iChrome;
    iFocusScr = aScreen;
    iFocusOn = ETrue;
    if (!aT.iChrome)
        {
        // a box half under the edge: scroll it into view, then read its new place
        aScreen->KeyReveal(aT.iAct.iBox);
        KeyCollect();
        TInt i = KeyFind();
        if (i >= 0) iFocus.iBox = iKeyTargets[i].iAct.iBox;
        }
    Redraw();
    }

// the highlight on a new screen: the screen's own choice (the player: play / pause), else
// its first box, else the first of the top bar / tabs
void CUiView::KeyShowFirst()
    {
    CUiScreen* s = Active();
    iFocusOn = EFalse;
    iKeyAdjust = EFalse;
    KeyCollect();
    TInt n = iKeyTargets.Count();
    TInt want = s->KeyFirstType();
    TInt pick = -1;
    if (want != EActNone)
        for (TInt i = 0; i < n && pick < 0; i++)
            if (!iKeyTargets[i].iChrome && iKeyTargets[i].iAct.iType == want) pick = i;
    if (pick < 0 && n > 0)
        {
        RArray<yt::FRect> boxes;
        for (TInt pass = 0; pass < 2 && pick < 0; pass++)
            {
            boxes.Reset();
            RArray<TInt> idx;
            for (TInt i = 0; i < n; i++)
                if (iKeyTargets[i].iChrome == (pass == 1))
                    {
                    if (boxes.Append(KeyF(iKeyTargets[i].iAct.iBox)) != KErrNone) break;
                    if (idx.Append(i) != KErrNone) { boxes.Remove(boxes.Count() - 1); break; }
                    }
            TInt k = boxes.Count() ? yt::FocusFirst(&boxes[0], boxes.Count()) : -1;
            if (k >= 0) pick = idx[k];
            idx.Close();
            }
        boxes.Close();
        }
    if (pick < 0) { Redraw(); return; }
    TUiKeyTarget t = iKeyTargets[pick];
    SetFocus(t, s);
    }

void CUiView::KeyMove(TInt aDir)
    {
    CUiScreen* s = Active();
    if (!iFocusOn || iFocusScr != s) { KeyShowFirst(); return; }
    TInt dx = aDir == yt::KFocusLeft ? -1 : (aDir == yt::KFocusRight ? 1 : 0);
    TInt dy = aDir == yt::KFocusUp ? -1 : (aDir == yt::KFocusDown ? 1 : 0);
    KeyCollect();
    TInt cur = KeyFind();
    TRect box = cur >= 0 ? iKeyTargets[cur].iAct.iBox : iFocus.iBox;
    TRect area = s->KeyScrollArea();
    TInt best = -1;
    RArray<yt::FRect> boxes;
    for (TInt tries = 0; tries < 8; tries++)
        {
        boxes.Reset();
        TInt n = iKeyTargets.Count();
        TBool ok = ETrue;
        for (TInt i = 0; i < n && ok; i++) ok = boxes.Append(KeyF(iKeyTargets[i].iAct.iBox)) == KErrNone;
        if (!ok) break;
        best = n ? yt::FocusPick(KeyF(box), &boxes[0], n, aDir) : -1;
        TPoint at((box.iTl.iX + box.iBr.iX) / 2, (box.iTl.iY + box.iBr.iY) / 2);
        TBool inArea = !iFocusChrome && !area.IsEmpty() && area.Intersects(box);
        // up / down inside the scrolling part: scroll before leaving it (into the top bar,
        // the tabs, the player's buttons) or when nothing is that way on the screen
        if (dy != 0 && inArea &&
            (best < 0 || iKeyTargets[best].iChrome || !area.Intersects(iKeyTargets[best].iAct.iBox)) &&
            s->KeyScroll(at, 0, dy))
            {
            KeyCollect();
            TInt j = KeyFind();
            if (j >= 0) box = iKeyTargets[j].iAct.iBox;
            else if (dy > 0) box = TRect(box.iTl.iX, area.iTl.iY - 2, box.iBr.iX, area.iTl.iY - 1);   // scrolled away: from the edge
            else box = TRect(box.iTl.iX, area.iBr.iY + 1, box.iBr.iX, area.iBr.iY + 2);
            continue;
            }
        // sideways at the end of what shows of a card row: bring the next card in
        if (dx != 0 && best < 0 && !iFocusChrome && s->KeyScroll(at, dx, 0))
            {
            KeyCollect();
            TInt j = KeyFind();
            if (j >= 0) box = iKeyTargets[j].iAct.iBox;
            continue;
            }
        break;
        }
    boxes.Close();
    if (best < 0) { Redraw(); return; }
    TUiKeyTarget t = iKeyTargets[best];
    SetFocus(t, s);
    }

// the centre key: run the highlighted box (or grab a slider)
void CUiView::KeySelect()
    {
    CUiScreen* s = Active();
    if (!iFocusOn || iFocusScr != s) { KeyShowFirst(); return; }
    KeyCollect();
    TInt i = KeyFind();
    if (i < 0) { KeyShowFirst(); return; }
    TUiKeyTarget t = iKeyTargets[i];
    if (!t.iChrome && s->KeyAdjustable(t.iAct))
        {
        iFocus = t.iAct;
        iKeyAdjust = ETrue;
        Toast(_L("Arrows change it, centre key when done"));
        Redraw();
        return;
        }
    if (t.iChrome) DoAction(t.iAct);
    else s->KeyActivate(t.iAct);        // may pop (delete) the screen: s is compared only from here
    KeyAfter(s);
    }

void CUiView::KeyAdjustEnd()
    {
    if (!iKeyAdjust) return;
    iKeyAdjust = EFalse;
    Active()->KeyAdjustDone(iFocus);
    Redraw();
    }

// after an action: a new screen starts its own highlight; on the same one the box may
// have moved (a rebuilt page)
void CUiView::KeyAfter(CUiScreen* aBefore)
    {
    if (Active() != aBefore || iSheetOpen)
        {
        iFocusOn = EFalse;
        iKeyAdjust = EFalse;
        iFocusAuto = iKeypad || iFocusAuto;
        iFocusAutoT = 0;
        }
    else if (iFocusOn)
        {
        KeyCollect();
        TInt i = KeyFind();
        if (i >= 0) iFocus.iBox = iKeyTargets[i].iAct.iBox;
        }
    Redraw();
    }

// the left softkey: the highlighted song's menu, the player's menu, else the app menu
void CUiView::KeyOptions()
    {
    if (iKeyAdjust) { KeyAdjustEnd(); return; }
    CUiScreen* s = Active();
    if (iFocusOn && iFocusScr == s && !iFocusChrome)
        {
        KeyCollect();
        TInt i = KeyFind();
        if (i >= 0)
            {
            TUiAction a = iKeyTargets[i].iAct;
            TBool menu = EFalse;
            if (a.iType == EActOpen && a.iItem && (a.iItem->IsTrack() || a.iItem->iPlid)) { a.iType = EActItemMenu; menu = ETrue; }
            else if (a.iType == EActJump) { a.iType = EActQMenu; menu = ETrue; }
            else if (a.iType == EActItemMenu || a.iType == EActQMenu) menu = ETrue;
            if (menu)
                {
                DoAction(a);
                KeyAfter(s);
                return;
                }
            }
        }
    if (iPlayerOpen && iEqMode == EEqClosed)
        {
        TUiAction a;
        a.iType = EActPlayerMenu;
        DoAction(a);
        KeyAfter(s);
        return;
        }
    enum { EOptSearch, EOptNow, EOptHome, EOptExplore, EOptLibrary, EOptSettings, EOptHide, EOptExit };
    CDesCArrayFlat* opts = NULL;
    TInt codes[8];
    TInt n = 0;
    TRAPD(err,
        opts = new (ELeave) CDesCArrayFlat(8);
        if (!iPlayerOpen && iEqMode == EEqClosed) { opts->AppendL(_L("Search")); codes[n++] = EOptSearch; }
        if (!iPlayerOpen && HasMini()) { opts->AppendL(_L("Now playing")); codes[n++] = EOptNow; }
        opts->AppendL(_L("Home")); codes[n++] = EOptHome;
        opts->AppendL(_L("Explore")); codes[n++] = EOptExplore;
        opts->AppendL(_L("Library")); codes[n++] = EOptLibrary;
        opts->AppendL(_L("Settings")); codes[n++] = EOptSettings;
        opts->AppendL(_L("Hide (keeps playing)")); codes[n++] = EOptHide;
        opts->AppendL(_L("Exit")); codes[n++] = EOptExit);
    if (err != KErrNone) { delete opts; return; }
    TInt k = HostChoose(_L("RetroYTM"), *opts);
    delete opts;
    if (k < 0 || k >= n) { KeyAfter(s); return; }
    TUiAction a;
    switch (codes[k])
        {
    case EOptSearch: a.iType = EActSearch; DoAction(a); break;
    case EOptNow: a.iType = EActNowOpen; DoAction(a); break;
    case EOptHome: SetTab(ETabHome); break;
    case EOptExplore: SetTab(ETabExplore); break;
    case EOptLibrary: SetTab(ETabLibrary); break;
    case EOptSettings: a.iType = EActAppMenu; DoAction(a); break;
    case EOptHide:
        {
        TApaTask task(CEikonEnv::Static()->WsSession());
        task.SetWgId(CEikonEnv::Static()->RootWin().Identifier());
        task.SendToBackground();
        break;
        }
    case EOptExit: Exit(); return;
    default: break;
        }
    KeyAfter(s);
    }

// the right softkey (and C): what Back does everywhere (at Home: to the background)
void CUiView::KeyBack()
    {
    if (iKeyAdjust) { KeyAdjustEnd(); return; }
    CUiScreen* s = Active();
    Back();
    KeyAfter(s);
    }

TBool CUiView::KeyGlobal(TUint aCode)
    {
    CUiScreen* s = Active();
    TUiAction a;
    switch (aCode)
        {
    case '5': iModel.Command(ECmdToggle, NULL, 0); break;
    case '4': iModel.Command(ECmdPrev, NULL, 0); break;
    case '6': iModel.Command(ECmdNext, NULL, 0); break;
    case '0':
        if (iEqMode != EEqClosed) return ETrue;
        if (!iPlayerOpen && !HasMini()) return ETrue;
        a.iType = iPlayerOpen ? EActNowClose : EActNowOpen;
        DoAction(a);
        break;
    case '*':
        if (iPlayerOpen) return ETrue;
        a.iType = EActSearch;
        DoAction(a);
        break;
    default:
        return EFalse;
        }
    KeyAfter(s);
    return ETrue;
    }

// an amber frame round the highlighted box (thicker while a slider is grabbed)
void CUiView::RenderFocus(TUiPainter& aP)
    {
    if (!iFocusOn || iSheetOpen || iFocusScr != Active()) return;
    TRect b = iFocus.iBox;
    if (!iFocusChrome)
        {
        TRect area = Active()->KeyScrollArea();
        if (!area.IsEmpty() && area.Intersects(b)) b.Intersection(area);   // not over the top bar
        }
    b.Intersection(TRect(iSize));
    TInt w = iKeyAdjust ? U(4) : U(2);
    if (b.Width() > U(12) && b.Height() > U(12)) b.Shrink(U(2), U(2));
    if (b.Width() <= 2 * w || b.Height() <= 2 * w) return;
    aP.RFrame(b.iTl.iX, b.iTl.iY, b.iBr.iX, b.iBr.iY, U(10), KUiAcc, w);
    }

// the softkey bar under the screens: Options | Select | Back
void CUiView::RenderKeyBar(TUiPainter& aP)
    {
    if (iKeyBarH <= 0) return;
    TInt y0 = H(), y1 = iWin.iHeight, w = W();
    aP.Rect(0, y0, w, y1, 0x000000);
    aP.Rect(0, y0, w, y0 + 1, KUiLine);
    TInt fs = Max(10, iKeyBarH * 11 / 20);
    TInt ty = y0 + (iKeyBarH - fs) / 2 - 1;
    TPtrC left, mid, right;
    if (iSheetOpen) { left.Set(_L("Select")); mid.Set(KNullDesC); right.Set(_L("Cancel")); }
    else if (iKeyAdjust) { left.Set(KNullDesC); mid.Set(_L("Done")); right.Set(_L("Done")); }
    else
        {
        left.Set(_L("Options"));
        CUiScreen* s = Active();
        if (!iFocusOn || iFocusScr != s) mid.Set(KNullDesC);
        else if (!iFocusChrome && s->KeyAdjustable(iFocus)) mid.Set(_L("Adjust"));
        else mid.Set(_L("Select"));
        TBool back = iEqMode != EEqClosed || iPlayerOpen || iStack.Count() > 0 || iTab != ETabHome ||
                     TopPage()->Selecting();
        right.Set(back ? _L("Back") : _L("Hide"));
        }
    TInt m = U(8);
    if (left.Length()) aP.Text(m, ty, left, KUiFg, fs, ETrue);
    if (mid.Length()) aP.TextCentre(w / 2, ty, mid, KUiAcc, fs, ETrue);
    if (right.Length()) aP.Text(w - m - aP.Width(right, fs, ETrue), ty, right, KUiFg, fs, ETrue);
    }

// ------------------------------------------------------------------ model / thumbs
void CUiView::ModelChanged(TInt aWhat, TInt aFeed)
    {
    HB_STAGE("model changed");
    for (TInt i = 0; i < ETabCount; i++) iRoots[i]->ModelChanged(aWhat, aFeed);
    for (TInt i = 0; i < iStack.Count(); i++) iStack[i]->ModelChanged(aWhat, aFeed);
    iPlayer->ModelChanged(aWhat, aFeed);
    iEq->ModelChanged(aWhat, aFeed);
    if (aWhat & (EChgPlayer | EChgPosition)) iBottomDirty = ETrue;
    if (aWhat & EChgPlayer) iTopDirty = ETrue;
    if (aWhat & EChgPosition)
        {
        // a 1 s tick: only draw when something on screen shows it
        if (!iSheetOpen && (iPlayerOpen || HasMini())) Redraw();
        }
    else
        Redraw();
    }

void CUiView::ThumbReady(const TDesC8& aUrl)
    {
    HB_STAGE("thumb ready");
    for (TInt i = 0; i < ETabCount; i++) iRoots[i]->ThumbReady(aUrl);
    for (TInt i = 0; i < iStack.Count(); i++) iStack[i]->ThumbReady(aUrl);
    iPlayer->ThumbReady(aUrl);
    const CUiItem* cur = iModel.Current();
    if (cur && *cur->iThumb == aUrl) iBottomDirty = ETrue;
    Redraw();
    }
