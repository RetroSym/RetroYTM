// app: see app.h
#include <eikstart.h>
#include <eikenv.h>
#include <eikbtgpc.h>
#include <avkon.hrh>
#include <aknutils.h>
#include "app.h"
#include "app.hrh"
#include "ui_view.h"
#include "ui_fakemodel.h"
#include "ui_thumbs.h"
#include "ui_log.h"
#include "real_model.h"

// CAknAppUiBase::EAknTouchCompatibleFlag of S60 5.0+ (not in the 3.2 SDK):
// without it Symbian^3/Belle may run the app in touch compatibility mode.
const TInt KAknTouchCompatibleFlag = 0x00800000;

CApaDocument* CYtmApplication::CreateDocumentL() { return new (ELeave) CYtmDocument(*this); }
TUid CYtmApplication::AppDllUid() const { return KUidRetroYtmN; }
CEikAppUi* CYtmDocument::CreateAppUiL() { return new (ELeave) CYtmAppUi; }

void CYtmAppUi::ConstructL()
    {
    BaseConstructL(EAknEnableSkin | EAppOrientationPortrait | KAknTouchCompatibleFlag);
    UiLogOpen();
    TBuf<16> ver;
    ver.Copy(_L8(RYTMN_VERSION));
    UiLog(_L("RetroYTM native %S start"), &ver);
    if (StatusPane()) StatusPane()->MakeVisible(EFalse);
    if (Cba()) Cba()->MakeVisible(EFalse);
    RFs& fs = iEikonEnv->FsSession();
    TEntry e;
    TBool fake = fs.Entry(KFakeUiFlag, e) == KErrNone;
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
        iReal = CRealModel::NewL(fs);
        iView = CUiView::NewL(*iReal, iReal, fs);
        iReal->SetThumbs(&iView->Thumbs());
        iReal->StartL();
        }
    AddToStackL(iView);
    if (fake) iView->ShowBenchL();
    }

CYtmAppUi::~CYtmAppUi()
    {
    if (iView) RemoveFromStack(iView);
    delete iView;           // first: it unhooks itself from the model
    delete iThumbSource;
    delete iModel;
    delete iReal;
    UiLog(_L("exit"));
    UiLogClose();
    }

void CYtmAppUi::HandleCommandL(TInt aCommand)
    {
    switch (aCommand)
        {
    case EEikCmdExit:
    case EAknSoftkeyExit:
    case EAknCmdExit:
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
    // music keeps playing in the background / with the screen off: only drawing pauses
    if (iReal) iReal->SetForeground(aForeground);
    if (aForeground && iView) iView->DrawNow();
    }

LOCAL_C CApaApplication* NewApplication() { return new CYtmApplication; }
GLDEF_C TInt E32Main() { return EikStart::RunApplication(NewApplication); }
