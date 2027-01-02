// The now-playing card for the Belle home screen widget.
// The app draws the card (cover, title, artist, playing or paused) into a PNG in C:\data\retroytm_widget\
// (card0.png / card1.png in turn, so the home screen reloads it) and tells the widget's small helper
// (retroytmw.exe, widget/) through a Publish & Subscribe key; the helper publishes the picture with
// Belle's HsWidgetPublisher, the way RetroBattery does. If the helper is not installed, nothing is drawn.
#ifndef HSCARD_H
#define HSCARD_H

#include <e32base.h>
#include <f32file.h>

class CFbsBitmap;
class CUiCanvas;
class CUiFonts;
class CImageEncoder;

const TUint32 KHsCardCat = 0xE7A3D505;   // the app's SID (only it can write the key)
const TUint32 KHsCardKey = 0x57;         // int: the number of the newest card; even = card0, odd = card1
_LIT(KHsCardDir, "C:\\data\\retroytm_widget\\");

enum THsCardState { EHsIdle = 0, EHsPlaying, EHsPaused, EHsLoading };

class CHsCard : public CActive
    {
public:
    static CHsCard* NewL(RFs& aFs);
    ~CHsCard();
    TBool On() const { return iOn; }
    // the song shown; aCover may be NULL (copied, need not outlive the call); aTint 0 = plain
    void Update(const TDesC& aTitle, const TDesC& aArtist, THsCardState aState,
                const CFbsBitmap* aCover, TUint32 aTint);
    void Closing();                  // the app exits: a last card that says Stopped (drawn at once)
    static TInt Width() { return 312; }
    static TInt Height() { return 82; }
    static TInt CoverSize() { return 66; }
private:
    CHsCard(RFs& aFs);
    void ConstructL();
    void RunL();
    void DoCancel();
    TInt RunError(TInt aErr);
    void Schedule();
    void RenderL(TBool aWait = EFalse);
    void Published();
    enum TStage { EIdle, EWait, EEncode };
    RFs& iFs;
    TBool iOn;
    TStage iStage;
    RTimer iTimer;
    CUiCanvas* iCanvas;          // 32-bit drawing
    CFbsBitmap* iOut;            // 24-bit copy for the PNG encoder
    CUiFonts* iFonts;
    CImageEncoder* iEnc;
    CFbsBitmap* iCover;          // CoverSize() square, or NULL
    HBufC* iTitle;
    HBufC* iArtist;
    THsCardState iState;
    TUint32 iTint;
    TUint32 iSig, iDrawnSig;     // what is asked / what was drawn last
    TInt iSeq;                   // cards written
    };

#endif
