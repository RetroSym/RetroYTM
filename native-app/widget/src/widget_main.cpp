// retroytmw.exe: the helper behind RetroYTM's home screen widget (Nokia 808, Symbian Belle).
// RetroYTM draws the now-playing card into C:\data\retroytm_widget\card0.png / card1.png and bumps a
// Publish & Subscribe key (category = RetroYTM's SID); this helper publishes the newest card with
// Belle's HsWidgetPublisher ("wideimage" template, the way RetroBattery does) and opens RetroYTM
// when the card is tapped. No window, no menu; one copy runs.

#include <e32base.h>
#include <e32property.h>
#include <f32file.h>
#include <w32std.h>
#include <apgtask.h>
#include <apgcli.h>
#include <apacmdln.h>

#include "hsbridge.h"

const TUint32 KAppUid = 0xE7A3D505;        // RetroYTM (its SID is the key's category)
const TUint32 KCardKey = 0x57;
_LIT(KDir, "C:\\data\\retroytm_widget\\");
_LIT(KLog, "C:\\data\\retroytm_widget\\log.txt");
_LIT(KAppExe, "retroytmn.exe");

static void Log(const TDesC8& aText)
    {
    RFs fs;
    if (fs.Connect() != KErrNone) return;
    RFile f;
    TInt err = f.Open(fs, KLog, EFileWrite);
    TInt size = 0;
    if (err == KErrNone && f.Size(size) == KErrNone && size > 32768) { f.Close(); err = f.Replace(fs, KLog, EFileWrite); }
    else if (err == KErrNotFound) err = f.Create(fs, KLog, EFileWrite);
    if (err == KErrNone)
        {
        TInt pos = 0;
        f.Seek(ESeekEnd, pos);
        f.Write(aText.Left(200));
        f.Write(_L8("\n"));
        f.Close();
        }
    fs.Close();
    }

extern "C" void hs_log(const char* aText)
    {
    Log(TPtrC8((const TUint8*)aText, User::StringLength((const TUint8*)aText)));
    }

class CWidget : public CActive
    {
public:
    static CWidget* NewL();
    ~CWidget();
    void Event(TInt aEvent);
    void Item(const char* aItem, TInt aEvent);
private:
    CWidget();
    void ConstructL();
    void RunL();
    void DoCancel();
    TInt RunError(TInt aErr);
    void Publish();
    TBool CardPath(TDes& aPath);
    static TInt OpenCb(TAny* aSelf);
    void OpenApp();
    RProperty iKey;
    CAsyncCallBack* iOpen;      // taps are handled outside the publisher's callback
    };

static void OnEvent(int aEvent, void* aCtx) { static_cast<CWidget*>(aCtx)->Event(aEvent); }
static void OnItem(const char* aItem, int aEvent, void* aCtx) { static_cast<CWidget*>(aCtx)->Item(aItem, aEvent); }

CWidget::CWidget() : CActive(EPriorityStandard) { CActiveScheduler::Add(this); }

CWidget* CWidget::NewL()
    {
    CWidget* self = new (ELeave) CWidget;
    CleanupStack::PushL(self);
    self->ConstructL();
    CleanupStack::Pop(self);
    return self;
    }

void CWidget::ConstructL()
    {
    RFs fs;
    User::LeaveIfError(fs.Connect());
    fs.MkDirAll(KDir);
    fs.Close();
    Log(_L8("start"));
    iOpen = new (ELeave) CAsyncCallBack(TCallBack(OpenCb, this), CActive::EPriorityStandard);
    if (hs_init(OnEvent, OnItem, this) != 0)
        {
        Log(_L8("publisher create failed"));
        User::Leave(KErrGeneral);
        }
    // a key that RetroYTM has not defined yet (not run since the phone started) still completes
    // the subscription once it is defined and set
    User::LeaveIfError(iKey.Attach(TUid::Uid(KAppUid), KCardKey));
    iKey.Subscribe(iStatus);
    SetActive();
    Publish();                  // the last card, if there is one
    }

CWidget::~CWidget()
    {
    Cancel();
    iKey.Close();
    delete iOpen;
    hs_close();
    }

void CWidget::RunL()
    {
    TInt st = iStatus.Int();
    iKey.Subscribe(iStatus);
    SetActive();
    if (st == KErrNone) Publish();
    }

void CWidget::DoCancel() { iKey.Cancel(); }

TInt CWidget::RunError(TInt aErr)
    {
    TBuf8<32> b;
    b.Format(_L8("error %d"), aErr);
    Log(b);
    return KErrNone;
    }

