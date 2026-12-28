// app: see app.h
#include <eikstart.h>
#include <eikenv.h>
#include <eikbtgpc.h>
#include <avkon.hrh>
#include <aknutils.h>
#include <hal.h>
#include "app.h"
#include "app.hrh"
#include "ui_view.h"
#include "ui_fakemodel.h"
#include "ui_thumbs.h"
#include "ui_log.h"
#include "real_model.h"
#include "settings.h"
#include "uistyle.h"
#include "log.h"
#include <basched.h>
#include <apgcli.h>
#include <apacmdln.h>
#include <akntitle.h>
#include <retroytmn.rsg>

// CAknAppUiBase::EAknTouchCompatibleFlag of S60 5.0+ (not in the 3.2 SDK):
// without it Symbian^3/Belle may run the app in touch compatibility mode.
const TInt KAknTouchCompatibleFlag = 0x00800000;
_LIT(KNoThumbsFlag, "E:\\Data\\RetroYTMN\\nothumbs.txt");   // debug: no thumbnails at all

CApaDocument* CYtmApplication::CreateDocumentL() { return new (ELeave) CYtmDocument(*this); }
TUid CYtmApplication::AppDllUid() const { return KUidRetroYtmN; }

static void YtmSetClassic();

CEikAppUi* CYtmDocument::CreateAppUiL()
    {
    RFs& fs = CEikonEnv::Static()->FsSession();
    TInt style = YtUiStyle(fs);
    if (style == yt::StyleClassic)
        {
        UiLogOpen();
        TInt err = iClassic.Load(_L("retroytmcl.dll"));
        TClassicUiNewL make = err == KErrNone ? (TClassicUiNewL)iClassic.Lookup(1) : NULL;
        if (make) { YtmSetClassic(); return make(*this); }
        UiLog(_L("classic: cannot load %d, Modern instead"), err);     // a phone without Belle's controls
        }
    return new (ELeave) CYtmAppUi(style);
    }

TInt CYtmDocument::ClassicStyle() { return YtUiStyle(CEikonEnv::Static()->FsSession()); }
TInt CYtmDocument::ClassicSetStyle(TInt aStyle) { return YtSetUiStyle(CEikonEnv::Static()->FsSession(), aStyle); }
void CYtmDocument::ClassicLog(const TDesC& aText) { UiLog(_L("%S"), &aText); }

// ------------------------------------------------------------------ the shared model, for Symbian Classic
MUiModel& CYtmDocument::ClassicModelL(MUiModelObserver& aObs, MUiHost& aHost, MUiThumbsObserver& aCovers)
    {
    RFs& fs = CEikonEnv::Static()->FsSession();
    iReal = CRealModel::NewL(fs);
    iThumbs = CUiThumbs::NewL(fs, aCovers, EColor16MU);
    iThumbs->SetSource(iReal);
    iReal->SetThumbs(iThumbs);
    iReal->SetObserver(&aObs);
    iReal->SetHost(&aHost);
    return *iReal;
    }

void CYtmDocument::ClassicStartL()
    {
    iReal->StartL();
    iBeat = CPeriodic::NewL(CActive::EPriorityStandard);
    iBeat->Start(1000000, 1000000, TCallBack(BeatCb, this));
    UiWatchdogStart();
    HB_STAGE("started");
    }

TInt CYtmDocument::BeatCb(TAny* aSelf)
    {
    gHbBeat++;
    static_cast<CYtmDocument*>(aSelf)->iReal->NetIdleTick();
    return 0;
    }

// from the destructor of its app UI: nothing of it may be called any more
void CYtmDocument::ClassicStop()
    {
    if (!iReal && !iThumbs) return;
    delete iBeat;
    iBeat = NULL;
    UiWatchdogStop();
    if (iReal)
        {
        iReal->SetObserver(NULL);
        iReal->SetHost(NULL);
        iReal->SetThumbs(NULL);
        }
    delete iThumbs;
    iThumbs = NULL;
    delete iReal;
    iReal = NULL;
    }

static void StartExitKiller();
void CYtmDocument::ClassicExiting() { StartExitKiller(); }
void CYtmDocument::ClassicForeground(TBool aOn) { if (iReal) iReal->SetForeground(aOn); }
CFbsBitmap* CYtmDocument::ClassicCover(const TDesC8& aUrl, TInt aSize) { return iThumbs ? iThumbs->Get(aUrl, aSize) : NULL; }
CUiItem* CYtmDocument::ClassicCloneL(const CUiItem& aItem) { return aItem.CloneL(); }

