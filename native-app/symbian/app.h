// app: Avkon application shell for RetroYTM native (UID 0xE7A3D505).
// Full screen (no status pane, no softkeys), touch compatible. Portrait on a portrait
// phone (808), automatic rotation on a landscape one (E6); a setting changes it.
// Runs on CRealModel (service + player); with the UI test flag file it runs on
// CUiFakeModel + the stub thumbnails and opens the scroll test.
#ifndef APP_H
#define APP_H
#include <aknapp.h>
#include <akndoc.h>
#include <aknappui.h>
#include "chooser.h"
#include "classic_if.h"

const TUid KUidRetroYtmN = { 0xE7A3D505 };

// screen rotation setting (CSettings::iRotation): 0 auto, 1 portrait, 2 landscape,
// -1 = the device default: auto on a landscape screen (Nokia E6), portrait otherwise
TInt YtmRotationDefault();
void YtmApplyRotation(TInt aSetting);
class CUiView;
class CStyleChooser;
class CUiFakeModel;
class CUiStubThumbSource;
class CRealModel;

class CYtmApplication : public CAknApplication
    {
private:
    CApaDocument* CreateDocumentL();
    TUid AppDllUid() const;
    };

class CUiThumbs;
class CYtmDocument : public CAknDocument, public MClassicHost
    {
public:
    CYtmDocument(CEikApplication& aApp) : CAknDocument(aApp) {}
    ~CYtmDocument() { ClassicStop(); }
private:
    CEikAppUi* CreateAppUiL();      // Symbian Classic: the app UI of retroytmcl.dll, else CYtmAppUi
    TInt ClassicStyle();
    TInt ClassicSetStyle(TInt aStyle);
    void ClassicLog(const TDesC& aText);
    MUiModel& ClassicModelL(MUiModelObserver& aObs, MUiHost& aHost, MUiThumbsObserver& aCovers);
    void ClassicStartL();
    void ClassicStop();
    void ClassicExiting();
    void ClassicForeground(TBool aOn);
    CFbsBitmap* ClassicCover(const TDesC8& aUrl, TInt aSize);
    CUiItem* ClassicCloneL(const CUiItem& aItem);
    static TInt BeatCb(TAny* aSelf);
    CRealModel* iReal;              // Symbian Classic only: CYtmAppUi has its own
    CUiThumbs* iThumbs;
    CPeriodic* iBeat;
    RLibrary iClassic;              // never closed: the app UI's code is in it until the process ends
    };

class CYtmAppUi : public CAknAppUi, public MChooserObserver
    {
public:
    CYtmAppUi(TInt aStyle) : iStyle(aStyle) {}
    void ConstructL();
    void ConstructPartsL();
    ~CYtmAppUi();
private:
    void ChooserL();
    void StylePicked(TInt aStyle);
    static TInt PickedCb(TAny* aSelf);
    void PickedL();
    TRect ChooserRect();
    void HandleResourceChangeL(TInt aType);
    TInt iStyle;                    // yt::UiStyle; StyleAsk: the chooser first
    CStyleChooser* iChooser;
    CEikButtonGroupContainer* iChooserCba;      // the app has no softkeys of its own
    CAsyncCallBack* iPickedCb;
    void HandleCommandL(TInt aCommand);
    void HandleForegroundEventL(TBool aForeground);
    static TInt HeartbeatCb(TAny* aSelf);
    void Heartbeat();
    CPeriodic* iHb;                 // 1 s: "hb:" log line + watchdog beat
    TInt iHbN;
    TBool iFg;
    CRealModel* iReal;              // the app (default)
    CUiFakeModel* iModel;           // UI test mode (flag file, see real_model.h)
    CUiStubThumbSource* iThumbSource;
    CUiView* iView;
    };
#endif
