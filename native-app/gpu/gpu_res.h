// gpu_res: what the GPU screens draw with. CGpuWorker (a job on its own thread), CCovers (album
// pictures as textures), CGpuText (letters in one atlas texture, kept on disk between starts).
// Everything slow runs on the workers; the drawing thread only copies finished pixels to the GPU.
#ifndef GPU_RES_H
#define GPU_RES_H
#include <e32base.h>
#include <f32file.h>
#include <fbs.h>
#include <bitdev.h>
#include <bitstd.h>
#include "gl2d.h"
#include "gpu_if.h"

class MGpuKick { public: virtual void Kick() = 0; };       // draw a frame soon

class CGpuJob
    {
public:
    virtual void WorkL(RFs& aFs) = 0;       // on the worker
    virtual void EndWork() {}               // on the worker, before it ends
    virtual void Done(TInt aErr) = 0;       // on the drawing thread
    };

class CGpuWorker : public CActive
    {
public:
    static CGpuWorker* NewL(CGpuJob& aJob, const TDesC& aName);
    ~CGpuWorker();
    void Go();                              // not while IsActive()
private:
    CGpuWorker(CGpuJob& aJob) : CActive(EPriorityLow), iJob(aJob) { CActiveScheduler::Add(this); }
    void ConstructL(const TDesC& aName);
    void RunL() { iJob.Done(iStatus.Int()); }
    void DoCancel() {}                      // CActive::Cancel waits for the running job
    static TInt Main(TAny* aSelf);
    void LoopL();
    CGpuJob& iJob;
    RSemaphore iGo;
    RThread iUi, iThread;
    TBool iStarted, iQuit;
    };

// ------------------------------------------------------------------ covers
class CCover : public CBase
    {
public:
    ~CCover() { delete iId; Drop(); }
    void Drop();
    enum { EIdle = 0, EWaiting, EReady, EFailed };
    HBufC8* iId;
    TInt iState;
    GLuint iTex, iSmall, iBack;             // the picture, 48 x 48 for rows, 16 x 16 blurred for the player's page
    TUint32 iTint;
    TReal32 iFade;                          // 0..1 since it arrived
    TUint32 iUse;
    TInt64 iAsked;
    };

class CCovers : public CBase, public CGpuJob
    {
public:
    static CCovers* NewL(MGpuHost& aHost, MGpuKick& aKick);
    ~CCovers();
    // the entry for this cover; aWant: load it (the first one wanted in a frame goes first)
    CCover* Get(const TDesC8& aId, TBool aWant);
    // end of a frame: start one load, forget old covers. aVideo: a video is up, keep few: the
    // phone's video decoder needs the graphics memory (it prepares with -12017 without it)
    void Pump(TInt64 aNow, TBool aVideo);
    void Arrived(const TDesC8& aId);        // its file is on the phone now
    TBool Step(TReal32 aDt);                // fades; ETrue while one runs
    TBool Busy() const { return iWorker->IsActive(); }
private:
    CCovers(MGpuHost& aHost, MGpuKick& aKick) : iHost(aHost), iKick(aKick) {}
    void WorkL(RFs& aFs);
    void Done(TInt aErr);
    void DecodeL(RFs& aFs);
    CCover* Find(const TDesC8& aId);
    enum { KKeep = 48, KKeepVideo = 8 };
    MGpuHost& iHost;
    MGpuKick& iKick;
    CGpuWorker* iWorker;
    RPointerArray<CCover> iAll;
    TUint32 iClock, iFrame;                 // iFrame: iClock at the end of the last frame
    CCover* iWant;
    CCover* iLoading;
    // the job
    TFileName iFile, iSong;
    TUint16* iBits;
    TInt iSide;                             // of the square picture in iBits
    TUint32 iTint;
    TUint16 iSmall[48 * 48];
    TUint8 iBack[16 * 16 * 3];
    };