// the display's own shape (HAL: not turned by the window server), screen size if HAL has none
static TBool NaturalLandscape(TInt& aW, TInt& aH)
    {
    aW = 0; aH = 0;
    if (HAL::Get(HALData::EDisplayXPixels, aW) != KErrNone || HAL::Get(HALData::EDisplayYPixels, aH) != KErrNone ||
        aW <= 0 || aH <= 0)
        {
        TSize s = CCoeEnv::Static()->ScreenDevice()->SizeInPixels();
        aW = s.iWidth; aH = s.iHeight;
        }
    return aW > aH;
    }

static TBool gClassic = EFalse;
static void YtmSetClassic() { gClassic = ETrue; }

TInt YtmRotationDefault()
    {
    if (gClassic) return 0;             // turns with the phone, as its own apps do
    TInt w, h;
    return NaturalLandscape(w, h) ? 0 : 1;
    }

void YtmApplyRotation(TInt aSetting)
    {
    TInt r = (aSetting < 0 || aSetting > 2) ? YtmRotationDefault() : aSetting;
    CAknAppUi* ui = static_cast<CAknAppUi*>(CEikonEnv::Static()->EikAppUi());
    if (!ui) return;
    CAknAppUiBase::TAppUiOrientation o = r == 1 ? CAknAppUiBase::EAppUiOrientationPortrait :
        (r == 2 ? CAknAppUiBase::EAppUiOrientationLandscape : CAknAppUiBase::EAppUiOrientationAutomatic);
    if (ui->Orientation() == o) return;
    TRAPD(err, ui->SetOrientationL(o));
    UiLog(_L("rotation: setting %d, orientation %d (err %d)"), aSetting, (TInt)o, err);
    }

void CYtmAppUi::ConstructL()
    {
    // the 808 (portrait screen) starts locked to portrait as before; the E6 (landscape
    // screen) rotates freely. A saved choice is applied when the model starts.
    TInt dw, dh;
    TBool land = NaturalLandscape(dw, dh);
    BaseConstructL(EAknEnableSkin | (land ? EAppOrientationAutomatic : EAppOrientationPortrait) | KAknTouchCompatibleFlag);
    UiLogOpen();
    TBuf<16> ver;
    ver.Copy(_L8(RYTMN_VERSION));
    UiLog(_L("RetroYTM %S start"), &ver);
    TPtrC how(land ? _L("auto rotation") : _L("portrait"));
    UiLog(_L("display %dx%d: %S by default"), dw, dh, &how);
    UiLog(_L("boot: appui base constructed"));
    TRAPD(err, ConstructPartsL());
    if (err != KErrNone)
        {
        // a leave here ends the app: say where (the last boot line) and with what
        UiLog(_L("boot: FAILED %d (the stage above did not finish)"), err);
        User::Leave(err);
        }
    UiLog(_L("boot: appui constructed"));
    }

void CYtmAppUi::ConstructPartsL()
    {
    RFs& fs = iEikonEnv->FsSession();
    TEntry e;
    TBool fake = fs.Entry(KFakeUiFlag, e) == KErrNone;
    if (iStyle == yt::StyleAsk && !fake) { ChooserL(); return; }        // PickedL comes back here
    // status pane stays visible (Belle drag-down status bar); the view fills ClientRect()
    if (Cba()) Cba()->MakeVisible(EFalse);
    if (fake)
        {
        UiLog(_L("UI test mode (fake model), once: the next start is the real app"));
        fs.Delete(KFakeUiFlag);
        iModel = CUiFakeModel::NewL();
        iThumbSource = CUiStubThumbSource::NewL(fs);
        iView = CUiView::NewL(*iModel, iThumbSource, fs);
        iThumbSource->SetThumbs(&iView->Thumbs());
        }
    else
        {
        UiLog(_L("boot: model construct"));
        iReal = CRealModel::NewL(fs);
        UiLog(_L("boot: view construct"));
        iView = CUiView::NewL(*iReal, iReal, fs);
        iReal->SetThumbs(&iView->Thumbs());
        if (fs.Entry(KNoThumbsFlag, e) == KErrNone)
            {
            UiLog(_L("thumbs: disabled (nothumbs.txt)"));
            iView->Thumbs().SetDisabled(ETrue);
            }
        UiLog(_L("boot: model start"));
        iReal->StartL();
        }
    UiLog(_L("boot: add view to stack"));
    AddToStackL(iView);
    // a saved rotation turned the screen before the view was on the stack: it was not told of it
    iView->SetRect(ClientRect());
    if (!fake) iView->StartGpu();
    if (fake) iView->ShowBenchL();
    iFg = ETrue;
    iHb = CPeriodic::NewL(CActive::EPriorityStandard);
    iHb->Start(1000000, 1000000, TCallBack(HeartbeatCb, this));
    UiWatchdogStart();
    HB_STAGE("started");
    }

