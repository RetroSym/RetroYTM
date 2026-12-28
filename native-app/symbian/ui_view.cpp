// ui_view: see ui_view.h
#include <coemain.h>
#include <eikenv.h>
#include <eikappui.h>
#include <aknappui.h>
#include <apgtask.h>
#include <eikon.hrh>
#include <e32keys.h>
#include <apgtask.h>
#include <aknquerydialog.h>
#include <retroytmn.rsg>
#include "ui_view.h"
#include "ui_page.h"
#include "ui_player.h"
#include "ui_eq.h"
#include "gpu_host.h"
#include "localscan.h"
#include <utf.h>
#include "ui_text.h"
#include "ui_log.h"
#include "app.hrh"
#include "app.h"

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
    SetRect(iAvkonAppUi->ClientRect());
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
    // Settings > Display > Size. A small screen (240 px short side) takes at most Large: the
    // layouts are sized to the short side, so a bigger unit would push fixed-width parts off it
    TInt pct = gUiScalePct;
    if (iUnit < 300 && pct > 115) pct = 115;
    iUnit = iUnit * pct / 100;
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
    iBack = CUiCanvas::NewL(iSize, iMode, ETrue);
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
    if (iTextWait.IsStarted()) iTextWait.AsyncStop();
    delete iGpu;            // first: it draws from everything below
    delete iSheetTitle;
    iModel.SetObserver(NULL);
    iModel.SetHost(NULL);
    delete iTimer;
    delete iIdle;
    delete iToastTimer;
    delete iEq;
    delete iPlayer;
    iStack.ResetAndDestroy();
    iLeaving.ResetAndDestroy();
    for (TInt i = 0; i < EPvYouTube; i++) delete iPivots[i];
    for (TInt i = 0; i < ETabCount; i++) delete iRoots[i];
    delete iOfflineHome;
    delete iDeadRoot;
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
    }

// ------------------------------------------------------------------ screens
CUiPage* CUiView::TopPage()
    {
    if (iStack.Count()) return iStack[iStack.Count() - 1];
    if (iGpuLib && PivotPage(iPivot)) return PivotPage(iPivot);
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
    if (NoTabs()) return 0;
    if (Land() && const_cast<CUiView*>(this)->HasMini()) return Min(U(192), iSize.iWidth / 2);
    return iSize.iWidth;
    }

TRect CUiView::VideoBarRect() const
    {
    const TInt KH = 86;                         // px: a 147x83 picture and the progress line
    TInt b = iSize.iHeight - (NoTabs() && !Land() ? 0 : U(56));
    return TRect(Land() ? iSize.iWidth / 2 : 0, b - KH, iSize.iWidth, b);
    }

TRect CUiView::ContentRect() const
    {
    TBool mini = const_cast<CUiView*>(this)->HasMini();
    if (iModel.VideoBar()) return TRect(0, U(56), iSize.iWidth, VideoBarRect().iTl.iY);
    if (Land()) return TRect(0, U(56), iSize.iWidth, iSize.iHeight - (NoTabs() && !mini ? 0 : U(56)));
    TInt tabs = iSize.iHeight - (NoTabs() ? 0 : U(56));
    TInt bottom = const_cast<CUiView*>(this)->HasMini() ? tabs - U(52) : tabs;
    return TRect(0, U(56), iSize.iWidth, bottom);
    }

void CUiView::PushL(CUiPage* aPage)
    {
    TUiPerf perf("push page", aPage->Type());
    CleanupStack::PushL(aPage);
    CUiPage* top = GpuTop();
    iStack.AppendL(aPage);
    CleanupStack::Pop(aPage);
    if (GpuOn())
        {
        if (top) top->Deactivated();
        aPage->Activated();
        iGpu->Ui()->ClosePlayer();
        iGpu->Ui()->Push(aPage, ETrue);
        return;
        }
    CloseEqQuiet();
    if (iPlayerOpen) { iPlayer->Deactivated(); iPlayerOpen = EFalse; }
    CUiPage* under = iStack.Count() > 1 ? iStack[iStack.Count() - 2] : iRoots[iTab];
    under->Deactivated();
    aPage->Activated();
    ChromeChanged();
    }