// the newest card: the key says which; without it (RetroYTM not run since the phone started),
// the newer file
TBool CWidget::CardPath(TDes& aPath)
    {
    RFs fs;
    if (fs.Connect() != KErrNone) return EFalse;
    TInt n = -1;
    TInt v = 0;
    if (iKey.Get(v) == KErrNone && v > 0) n = v & 1;
    TTime t[2];
    TBool have[2];
    for (TInt i = 0; i < 2; i++)
        {
        aPath.Copy(KDir);
        aPath.AppendFormat(_L("card%d.png"), i);
        have[i] = fs.Modified(aPath, t[i]) == KErrNone;
        }
    fs.Close();
    if (n < 0 || !have[n]) n = have[0] && have[1] ? (t[1] > t[0] ? 1 : 0) : have[1] ? 1 : have[0] ? 0 : -1;
    if (n < 0) return EFalse;
    aPath.Copy(KDir);
    aPath.AppendFormat(_L("card%d.png"), n);
    return ETrue;
    }

void CWidget::Publish()
    {
    TFileName p;
    if (!CardPath(p)) { Log(_L8("no card yet")); return; }
    TBuf8<KMaxFileName + 1> p8;
    p8.Copy(p);
    TInt err = hs_publish_image((const char*)p8.PtrZ());
    if (err != 0)
        {
        TBuf8<32> b;
        b.Format(_L8("publish failed %d"), err);
        Log(b);
        }
    }

// Hs::IHsDataObserver::EEvent. 1 = added to the home screen (activate), 4 = the home screen reads
// again (resume): publish then (RetroBattery). A tap on the card: the number is logged, since the
// widget SDK's numbering is not confirmed on the phone; 6 should be "selected".
void CWidget::Event(TInt aEvent)
    {
    TBuf8<32> b;
    b.Format(_L8("hs event %d"), aEvent);
    Log(b);
    if (aEvent == 1 || aEvent == 4) Publish();
    else if (aEvent == 6) iOpen->CallBack();
    }

void CWidget::Item(const char* aItem, TInt aEvent)
    {
    TBuf8<64> b;
    b.Format(_L8("hs item %d "), aEvent);
    if (aItem) b.Append(TPtrC8((const TUint8*)aItem, User::StringLength((const TUint8*)aItem)).Left(32));
    Log(b);
    if (aEvent != 0) iOpen->CallBack();
    }

TInt CWidget::OpenCb(TAny* aSelf)
    {
    static_cast<CWidget*>(aSelf)->OpenApp();
    return 0;
    }

// RetroYTM to the front, or started
void CWidget::OpenApp()
    {
    RWsSession ws;
    if (ws.Connect() == KErrNone)
        {
        TApaTaskList tl(ws);
        TApaTask task = tl.FindApp(TUid::Uid(KAppUid));
        TBool found = task.Exists();
        if (found) task.BringToForeground();
        ws.Close();
        if (found) { Log(_L8("open: to front")); return; }
        }
    RApaLsSession ls;
    TInt err = ls.Connect();
    if (err == KErrNone)
        {
        CApaCommandLine* cl = NULL;
        TRAP(err, cl = CApaCommandLine::NewL());
        if (err == KErrNone)
            {
            TRAP(err, cl->SetExecutableNameL(KAppExe); cl->SetCommandL(EApaCommandRun));
            if (err == KErrNone) err = ls.StartApp(*cl);
            delete cl;
            }
        ls.Close();
        }
    TBuf8<32> b;
    b.Format(_L8("open: start %d"), err);
    Log(b);
    }

static void RunL()
    {
    CActiveScheduler* s = new (ELeave) CActiveScheduler;
    CleanupStack::PushL(s);
    CActiveScheduler::Install(s);
    CWidget* w = CWidget::NewL();
    CleanupStack::PushL(w);
    CActiveScheduler::Start();
    CleanupStack::PopAndDestroy(w);
    CleanupStack::PopAndDestroy(s);
    }

GLDEF_C TInt E32Main()
    {
    // one copy runs: RetroYTM starts this at every start
    RMutex m;
    if (m.CreateGlobal(_L("RetroYTMWidget")) != KErrNone) return KErrNone;
    CTrapCleanup* tc = CTrapCleanup::New();
    TRAPD(err, RunL());
    if (err != KErrNone)
        {
        TBuf8<32> b;
        b.Format(_L8("exit %d"), err);
        Log(b);
        }
    delete tc;
    m.Close();
    return err;
    }