// ------------------------------------------------------------------ first start: which interface
static TBool gStartAgain = EFalse;

void CYtmAppUi::ChooserL()
    {
    UiLog(_L("chooser: no interface picked yet"));
    iPickedCb = new (ELeave) CAsyncCallBack(TCallBack(PickedCb, this), CActive::EPriorityStandard);
    CAknTitlePane* t = static_cast<CAknTitlePane*>(StatusPane()->ControlL(TUid::Uid(EEikStatusPaneUidTitle)));
    t->SetTextL(_L("Choose the interface"));
    iChooserCba = CEikButtonGroupContainer::NewL(CEikButtonGroupContainer::ECba, CEikButtonGroupContainer::EHorizontal,
                                                 this, R_RYTMN_CBA_SELECT_EXIT);
    iChooserCba->SetBoundingRect(ApplicationRect());
    iChooserCba->ActivateL();
    iChooserCba->MakeVisible(ETrue);
    iChooserCba->DrawNow();
    UiLog(_L("chooser: softkeys at %d,%d %dx%d"), iChooserCba->Position().iX, iChooserCba->Position().iY,
          iChooserCba->Size().iWidth, iChooserCba->Size().iHeight);
    iChooser = CStyleChooser::NewL(ChooserRect(), this, *this);
    AddToStackL(iChooser);
    }

// what the softkeys at the bottom leave
TRect CYtmAppUi::ChooserRect()
    {
    TRect r = ClientRect();
    TInt top = iChooserCba->Position().iY;
    if (top > r.iTl.iY && top < r.iBr.iY) r.iBr.iY = top;
    return r;
    }

void CYtmAppUi::StylePicked(TInt aStyle)
    {
    iStyle = aStyle;
    iPickedCb->CallBack();              // not from inside the list's own event
    }

TInt CYtmAppUi::PickedCb(TAny* aSelf)
    {
    CYtmAppUi* self = static_cast<CYtmAppUi*>(aSelf);
    TRAPD(err, self->PickedL());
    if (err != KErrNone)
        {
        if (err != KLeaveExit) UiLog(_L("chooser: FAILED %d"), err);
        self->Exit();
        }
    return 0;
    }

void CYtmAppUi::PickedL()
    {
    TInt err = YtSetUiStyle(iEikonEnv->FsSession(), iStyle);
    UiLog(_L("chooser: interface %d, saved %d"), iStyle, err);
    if (iStyle == yt::StyleClassic)
        {
        // its toolbar needs an app UI made for views: close, and E32Main starts the app again with that one
        User::LeaveIfError(err);
        gStartAgain = ETrue;
        Exit();
        return;
        }
    RemoveFromStack(iChooser);
    delete iChooser;
    iChooser = NULL;
    delete iChooserCba;
    iChooserCba = NULL;
    static_cast<CAknTitlePane*>(StatusPane()->ControlL(TUid::Uid(EEikStatusPaneUidTitle)))->SetTextToDefaultL();
    ConstructPartsL();
    }

void CYtmAppUi::HandleResourceChangeL(TInt aType)
    {
    CAknAppUi::HandleResourceChangeL(aType);
    if (!iChooser) return;
    iChooser->HandleResourceChange(aType);
    if (aType == KEikDynamicLayoutVariantSwitch) iChooser->SetRect(ChooserRect());
    }

TInt CYtmAppUi::HeartbeatCb(TAny* aSelf)
    {
    static_cast<CYtmAppUi*>(aSelf)->Heartbeat();
    return 0;
    }

