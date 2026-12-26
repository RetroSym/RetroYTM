// flow: GPU cover flow test app for the 808 (step 1 of the Overflow-style RetroYTM).
// Reads E:\flowtest.txt (one album per line: cover hashes, title, artist, songs; tab separated)
// and RetroYTM's cover cache. Writes frame times to E:\flowtest-log.txt.
#ifndef FLOW_H
#define FLOW_H
#include <aknapp.h>
#include <akndoc.h>
#include <aknappui.h>
#include <coecntrl.h>
#include <f32file.h>
#include <imageconversion.h>
#include <sensrvchannel.h>
#include <sensrvdatalistener.h>
#include "gl2d.h"

const TInt KSongs = 4;

class CAlbum : public CBase
    {
public:
    ~CAlbum() { delete iTitle; delete iArtist; for (TInt i = 0; i < KSongs; i++) delete iSong[i]; }
    TUint32 iHash[3];
    TInt iHashes;
    HBufC* iTitle;
    HBufC* iArtist;
    HBufC* iSong[KSongs];
    // the cover on the GPU
    GLuint iTex;
    TInt iTw, iTh;          // texture size
    TInt iSide;             // the square to show (bars left out)
    void CropOf(TReal32& aSu, TReal32& aSv, TReal32& aOu) const
        {
        aSu = (TReal32)iSide / iTw; aSv = (TReal32)iSide / iTh;
        aOu = (TReal32)(iTw - iSide) / 2 / iTw;
        }
    TUint32 iTint;
    TBool iFailed;
    TReal32 iFade;          // 0..1: the picture fades in once it is loaded
    // text pictures: 0 flow, 1 album page
    GLuint iText[2];
    TInt iTextH;
    TInt iTextTurn;         // the layout iText was made for
    };

class CFlowView;

// what the drawing thread and the cover thread share: the drawing thread writes it before
// iGo, the cover thread before it completes iDone, so they never touch it at the same time
struct TCoverJob
    {
    RSemaphore iGo;
    RThread iUi;
    TRequestStatus* iDone;
    TBool iQuit;
    TUint32 iHash[3];
    TInt iHashes;
    TUint16* iBits;         // result, freed by the drawing thread
    TSize iSize;
    TInt iSide;
    TUint32 iTint;
    };

// loads one cover at a time
class CCoverLoader : public CActive
    {
public:
    CCoverLoader(CFlowView& aView) : CActive(EPriorityLow), iView(aView) { CActiveScheduler::Add(this); }
    void StartL();
    ~CCoverLoader();
    void Load(CAlbum* aAlbum);
private:
    void RunL();
    void DoCancel() {}      // CActive::Cancel waits until the cover thread is done
    CFlowView& iView;
    CAlbum* iAlbum;
    RThread iThread;
    TBool iStarted;
    TCoverJob iJob;
    };

// draws while something moves; runs below touch events and above idle work
class CFrames : public CActive
    {
public:
    CFrames(CFlowView& aView) : CActive(EPriorityLow), iView(aView) { CActiveScheduler::Add(this); }
    ~CFrames() { Cancel(); }
    void Kick();
private:
    void RunL();
    void DoCancel() {}
    CFlowView& iView;
    };

class CFlowView : public CCoeControl, public MSensrvDataListener
    {
public:
    static CFlowView* NewL();
    ~CFlowView();
    TBool Frame();                       // ETrue: something still moves
    void CoverLoaded();
    void SetForeground(TBool aOn);
    TBool Back();                        // EFalse: nothing to go back to
private:
    void ConstructL();
    void ReadAlbumsL(RFs& aFs);
    void StartSensorL();
    void Draw(const TRect&) const {}
    void HandlePointerEventL(const TPointerEvent& aEvent);
    void DataReceived(CSensrvChannel& aChannel, TInt aCount, TInt aLost);
    void DataError(CSensrvChannel&, TSensrvErrorSeverity) {}
    void GetDataListenerInterfaceL(TUid, TAny*& aI) { aI = NULL; }
    void Layout();
    void Cover(TInt aI, TReal32 aD, TReal32 aOpen);
    void FlatCover(CAlbum& aA, TReal32 x, TReal32 y, TReal32 s, TReal32 aR);
    void Face(CAlbum& aA, const TReal32* aX, const TReal32* aSc, TReal32 aTop, TReal32 aBottom, TReal32 aLight, TBool aMirror);
    void TextBlock(CAlbum& aA, TInt aKind, TReal32 aAlpha, TReal32 aDy);
    void MakeTextL(CAlbum& aA, TInt aKind);
    void Upkeep();                       // one slow job a frame: a text picture, a cover, freeing old ones
    TInt Near() const;
    void Stats(TInt64 aNow, TInt64 aDrawUs, TBool aMoving);

    RPointerArray<CAlbum> iAlbums;
    CGl2d* iGl;
    CFrames* iFrames;
    CCoverLoader* iLoader;
    CSensrvChannel* iSensor;
    CFbsBitmap* iTextBmp;
    CFbsBitmapDevice* iTextDev;
    CFbsBitGc* iTextGc;
    CFont* iFont[4];                     // big bold, small, row, row bold
    TInt iFontId[2];
    TBool iFg;
    TInt iTurn, iWantTurn;
    TReal32 iTurnFade;                   // 0..1: fades in after a turn
    // flow geometry (layout pixels)
    TReal32 iCx, iCy, iSize;
    TReal32 iAx, iAy, iAs;               // the cover on the album page
    // position: covers, springs to iTarget when the finger is up
    TReal32 iPos, iVel, iTarget;
    TReal32 iOpen, iOpenVel, iOpenTo;    // album page 0..1
    TReal32 iPress;                      // 0..1 pressed look of the centre cover
    TBool iPressed;
    // touch
    TBool iDown, iDrag;
    TPoint iDownPt;
    TReal32 iDownPos;
    TInt64 iTrailT[6];
    TInt iTrailX[6];
    TInt iTrail;
    TInt64 iLast;
    // frame statistics
    TInt iStN, iStSlow;
    TInt64 iStStart, iStWorst, iStDraw, iStDrawWorst;
    };
#endif
