// classic_if: what retroytmn.exe and retroytmcl.dll (Symbian Classic) know of each other. The DLL is
// built with the Belle SDK: only plain types, the UI model's own and base classes both SDKs have cross
// here. The DLL links nothing of the exe: it calls virtual functions and reads data members.
#ifndef CLASSIC_IF_H
#define CLASSIC_IF_H
#include <e32base.h>
#include "ui_model.h"
class CEikAppUi;
class CFbsBitmap;
class MUiThumbsObserver;

class MClassicHost
    {
public:
    virtual TInt ClassicStyle() = 0;                // yt::UiStyle saved for the next start
    virtual TInt ClassicSetStyle(TInt aStyle) = 0;  // saves it
    virtual void ClassicLog(const TDesC& aText) = 0;
    // the model both interfaces share (player, network, library, settings): made here, owned by the exe
    virtual MUiModel& ClassicModelL(MUiModelObserver& aObs, MUiHost& aHost, MUiThumbsObserver& aCovers) = 0;
    virtual void ClassicStartL() = 0;               // once the screens are there: it may open pages
    virtual void ClassicStop() = 0;                 // deletes the model (saves the position in the song)
    virtual void ClassicExiting() = 0;              // the exit begins: it ends the process if that hangs
    virtual void ClassicForeground(TBool aOn) = 0;
    // a square cover, still the exe's; NULL: not there (yet), ThumbReady follows when it comes
    virtual CFbsBitmap* ClassicCover(const TDesC8& aUrl, TInt aSize) = 0;
    virtual CUiItem* ClassicCloneL(const CUiItem& aItem) = 0;
    };

// ordinal 1: the app UI, not yet constructed (the framework does that)
typedef CEikAppUi* (*TClassicUiNewL)(MClassicHost& aHost);
#endif