void CUiView::Back()
    {
    TUiPerf perf("back");
    if (GpuOn())
        {
        CUiPage* top = GpuTop();
        if (iGpu->Ui()->Back() || (top && top->LeaveSelect())) { GpuRefresh(); return; }
        if (iStack.Count())
            {
            // the page slides away, then GpuGone deletes it
            if (iLeaving.Append(top) != KErrNone) return;
            iStack.Remove(iStack.Count() - 1);
            top->Deactivated();
            if (GpuTop()) GpuTop()->Activated();
            iGpu->Ui()->Pop();
            }
        else if (iGpuLib) { iGpuLib = EFalse; iGpu->Ui()->Pop(); }
        else if (iGpuTiles) { iGpuTiles = EFalse; iGpu->Ui()->Pop(); return; }
        else { HostMinimize(); return; }        // at the flow: to the background, the music keeps playing
        return;
        }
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

// the other mode was chosen on the page of tiles: its cover flow shows
void CUiView::CloseTiles()
    {
    if (!iGpuTiles || iGpuLib || iStack.Count()) return;
    iGpuTiles = EFalse;
    iGpu->Ui()->Pop();
    }

void CUiView::SetTab(TInt aTab)
    {
    if (NoTabs()) aTab = ETabHome;               // offline mode: the start page only
    if (iPlayerOpen) OpenPlayer(EFalse);
    TopPage()->Deactivated();
    iStack.ResetAndDestroy();
    iTab = aTab;
    iRoots[iTab]->Activated();
    ChromeChanged();
    }

void CUiView::OpenPlayer(TBool aOpen)
    {
    if (iGpu && iGpu->Ui())
        {
        if (!aOpen) { iGpu->Ui()->ClosePlayer(); return; }
        if (iModel.Current()) iGpu->Ui()->ShowPlayer();
        return;
        }
    if (aOpen == iPlayerOpen) return;
    TUiPerf perf(aOpen ? "player open" : "player close");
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
    if (GpuOn()) { if (aMode != EEqClosed) iGpu->Ui()->ShowEq(); return; }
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
    // by a message to itself, as the task list does it: the exit is a leave, and the callers trap those
    CCoeEnv* env = CCoeEnv::Static();
    TApaTask t(env->WsSession());
    t.SetWgId(env->RootWin().Identifier());
    t.EndTask();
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
    iPerfTapUs = UiNowUs();
    iPerfAct = a.iType;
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
        UiLog(_L("menu: item menu by touch"));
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
    case EActVol:
        iModel.Command(ECmdVolume, NULL, a.iArg);
        break;
    case EActJump: iModel.Command(ECmdJump, NULL, a.iArg); break;
    case EActQMenu: iModel.Command(ECmdQueueMenu, NULL, a.iArg); break;
    case EActPlayerMenu: UiLog(_L("menu: player menu by touch")); iModel.Command(ECmdPlayerMenu, iModel.Current(), 0); break;
    case EActEq: OpenEq(a.iArg); break;
    case EActLib:
        if (a.iArg == ELibSettings) { TRAP_IGNORE(PushL(CUiPage::NewL(*this, EPageSettings))); }
        else if (a.iArg == ELibBench) { TRAP_IGNORE(ShowBenchL()); }
        else Toast(_L("Not wired yet (fake data)"));
        break;
    case EActSetting:
        if (a.iArg == KSetExit) Exit();
        else if (a.iArg == KSetMinimize) HostMinimize();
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
void CUiView::HostToast(const TDesC& aText)
    {
    if (GpuOn()) iGpu->Ui()->Toast(aText);
    else Toast(aText);
    }

static void DestroyItems(TAny* aItems)
    {
    static_cast<RPointerArray<CUiItem>*>(aItems)->ResetAndDestroy();
    }

void CUiView::HostListL(const TDesC& aTitle, const TDesC& aEmpty, RPointerArray<CUiItem>& aItems,
                        TInt aKey, TBool aReplace)
    {
    CleanupStack::PushL(TCleanupItem(DestroyItems, &aItems));
    CUiPage* top = TopPage();
    if (GpuOn() && aReplace && !GpuTop()) { CleanupStack::PopAndDestroy(); return; }
    // offline mode: the start page (On this phone) is filled even while a page is over it
    if (aReplace && NoTabs() && !(top->Type() == EPageList && top->Key() == aKey) &&
        iRoots[ETabHome]->Type() == EPageList && iRoots[ETabHome]->Key() == aKey)
        top = iRoots[ETabHome];
    if (aReplace)
        {
        if (top->Type() == EPageList && top->Key() == aKey && aKey != 0)
            {
            top->ResetItems();
            if (aTitle.Length()) TRAP_IGNORE(top->SetTitleL(aTitle));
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

// draws the pending frame at once: a page opened by a tap shows (header, "Loading...") before its rows are built
void CUiView::HostStatusBar(TBool aShow)
    {
    CEikStatusPane* sp = iAvkonAppUi->StatusPane();
    if (!sp) return;
    sp->MakeVisible(aShow);
    SetRect(iAvkonAppUi->ClientRect());
    }

void CUiView::HostMinimize()
    {
    TApaTask task(CEikonEnv::Static()->WsSession());
    task.SetWgId(CEikonEnv::Static()->RootWin().Identifier());
    task.SendToBackground();
    }

void CUiView::HostScaleChanged()
    {
    SetUnit();
    Relayout();
    Redraw();
    }

void CUiView::HostFlush()
    {
    if (!iDirty || iPlayerOpen || GpuOn()) return;
    iDirty = EFalse;
    TInt64 t0 = UiNowUs();
    Render();
    DrawNow();
    gHbFrames++;
    if (iPerfTapUs)
        {
        UiLog(_L("perf: tap act %d -> frame drawn %d ms (render+draw %d ms, page shown before its rows)"), iPerfAct,
              (TInt)((UiNowUs() - iPerfTapUs) / 1000), (TInt)((UiNowUs() - t0) / 1000));
        iPerfTapUs = 0;
        }
    }

void CUiView::HostRefresh()
    {
    if (GpuOn()) { if (GpuTop()) GpuTop()->Rebuild(); return; }
    if (!iPlayerOpen) TopPage()->Rebuild();
    ChromeChanged();
    }

void CUiView::HostBack() { Back(); Redraw(); }
void CUiView::HostExit() { Exit(); }
// over the flow no page is on top; the library's lists play as lists, its YouTube Music page like Home
TInt CUiView::HostPageType()
    {
    if (!GpuOn()) return TopPage()->Type();
    CUiPage* p = GpuTop();
    return p ? p->Type() : (TInt)EPageHome;
    }
TInt CUiView::HostPageKey()
    {
    if (!GpuOn()) return TopPage()->Key();
    CUiPage* p = GpuTop();
    return p ? p->Key() : 0;
    }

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
    if (SheetStarts(aText, _L("Download"))) return EIcDl;
    if (SheetStarts(aText, _L("Cancel video")) || SheetStarts(aText, _L("Remove video")) ||
        SheetStarts(aText, _L("Cancel download")) || SheetStarts(aText, _L("Remove download")) ||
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

// a line of text from the screens' own keyboard
TInt CUiView::HostText(const TDesC& aPrompt, TDes& aText)
    {
    if (!GpuOn() || iTextWait.IsStarted() || iSheetOpen) return KErrNotSupported;
    iTextTo = &aText;
    iTextOk = EFalse;
    iGpu->Ui()->Keyboard(aPrompt, aText, aText.MaxLength(), EFalse);
    iTextWait.Start();
    iTextTo = NULL;
    return iTextOk;
    }

void CUiView::GpuTyped(const TDesC& aText)
    {
    CUiPage* p = GpuTop();
    if (p && p->Type() == EPageSearch) TRAP_IGNORE(p->SetTypedL(aText));
    }

void CUiView::GpuTextDone(TBool aOk, const TDesC& aText)
    {
    if (iTextWait.IsStarted())
        {
        iTextOk = aOk;
        if (aOk && iTextTo) iTextTo->Copy(aText.Left(iTextTo->MaxLength()));
        iTextWait.AsyncStop();
        return;
        }
    CUiPage* p = GpuTop();
    if (!aOk || !p || p->Type() != EPageSearch || iModel.Setting(ESetOfflineMode)) return;
    TBuf<128> q(aText);
    q.Trim();
    TRAPD(err, p->SetQueryL(q));
    if (err != KErrNone) UiLog(_L("search failed %d"), err);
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
    iSheetFocus = -1;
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
    TBool gpu = GpuOn();
    if (gpu) iGpu->Ui()->Sheet(*iSheetTitle, aOptions);
    iSheetWait.Start();             // until SheetClose (the frame clock keeps running)
    if (gpu && iGpu && iGpu->Ui()) iGpu->Ui()->SheetGone();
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

// the screen under the sheet: soft blur (box, radius 3, two passes) and half dark.
// Straight pixel work, so it looks the same on every phone (a masked blit came out solid black)
static void BlurLine(TUint32* aP, TInt aStep, TInt aN, TUint32* aTmp)
    {
    const TInt R = 3, W = 2 * R + 1;
    TInt sr = 0, sg = 0, sb = 0;
    for (TInt i = -R; i <= R; i++)
        {
        TUint32 c = aP[Min(Max(i, 0), aN - 1) * aStep];
        sr += (c >> 16) & 255; sg += (c >> 8) & 255; sb += c & 255;
        }
    for (TInt i = 0; i < aN; i++)
        {
        aTmp[i] = ((sr / W) << 16) | ((sg / W) << 8) | (sb / W);
        TUint32 o = aP[Max(i - R, 0) * aStep], n = aP[Min(i + R + 1, aN - 1) * aStep];
        sr += ((n >> 16) & 255) - ((o >> 16) & 255);
        sg += ((n >> 8) & 255) - ((o >> 8) & 255);
        sb += (n & 255) - (o & 255);
        }
    for (TInt i = 0; i < aN; i++) aP[i * aStep] = aTmp[i];
    }

void CUiView::DimScreen()
    {
    CFbsBitmap* bmp = iBack->Bitmap();
    if (bmp->DisplayMode() != EColor16MU) return;
    TInt w = W(), h = H();
    TUint32* tmp = (TUint32*)User::Alloc(Max(w, h) * 4);
    if (!tmp) return;
    bmp->LockHeap();
    TUint32* px = (TUint32*)bmp->DataAddress();
    TInt stride = bmp->DataStride() / 4;
    for (TInt y = 0; y < h; y++) BlurLine(px + y * stride, 1, w, tmp);
    for (TInt x = 0; x < w; x++) BlurLine(px + x, stride, h, tmp);
    for (TInt y = 0; y < h; y++)
        {
        TUint32* r = px + y * stride;
        for (TInt x = 0; x < w; x++) r[x] = (r[x] >> 1) & 0x7F7F7F;
        }
    bmp->UnlockHeap();
    User::Free(tmp);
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
    if (GpuOn())
        {
        page = GpuTop();
        if (page && page->Type() == EPageSearch) iGpu->Ui()->Keyboard(KNullDesC, page->Query(), 100, ETrue);
        return;
        }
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
            p.Text(x + U(34), hh / 2 - U(9), KName, KUiFg, U(20), ETrue);
            // the Online / Offline chip: a tap switches offline mode
            TRect c = OfflineChip();
            if (!c.IsEmpty())
                {
                TBool off = iModel.Setting(ESetOfflineMode) != 0;
                TInt r = c.Height() / 2;
                p.RRect(c.iTl.iX, c.iTl.iY, c.iBr.iX, c.iBr.iY, r, off ? KUiAccTint : KUiChip);
                TInt dx = c.iTl.iX + U(12), cy = (c.iTl.iY + c.iBr.iY) / 2;
                p.Circle(dx, cy, U(4), off ? KUiAcc : 0x7BD88F);
                _LIT(KOn, "Online"); _LIT(KOff, "Offline");
                if (c.Width() > U(40))
                    p.Text(dx + U(10), cy - U(4), off ? KOff() : KOn(), off ? KUiFg : KUiSub, U(12), ETrue);
                }
            }
        else
            p.TextFit(x, hh / 2 - U(11), pg->Title(), KUiFg, U(20), w - x - U(100), ETrue);
        p.Icon(EIcSearch, w - U(70), hh / 2, U(22), KUiFg);
        }
    p.Icon(EIcMore, w - U(24), hh / 2, U(20), KUiFg);
    }

// right of "RetroYTM", left of the search button; just the dot when the words don't fit
TRect CUiView::OfflineChip()
    {
    if (iPlayerOpen) return TRect();
    TInt hh = U(56), w = W();
    _LIT(KName, "RetroYTM"); _LIT(KOff, "Offline");
    TInt x1 = U(16) + U(34) + iFonts->Font(U(20), ETrue)->TextWidthInPixels(KName) + U(10);
    TInt room = (w - U(94)) - x1;
    TInt full = U(12) + U(10) + iFonts->Font(U(12), ETrue)->TextWidthInPixels(KOff) + U(12);
    TInt cw = room >= full ? full : (room >= U(26) ? U(26) : 0);
    if (cw == 0) return TRect();
    TInt ch = U(26);
    return TRect(x1, (hh - ch) / 2, x1 + cw, (hh - ch) / 2 + ch);
    }

// offline mode: the start page becomes the model's list page (On this phone) and the tabs go;
// the Home page waits aside, with its feed, for the way back
void CUiView::HostOfflineRoot(TBool aOn, TInt aKey, const TDesC& aTitle)
    {
    if (aOn == NoTabs()) { ChromeChanged(); return; }
    // Pages above the start page stay (a switch from Settings returns to it with Back); no
    // page is deleted here, since the tap that asked may come from one of them.
    TBool rootShown = iStack.Count() == 0 && !iPlayerOpen && !GpuOn();
    if (rootShown) iRoots[iTab]->Deactivated();
    if (aOn)
        {
        CUiPage* p = NULL;
        TRAPD(err, p = CUiPage::NewL(*this, EPageList, NULL, &aTitle));
        if (err != KErrNone || !p) { UiLog(_L("offline: no start page %d"), err); if (rootShown) iRoots[iTab]->Activated(); ChromeChanged(); return; }
        p->SetKey(aKey);
        TRAP_IGNORE(p->SetEmptyL(_L("Looking for music on this phone...")));
        iOfflineHome = iRoots[ETabHome];
        iRoots[ETabHome] = p;
        }
    else
        {
        delete iDeadRoot;
        iDeadRoot = iRoots[ETabHome];       // deleted from the next frame
        iRoots[ETabHome] = iOfflineHome;
        iOfflineHome = NULL;
        }
    iTab = ETabHome;
    if (rootShown) iRoots[iTab]->Activated();
    if (GpuOn())
        {
        if (iPivot >= Pivots()) iPivot = EPvSongs;
        iGpu->HomeChanged();
        iGpu->Ui()->PivotsChanged();
        CloseTiles();
        }
    ChromeChanged();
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
    if (NoTabs()) return;
    // tabs
    TInt ty = U(52), n = ETabCount;
    p.Rect(0, ty, w, ty + 1, KUiLine);
    for (TInt i = 0; i < n; i++)
        DrawTab(p, i, w * i / n, w * (i + 1) / n, ty);
    }

// one bottom tab: the chosen tab gets an amber icon on a soft amber pill
void CUiView::DrawTab(TUiPainter& p, TInt i, TInt x1, TInt x2, TInt ty)
    {
    _LIT(KHome, "Home"); _LIT(KExplore, "Explore"); _LIT(KLibrary, "Library"); _LIT(KAlbums, "Albums");
    const TDesC& label = i < 0 ? KAlbums() : (i == 0 ? KHome() : (i == 1 ? KExplore() : KLibrary()));
    TInt icon = i < 0 ? EIcNote : (i == 0 ? EIcHomeO : (i == 1 ? EIcExploreO : EIcLibraryO));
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
    TInt n = ETabCount;
    for (TInt i = 0; i < n; i++)
        DrawTab(p, i, tw * i / n, tw * (i + 1) / n, 0);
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
        if (!iStack.Count() && pg->Type() != EPageSearch)
            {
            TRect c = OfflineChip();
            TRect hit(c.iTl.iX - U(6), 0, c.iBr.iX + U(6), hh);
            if (!c.IsEmpty() && hit.Contains(aPt)) { a.iType = EActOffline; a.iBox = c; return ETrue; }
            }
        if (pg->Type() == EPageSearch)
            {
            if (x >= x0 && x < w - U(52)) { a.iType = EActQuery; a.iBox = TRect(x0, U(9), w - U(52), hh - U(9)); }
            }
        else if (x >= w - U(94)) { a.iType = EActSearch; a.iBox = TRect(w - U(94), 0, w - U(46), hh); }
        return ETrue;
        }
    TInt tabs = H() - (NoTabs() && !Land() ? 0 : U(56));
    if (Land() && y >= tabs && (!NoTabs() || HasMini()))
        {
        TInt tw = TabsW();
        if (x < tw)
            {
            TInt n = ETabCount, i = Min(n - 1, x * n / tw);
            a.iType = EActTab; a.iArg = i;
            a.iBox = TRect(tw * i / n, tabs, tw * (i + 1) / n, H());
            return ETrue;
            }
        TInt bx = w - U(76);
        if (x >= w - U(52)) { a.iType = EActNext; a.iBox = TRect(w - U(52), tabs + U(4), w - U(8), H() - U(3)); }
        else if (x >= bx - U(24) && x < bx + U(24)) { a.iType = EActToggle; a.iBox = TRect(bx - U(24), tabs + U(4), bx + U(24), H() - U(3)); }
        else { a.iType = EActNowOpen; a.iBox = TRect(tw + U(8), tabs + U(4), bx - U(24), H() - U(3)); }
        return ETrue;
        }
    if (y >= tabs && !NoTabs())
        {
        TInt n = ETabCount, i = Min(n - 1, x * n / w);
        a.iType = EActTab; a.iArg = i;
        a.iBox = TRect(w * i / n, tabs, w * (i + 1) / n, H());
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
    if (GpuOn()) return;
    if (iIdle && iIdle->IsActive()) iIdle->Cancel();
    if (iTimer && !iTimer->Running()) iTimer->Start();
    }

void PcmUiActive();

void CUiView::Render()
    {
    PcmUiActive();
    if (!iBack || !iTop || !iBottom) return;     // buffers lost (no memory after a rotation)
    TBool vbar = iModel.VideoBar();
    if (vbar != iVideoBar) { iVideoBar = vbar; iTopDirty = iBottomDirty = ETrue; }
    // the video bar is a window of its own, over this one: away while a menu or the player shows
    if (vbar)
        {
        TRect r;
        if (!iSheetOpen && !Active()->FullScreen())
            {
            r = VideoBarRect();
            r.Move(PositionRelativeToScreen());     // this view starts under the status bar
            }
        iModel.PlaceVideoBar(r);
        }
    CFbsBitGc& gc = iBack->Gc();
    TUiPainter p(gc, *iFonts, W());
    if (iSheetOpen && iSheetBase)
        {
        // the dimmed screen stays as it was; only the sheet is drawn again (it only
        // ever grows upwards, so it covers whatever it drew before)
        RenderSheet(p);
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
        if (vbar) p.Rect(0, c.iBr.iY, W(), H() - (NoTabs() && !Land() ? 0 : U(56)), KUiBg);    // behind the video bar
        if (Land())
            {
            if (!NoTabs() || HasMini()) gc.BitBlt(TPoint(0, H() - U(56)), iBottom->Bitmap(), TRect(0, 0, W(), U(56)));
            }
        else if (NoTabs())
            {
            // offline mode: the mini player alone at the bottom (no tab bar)
            if (HasMini() && !vbar) gc.BitBlt(TPoint(0, H() - U(52)), iBottom->Bitmap(), TRect(0, 0, W(), U(52)));
            }
        else if (HasMini() && !vbar)
            gc.BitBlt(TPoint(0, H() - U(108)), iBottom->Bitmap());
        else
            gc.BitBlt(TPoint(0, H() - U(56)), iBottom->Bitmap(), TRect(0, U(52), W(), U(108)));
        if (iFingerDown && iChromeTouch && iChromeAct.iType != EActNone)
            Veil(gc, iChromeAct.iBox);
        }
    if (iToast && UiNowUs() < iToastUntil)
        {
        TInt s13 = U(13);
        TBuf<80> t;
        p.Fit(*iToast, s13, W() - U(48), EFalse, t);
        TInt tw = p.Width(t, s13);
        TInt y = Land() ? H() - U(104) : H() - U(160);
        if (vbar && !iPlayerOpen) y = VideoBarRect().iTl.iY - U(44);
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
    }

void CUiView::Frame()
    {
    if (iDeadRoot) { delete iDeadRoot; iDeadRoot = NULL; }
    if (GpuOn()) { iTimer->Stop(); return; }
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
        if (iPerfTapUs)
            {
            UiLog(_L("perf: tap act %d -> frame drawn %d ms (render+draw %d ms)"), iPerfAct,
                  (TInt)((UiNowUs() - iPerfTapUs) / 1000), (TInt)((UiNowUs() - t0) / 1000));
            iPerfTapUs = 0;
            }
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
    if (s == iSize || s.iWidth == 0) return;
    UiLog(_L("view: size changed to %dx%d"), s.iWidth, s.iHeight);
    iSize = s;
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
    if (iOfflineHome) iOfflineHome->SizeChanged();
    for (TInt i = 0; i < iStack.Count(); i++) iStack[i]->SizeChanged();
    if (iPlayer) iPlayer->SizeChanged();
    if (iEq) iEq->SizeChanged();
    if (GpuOn()) iGpu->RestartSoon();       // not from here: a tap on one of its pages may have brought us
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
    if (iGpu && iGpu->Turned()) return;
    if (aType == KEikDynamicLayoutVariantSwitch) SetRect(iAvkonAppUi->ClientRect());
    }

void CUiView::HandlePointerEventL(const TPointerEvent& aEvent)
    {
    PcmUiActive();
    HB_STAGE("pointer");
    TInt64 t = UiNowUs();
    TPoint pt = aEvent.iPosition;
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
    if (iSheetOpen) return SheetKey(aKey.iCode) ? EKeyWasConsumed : EKeyWasNotConsumed;
    switch (aKey.iCode)
        {
    case EKeyUpArrow:
    case EKeyDownArrow:
        if (Active()->Key(aKey.iCode == EKeyUpArrow ? EStdKeyUpArrow : EStdKeyDownArrow)) return EKeyWasConsumed;
        break;
    case EKeyDevice3:
    case EKeyEnter:
        iModel.Command(ECmdToggle, NULL, 0);
        return EKeyWasConsumed;
    case EKeyBackspace:
    case EKeyEscape:
        Back();
        Redraw();
        return EKeyWasConsumed;
    default:
        break;
        }
    return EKeyWasNotConsumed;
    }

// ------------------------------------------------------------------ model / thumbs
void CUiView::ModelChanged(TInt aWhat, TInt aFeed)
    {
    HB_STAGE("model changed");
    if (iGpu)
        {
        if (aWhat & EChgLibrary) iGpu->LibraryChanged();
        if (iGpu->Ui()) iGpu->Ui()->ModelChanged(aWhat, aFeed);
        if (GpuOn() && (aWhat & EChgLibrary))
            {
            iModel.VideoTotals(iVidN, iVidMb);
            // the lists of the phone's music only when it changed, the playlists at every change
            CLocalScan* ls = iModel.LocalMusic();
            TInt gen = ls && !ls->Scanning() ? ls->Gen() : iPivotGen;
            for (TInt i = 0; i < EPvYouTube; i++) if (i == EPvPlaylists || gen != iPivotGen) iPivotOld[i] = ETrue;
            if (gen != iPivotGen) { iPivotGen = gen; iHiresN = iModel.HiResSongs(); }
            iGpu->Ui()->PivotsChanged();
            }
        if ((aWhat & EChgFeed) && aFeed == EFeedHome) iGpu->HomeChanged();
        }
    for (TInt i = 0; i < EPvYouTube; i++) if (iPivots[i]) iPivots[i]->ModelChanged(aWhat, aFeed);
    for (TInt i = 0; i < ETabCount; i++) iRoots[i]->ModelChanged(aWhat, aFeed);
    if (iOfflineHome) iOfflineHome->ModelChanged(aWhat, aFeed);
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

// ------------------------------------------------------------------ the graphics-chip screens
TBool CUiView::GpuOn() { return iGpu && iGpu->Ui(); }
void CUiView::GpuRefresh() { if (GpuOn()) iGpu->Ui()->Refresh(); }

CUiPage* CUiView::GpuTop()
    {
    if (iStack.Count()) return iStack[iStack.Count() - 1];
    return iGpuLib ? PivotPage(iPivot) : NULL;
    }

void CUiView::StartGpu()
    {
    _LIT(KOff, "E:\\Data\\RetroYTMN\\nogpu.txt");      // debug: the processor-drawn screens only
    TEntry e;
    if (iFs.Entry(KOff, e) == KErrNone) { UiLog(_L("gpu: off (nogpu.txt)")); return; }
    TRAPD(err, iGpu = CGpuHost::NewL(*this, iModel, iFs);
               iGpu->LibraryChanged();
               iGpu->StartL(TRect(PositionRelativeToScreen(), Size())));
    UiLog(_L("gpu: start %d"), err);
    if (err != KErrNone) { delete iGpu; iGpu = NULL; return; }
    for (TInt i = 0; i < EPvYouTube; i++) iPivotOld[i] = ETrue;
    CLocalScan* ls = iModel.LocalMusic();
    if (ls && !ls->Scanning()) iPivotGen = ls->Gen();
    iHiresN = iModel.HiResSongs();
    TopPage()->Deactivated();
    iStack.ResetAndDestroy();
    iPlayerOpen = EFalse;
    CloseEqQuiet();
    iGpu->HomeChanged();
    iModel.VideoTotals(iVidN, iVidMb);
    ShowFlow();
    }

void CUiView::GpuRestart(TBool aAgain)
    {
    if (iSheetOpen) SheetClose(-1);
    if (iTextWait.IsStarted()) GpuTextDone(EFalse, KNullDesC);
    iGpu->Stop();
    iLeaving.ResetAndDestroy();
    if (aAgain)
        {
        TRAPD(err, iGpu->StartL(TRect(PositionRelativeToScreen(), Size())));
        UiLog(_L("gpu: built again %d"), err);
        }
    if (GpuOn()) { ShowFlow(); GpuLayers(); }
    else
        {
        // without the chip: the page stack stays, drawn by the processor
        iGpuLib = iGpuTiles = EFalse;
        GpuUpright(EFalse);
        TopPage()->Activated();
        ChromeChanged();
        }
    }

void CUiView::GpuLayers()
    {
    if (iGpuTiles) iGpu->Ui()->ShowTiles(EFalse);
    if (iGpuLib) iGpu->Ui()->ShowLibrary(iPivot, EFalse);
    for (TInt i = 0; i < iStack.Count(); i++) iGpu->Ui()->Push(iStack[i], EFalse);
    }

void CUiView::ShowFlow()
    {
    GpuUpright(ETrue);
    if (GpuOn()) iGpu->Ui()->ShowFlow();
    }

// automatic rotation: the slow system one is off while these screens show, which turn by themselves
void CUiView::GpuUpright(TBool aOn)
    {
    if (iModel.Setting(ESetRotation) == 0) YtmApplyRotation(aOn ? 1 : 0);
    }

void CUiView::SetForeground(TBool aOn)
    {
    if (GpuOn()) iGpu->Ui()->SetForeground(aOn);
    else if (aOn) DrawNow();
    }

void CUiView::HostCoverReady(const TDesC8& aId)
    {
    if (GpuOn()) iGpu->Ui()->CoverReady(aId);
    }

void CUiView::HostEq() { OpenEq(EEqFull); }
void CUiView::HostPointer(const TPointerEvent& aEvent) { if (GpuOn()) iGpu->Ui()->Pointer(aEvent); }

// ---- the library
// the library is this phone's, online too
TInt CUiView::Pivots() { return EPvYouTube; }

CUiPage* CUiView::PivotPage(TInt aI)
    {
    if (aI == EPvYouTube) return iOfflineHome ? iOfflineHome : iRoots[ETabHome];
    return aI >= 0 && aI < EPvYouTube ? iPivots[aI] : NULL;
    }

// the hi-res header's buttons: which list it shows
TInt CUiView::HiresPivot() const
    {
    static const TInt KKinds[] = { EPvSongs, EPvAlbums, EPvArtists, EPvLangs };
    return KKinds[iHiresKind];
    }

void CUiView::SetHiresKind(TInt aKind)
    {
    if (aKind < 0 || aKind > 3 || aKind == iHiresKind) return;
    iHiresKind = aKind;
    TRAPD(err, FillPivotL(EPvHires));
    if (err != KErrNone) UiLog(_L("library: hi-res list %d failed %d"), aKind, err);
    GpuRefresh();
    }

void CUiView::OpenLibrary()
    {
    if (iGpuLib || iStack.Count()) return;
    if (iPivot >= Pivots()) iPivot = EPvSongs;
    if (iPivot < EPvYouTube && iPivotOld[iPivot]) { TRAP_IGNORE(FillPivotL(iPivot)); }
    iGpuLib = ETrue;
    PivotOn(iPivot);
    iGpu->Ui()->ShowLibrary(iPivot, ETrue);
    }

// all of the library on one page, over the flow
void CUiView::OpenTiles(TBool aSlide)
    {
    if (!GpuOn() || iGpuTiles || iGpuLib || iStack.Count()) return;
    iGpuTiles = ETrue;
    iGpu->Ui()->ShowTiles(aSlide);
    }

static const TInt KTilePivot[] = { EPvSongs, -1, EPvAlbums, EPvArtists, EPvPlaylists, EPvHires, -1, EPvFolders, EPvLangs };

void CUiView::GpuTile(TInt aI, TDes& aName, TDes& aSub)
    {
    aName.Zero();
    aSub.Zero();
    switch (aI)
        {
    case EGtSongs: aName.Copy(_L("Songs")); break;
    case EGtVideos:
        aName.Copy(_L("Videos"));
        if (iVidN) aSub.Format(_L("%d, %d MB"), iVidN, iVidMb); else aSub.Copy(_L("none yet"));
        return;
    case EGtAlbums: aName.Copy(_L("Albums")); break;
    case EGtArtists: aName.Copy(_L("Artists")); break;
    case EGtPlaylists: aName.Copy(_L("Playlists")); break;
    case EGtHires:
        aName.Copy(_L("Hi-Res"));
        aSub.Format(iHiresN == 1 ? _L("%d song") : _L("%d songs"), iHiresN);
        return;
    case EGtDownloads: aName.Copy(_L("Downloads")); return;
    case EGtFolders: aName.Copy(_L("Folders")); break;
    case EGtLangs: aName.Copy(_L("Languages")); break;
    default: return;
        }
    CUiPage* p = iPivots[KTilePivot[aI]];           // made one by one while nothing moves
    if (p) aSub.Num(p->OwnCount());
    }

void CUiView::OpenTile(TInt aI)
    {
    if (aI < 0 || aI >= EGtCount) return;
    if (KTilePivot[aI] >= 0)
        {
        if (iGpuLib) return;
        iPivot = KTilePivot[aI];
        OpenLibrary();
        return;
        }
    iModel.UiAction(EActLib, aI == EGtVideos ? ELibVideos : ELibDownloads, NULL);
    }

void CUiView::PivotOn(TInt aI)
    {
    iPivot = aI;
    if (PivotPage(aI)) PivotPage(aI)->Activated();
    }

void CUiView::FillPivotL(TInt aI)
    {
    TUiPerf perf("library list", aI);
    RPointerArray<CUiItem> items;
    CleanupStack::PushL(TCleanupItem(DestroyItems, &items));
    TBuf<160> empty;
    iModel.LibraryItemsL(aI == EPvHires ? HiresPivot() : aI, aI == EPvHires, items, empty);
    if (!iPivots[aI])
        {
        iPivots[aI] = CUiPage::NewL(*this, EPageList);
        iPivots[aI]->SetKey(KListKeyPivot + aI);
        }
    CUiPage* p = iPivots[aI];
    p->SetEmptyL(empty);
    p->ResetItems();
    while (items.Count())
        {
        p->AdoptItemL(items[0]);
        items.Remove(0);
        }
    CleanupStack::PopAndDestroy();          // items (empty now)
    iPivotOld[aI] = EFalse;
    p->Rebuild();
    }

// one waiting list at a time, the one on the screen first
TBool CUiView::GpuIdle()
    {
    for (TInt k = 0; k < EPvYouTube; k++)
        {
        TInt i = (iPivot + k) % EPvYouTube;
        if (!iPivotOld[i]) continue;
        TRAPD(err, FillPivotL(i));
        if (err != KErrNone) { UiLog(_L("library: list %d failed %d"), i, err); iPivotOld[i] = EFalse; }
        return ETrue;
        }
    return EFalse;
    }

void CUiView::GpuGone(MGpuPage* aPage)
    {
    for (TInt i = 0; i < iLeaving.Count(); i++)
        if (static_cast<MGpuPage*>(iLeaving[i]) == aPage)
            {
            delete iLeaving[i];
            iLeaving.Remove(i);
            return;
            }
    }

TBool CUiView::HostSelect(const CUiItem* aItem, TBool aDo)
    {
    CUiPage* p = GpuOn() && !iGpu->Ui()->PlayerOpen() ? GpuTop() : NULL;
    return p && aItem && p->SelectItem(aItem, aDo);
    }

// a song's artist: on the phone its songs, else a search for artists
void CUiView::OpenArtist(const CUiItem* aItem)
    {
    if (!aItem || !aItem->iArtist->Length()) return;
    HBufC* name = aItem->iArtist->Alloc();              // aItem may go when a page opens
    if (!name) return;
    TBool local = aItem->iId->Left(4) == _L8("loc:");
    TRAPD(err,
        if (local)
            {
            HBufC8* id = HBufC8::NewLC(name->Length() * 3 + 6);
            id->Des().Copy(_L8("lx:a:"));
            HBufC8* u = CnvUtfConverter::ConvertFromUnicodeToUtf8L(*name);
            id->Des().Append(*u);
            delete u;
            id->Des().Append('\0');
            CUiItem* it = CUiItem::NewL(EKindArtist, (const char*)id->Ptr(), NULL, NULL, NULL, NULL, NULL, 0);
            CleanupStack::PushL(it);
            delete it->iTitle;
            it->iTitle = NULL;
            it->iTitle = name->AllocL();
            iModel.UiAction(EActOpen, 0, it);
            CleanupStack::PopAndDestroy(2);     // it, id
            }
        else if (iModel.Setting(ESetOfflineMode)) HostToast(_L("Offline mode is on"));
        else
            {
            CUiPage* p = CUiPage::NewL(*this, EPageSearch);
            CleanupStack::PushL(p);
            TUiAction a;
            a.iType = EActFilter;
            a.iArg = 3;                         // artists
            p->HandleAction(a);
            p->SetQueryL(*name);
            CleanupStack::Pop(p);
            PushL(p);
            });
    if (err != KErrNone) UiLog(_L("artist failed %d"), err);
    delete name;
    }

void CUiView::GpuDo(TInt aWhat, TInt aArg, const CUiItem* aItem)
    {
    TUiAction a;
    switch (aWhat)
        {
    case EGpuLibrary: OpenTiles(ETrue); break;
    case EGpuTile: OpenTile(aArg); break;
    case EGpuSearch:
        a.iType = EActSearch;
        DoAction(a);
        break;
    case EGpuAv: iModel.UiAction(EActAvMode, aArg, NULL); break;
    case EGpuOpen: a.iType = EActOpen; a.iItem = aItem; DoAction(a); break;
    case EGpuBack: Back(); break;
    case EGpuMode: iModel.UiAction(EActOffline, 0, NULL); break;
    case EGpuAppMenu: iModel.UiAction(EActAppMenu, 0, NULL); break;
    case EGpuArtist: OpenArtist(aItem); break;
    default: break;
        }
    }

void CUiView::ThumbReady(const TDesC8& aUrl)
    {
    HB_STAGE("thumb ready");
    for (TInt i = 0; i < ETabCount; i++) iRoots[i]->ThumbReady(aUrl);
    if (iOfflineHome) iOfflineHome->ThumbReady(aUrl);
    for (TInt i = 0; i < iStack.Count(); i++) iStack[i]->ThumbReady(aUrl);
    iPlayer->ThumbReady(aUrl);
    const CUiItem* cur = iModel.Current();
    if (cur && *cur->iThumb == aUrl) iBottomDirty = ETrue;
    Redraw();
    }