// hb: <frames> <pending net> <pending decodes> <stage> ... A heartbeat that stops = the UI
// thread is blocked (the watchdog thread then logs "wd: ... stuck"); idle/s far above 0 for
// long = background work that never ends.
void CYtmAppUi::Heartbeat()
    {
    gHbBeat++;
    iHbN++;
    if (iReal) iReal->NetIdleTick();
    if (iHbN % (iFg ? 10 : 30) != 0) return;   // log every 10 s (30 s in background): less card writes while music reads the card
    static TInt lastIdle = 0;
    TInt idle = gHbIdle - lastIdle;
    lastIdle = gHbIdle;
    TInt net = iReal ? iReal->NetPending() : 0;
    TInt dec = iView ? iView->Thumbs().PendingDecodes() : 0;
    TInt fetch = iView ? iView->Thumbs().Fetching() : 0;
    TBuf<40> st;
    st.Copy(TPtrC8((const TUint8*)gHbStage).Left(40));
    UiLog(_L("hb: %d %d %d %S idle %d thumbs fetching %d"), (TInt)gHbFrames, net, dec, &st, idle, fetch);
    }

CYtmAppUi::~CYtmAppUi()
    {
    delete iHb;
    delete iPickedCb;
    if (iChooser) RemoveFromStack(iChooser);
    delete iChooser;
    delete iChooserCba;
    UiWatchdogStop();
    if (iView) RemoveFromStack(iView);
    if (iReal) iReal->SetThumbs(NULL);   // the view owns the thumbs: do not call into them after it is gone
    delete iView;           // first: it unhooks itself from the model
    delete iThumbSource;
    delete iModel;
    delete iReal;
    UiLog(_L("exit (app ui destroyed)"));
    UiLogClose();
    }

// Exit safety net: shutdown can hang on a worker thread (a network start with no connection never
// returns), which leaves the app running with a frozen screen. This thread ends the process if
// the normal exit has not finished after 4 s; it dies with the process when exit works.
static TInt ExitKillerMain(TAny*)
    {
    User::After(4000000);
    RProcess().Kill(0);
    return KErrNone;
    }

static void StartExitKiller()
    {
    static TBool started = EFalse;
    if (started) return;
    started = ETrue;
    RThread t;
    TBuf<24> name;
    name.Format(_L("RetroYTMKill%x"), (TInt)User::FastCounter() & 0xffff);
    if (t.Create(name, ExitKillerMain, 0x1000, NULL, NULL, EOwnerProcess) != KErrNone) return;
    t.SetPriority(EPriorityMore);
    t.Resume();
    t.Close();
    }

void CYtmAppUi::HandleCommandL(TInt aCommand)
    {
    switch (aCommand)
        {
    case EAknSoftkeySelect:
        if (iChooser) iChooser->Pick();
        break;
    case EEikCmdExit:
    case EAknSoftkeyExit:
    case EAknCmdExit:
        UiLog(_L("exit requested"));
        StartExitKiller();
        Exit();
        break;
    default:
        break;
        }
    }

void CYtmAppUi::HandleForegroundEventL(TBool aForeground)
    {
    CAknAppUi::HandleForegroundEventL(aForeground);
    UiLog(_L("foreground %d"), aForeground);
    iFg = aForeground;
    // music keeps playing in the background / with the screen off: only drawing pauses
    if (iReal) iReal->SetForeground(aForeground);
    if (iView) iView->SetForeground(aForeground);
    }

LOCAL_C CApaApplication* NewApplication() { return new CYtmApplication; }

static void StartAgainL()
    {
    CApaCommandLine* cmd = CApaCommandLine::NewLC();
    cmd->SetExecutableNameL(RProcess().FileName());
    cmd->SetCommandL(EApaCommandRun);
    RApaLsSession ls;
    CleanupClosePushL(ls);
    User::LeaveIfError(ls.Connect());
    User::LeaveIfError(ls.StartApp(*cmd));
    CleanupStack::PopAndDestroy(2, cmd);
    }

GLDEF_C TInt E32Main()
    {
    TInt err = EikStart::RunApplication(NewApplication);
    if (gStartAgain)
        {
        // only now: a second copy started while this one still had its windows never came up
        CTrapCleanup* c = CTrapCleanup::New();
        TRAPD(e, StartAgainL());
        LogF("start again with the other interface: %d", e);
        delete c;
        }
    return err;
    }