// ------------------------------------------------------------------ text
enum TGpuFont { EFTitle = 0, EFSub, EFRow, EFRowB, EFTiny, EFLyric, EFHead, EFontCount };

class CGpuText : public CBase, public CGpuJob
    {
public:
    static CGpuText* NewL(MGpuHost& aHost, MGpuKick& aKick, CGl2d& aGl);
    ~CGpuText();
    enum { ELeft = 0, ECentre, ERight };
    // one line, its middle at aCy; longer than aMaxW (0: no limit): cut with an ellipsis
    void Draw(TInt aFont, const TDesC& aText, TReal32 aX, TReal32 aCy, TUint32 aRgb, TReal32 aAlpha,
              TReal32 aMaxW = 0, TInt aAlign = ELeft);
    TReal32 Width(TInt aFont, const TDesC& aText);
    // how many characters fit in aMaxW, broken at a space where possible
    TInt Break(TInt aFont, const TDesC& aText, TReal32 aMaxW);
    void Icon(TInt aIcon, TInt aSize, TReal32 aCx, TReal32 aCy, TUint32 aRgb, TReal32 aAlpha, TReal32 aScale = 1);
    void Pump();                            // end of a frame: have missing letters drawn
    TBool Missing() const { return iWantN > 0 || iWorker->IsActive(); }
    TInt Gen() const { return iGen; }       // changes when letters arrive (widths may differ)
private:
    struct TGlyph { TUint32 iKey; TInt16 iX, iY, iW, iH, iAdv; TInt16 iState; };   // state 0 free, 1 asked for, 2 there
    struct TRec { TUint32 iKey; TInt16 iW, iH, iAdv, iPad; };                      // + iW * iH bytes, filled up to 4
    enum { KSlots = 4096, KAtlas = 1024, KWants = 16, KVtx = 6 * 96 };
    CGpuText(MGpuHost& aHost, MGpuKick& aKick, CGl2d& aGl) : iHost(aHost), iKick(aKick), iGl(aGl) {}
    void WorkL(RFs& aFs);
    void EndWork();
    void Done(TInt aErr);
    void StartWorkL(RFs& aFs);
    void RenderL(TUint32 aKey, const TDesC& aText, TInt aFont, TBool aPhone);
    TGlyph* Slot(TUint32 aKey);
    TGlyph* Want(TUint32 aKey, const TDesC& aText);
    TGlyph* Letter(TInt aFont, TUint aChar);
    static TBool Shaped(const TDesC& aText);
    static TUint32 LineKey(TInt aFont, const TDesC& aText);
    TBool Put(TUint32 aKey, const TUint8* aBits, TInt aW, TInt aH, TInt aAdv);
    void Clear();
    void Add(const TGlyph& aG, TReal32 aX, TReal32 aY, TReal32 aW, TReal32 aH, TReal32 aShow, const TReal32* aCol);
    void Flush();

    MGpuHost& iHost;
    MGpuKick& iKick;
    CGl2d& iGl;
    CGpuWorker* iWorker;
    TGlyph iTab[KSlots];
    TInt iUsed;
    GLuint iTex;
    TInt iPenX, iPenY, iRowH;
    TInt iGen;
    TInt iWarm;                             // letters drawn ahead of need so far
    TGlVtx iVtx[KVtx];
    TInt iVn;
    // the job
    TUint32 iWantKey[KWants];
    HBufC* iWantText[KWants];
    TInt iWantN;
    TUint32 iJobKey[KWants];
    HBufC* iJobText[KWants];
    TInt iJobN;
    TBool iFirst;                           // the first job loads the letters kept on disk
    HBufC8* iOut;
    // the worker's own
    CFbsBitmap* iBmp;
    CFbsBitmapDevice* iDev;
    CFbsBitGc* iGc;
    CFbsTypefaceStore* iStore;
    CFont* iFonts[EFontCount][2];           // 0 Pure (when there), 1 the phone's
    TInt iFontId[2];
    TBool iPure;
    RFile iDisk;
    TBool iDiskOk;
    };
#endif
