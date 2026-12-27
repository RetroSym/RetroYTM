// gpu_ui: the screens drawn by the graphics chip, after Overflow: album flow, album page, bottom
// bar, the player that slides up (cover / up next / related / lyrics), the menu sheet. Upright and
// turned. Every frame draws everything; what can be touched is noted while it is drawn (Hot).
#ifndef GPU_UI_H
#define GPU_UI_H
#include <coecntrl.h>
#include <badesca.h>
#include <sensrvchannel.h>
#include <sensrvdatalistener.h>
#include "gpu_res.h"
#include "gpu_math.h"

struct TScroll
    {
    TReal32 iPos, iVel, iMax, iTo;
    TBool iHeld, iAnim;
    void Reset() { iPos = iVel = 0; iHeld = iAnim = EFalse; }
    void To(TReal32 aTo) { iTo = aTo; iAnim = ETrue; }
    TBool Step(TReal32 aDt);
    };

// a page of the app as it is shown: where its rows are and how far it was scrolled
class CPageView : public CBase
    {
public:
    CPageView(MGpuPage* aPage) : iPage(aPage), iGen(-1), iSideRow(-1) {}
    ~CPageView() { iY.Close(); iSide.Close(); }
    MGpuPage* iPage;
    TInt iGen;                              // of the rows iY was made for
    TScroll iScroll;
    RArray<TReal32> iY;                     // where row i starts; one more: the end
    RArray<TReal32> iSide;                  // how far a row of cards or chips is moved
    TScroll iSideS;                         // the one that moves now: iSideRow
    TInt iSideRow;
    TReal32 iZx, iZy, iZs;                  // the cover it grew out of, iZs 0: it slid in
    };

class CGpuUi;

// the frame clock: draws while something moves; the buffer swap waits for the screen
class CFrames : public CActive
    {
public:
    CFrames(CGpuUi& aUi) : CActive(EPriorityLow), iUi(aUi) { CActiveScheduler::Add(this); }
    ~CFrames() { Cancel(); }
    void Kick();
private:
    void RunL();
    void DoCancel() {}
    CGpuUi& iUi;
    };

class CGpuUi : public CCoeControl, public MGpuUi, public MGpuKick, public MSensrvDataListener
    {
public:
    static CGpuUi* NewL(MGpuHost& aHost, const TRect& aRect);
    ~CGpuUi();
    TBool Frame();                          // ETrue: something still moves
    // MGpuUi
    void Release() { delete this; }
    void ShowFlow();
    void ShowPlayer();
    void ShowLibrary(TInt aPivot, TBool aSlide);
    void ShowTiles(TBool aSlide);
    void TurnLockChanged() { Turn(); }
    void Push(MGpuPage* aPage, TBool aSlide);
    void Pop();
    void PivotsChanged();
    void Refresh() { iIdle = ETrue; Kick(); }
    void ShowEq();
    void Keyboard(const TDesC& aPrompt, const TDesC& aText, TInt aMax, TBool aLive);
    void Pointer(const TPointerEvent& aEvent);
    void Hide();
    TBool Shown() { return iShown; }
    TBool Back();
    void ClosePlayer();
    TBool PlayerOpen() { return iPTo > 0; }
    void SetForeground(TBool aOn);
    void ModelChanged(TInt aWhat, TInt aFeed);
    void AlbumsChanged();
    void CoverReady(const TDesC8& aId);
    void Toast(const TDesC& aText);
    void Sheet(const TDesC& aTitle, const MDesCArray& aRows);
    void SheetGone();
    // MGpuKick
    void Kick();
private:
    enum TAct { ANone = 0, AFlow, AFlowRow, ASearch, ALibrary, ABack, AAlbShuffle, AAlbRow, APage, ABar,
                AToggle, ANext, APrev, AShuffle, ARepeat, ALike, AEq, AQueue, ARelated, ALyrics, AMore, AAv,
                ASeek, AVol, AVolDown, AVolUp, ACover, ASheet, ARow, ARowMore, ALine, AList, AMenu, AMenuRow, AMenuOut,
                AFlowNext, ASource, ASrcStrip, APlArtist, AAlbArtist, AVideo, AFull, AFullExit, AQuality, AVidDl, AGlass, ASheetDown, ADead,
                APRow, APStrip, APFast, APBulk, APBack, APSelAll, APShuffle, APSort, APQuery, APArtist, APHires, APHead, APivot, AAppMenu,
                AEqBack, AEqOn, AEqStrip, AEqPreset, AEqBand, AEqBass, AEqLoud, AEqWide, AEqReset, AKey, AKbOut, AKbClear, AMode, AHomeAgain, AHires, ATile, AFlowAgain };
    enum { KPivotMax = 12 };
    enum TGrab { GNone = 0, GFlow, GPage, GSheet, GSeek, GVol, GList, GCover, GMenu, GDead, GSide, GPivot, GFast, GEqBand, GEqWide, GKey, GGlass };
    enum TList { LQueue = 0, LRelated, LLyrics };
    struct THot { TInt iAct, iArg; TReal32 x, y, w, h; };
    struct TLine { TInt iLine, iAt, iLen; };            // a wrapped piece of a lyrics line
    struct TRelRow { const CUiItem* iItem; const TDesC* iHead; };

    CGpuUi(MGpuHost& aHost) : iHost(aHost) {}
    void ConstructL(const TRect& aRect);
    void StartSensorL();
    void Draw(const TRect&) const {}
    void HandlePointerEventL(const TPointerEvent& aEvent);
    void DataReceived(CSensrvChannel& aChannel, TInt aCount, TInt aLost);
    void DataError(CSensrvChannel&, TSensrvErrorSeverity) {}
    void GetDataListenerInterfaceL(TUid, TAny*& aI) { aI = NULL; }
    void Layout();
    void SetTurn(TInt aTurn);
    TBool Land() const { return iGl->W() > iGl->H(); }
    MUiModel& M() const { return iHost.GpuModel(); }
    // drawing
    void Hot(TInt aAct, TInt aArg, TReal32 x, TReal32 y, TReal32 w, TReal32 h);
    void Btn(TInt aIcon, TInt aSize, TReal32 aCx, TReal32 aCy, TUint32 aRgb, TReal32 aAlpha, TInt aAct, TReal32 aHw = 24, TReal32 aHh = 24);
    TBool Pressed(TInt aAct, TInt aArg) const { return iDown && !iMoved && iHot.iAct == aAct && iHot.iArg == aArg; }
    void DrawFlow(TReal32 aDt, TReal32 aOpen);
    void DrawAlbum(TReal32 aOpen);
    void DrawBar();
    void DrawPlayer();
    // pages (gpu_pages.cpp)
    void Measure(CPageView& v);
    void Limit(CPageView& v, TReal32 aHead, TReal32 aRoom);
    TReal32 SideMax(const TGpuRow& r, CPageView& v);
    TReal32 PageEnd(TInt aFlags) const;
    void Chip(const TDesC& aText, TReal32 x, TReal32 y, TReal32 w, TBool aOn, TReal32 aAlpha, TInt aAct, TInt aArg);
    void ArtId(const TDesC8& aId, TUint32 aColor, TReal32 x, TReal32 y, TReal32 s, TReal32 aR, TReal32 aAlpha, TBool aSmall, TBool aWant);
    void DrawItemRow(const TGpuRow& r, TReal32 x, TReal32 y, TReal32 w, TInt aRow, TInt aNumber, TReal32 aShow);
    void DrawCards(const TGpuRow& r, TReal32 x, TReal32 y, TInt aRow, TReal32 aShow);
    void DrawRows(CPageView& v, TInt aFlags, TReal32 x, TReal32 w, TReal32 y0, TReal32 aTop, TReal32 aBottom, TReal32 aShow);
    void DrawSkeleton(TReal32 x, TReal32 w, TReal32 y, TReal32 aBottom, TReal32 aShow);
    void DrawFast(CPageView& v, TInt aFlags, TReal32 aTop, TReal32 aEnd);
    void DrawSelectBar(TInt aFlags);
    void DrawPlainPage(CPageView& v);
    void DrawHeadPage(CPageView& v, TReal32 aOpen);
    void DrawLine(const TGpuHead& h, TReal32 x, TReal32 aRoom, TReal32 aY = 78);
    void ArtistLine(const CUiItem& it, const TDesC& aArtist, TReal32 aMid, TReal32 aY, TReal32 aAlpha, TReal32 aRoom);
    TReal32 Badge(TReal32 aRight, TReal32 aY, TReal32 aAlpha);   // "Hi-Res"; its width and a gap
    void DrawLibrary();
    void DrawTiles();
    void DrawLevel(TInt aLevel, TReal32 aOpen);
    void DrawLevels(TReal32 aDt);
    CPageView* PivotView(TInt aI);
    CPageView* TopView();
    void AddLevel(CPageView* v, TBool aSlide);
    void Purge();
    void DropLeaving();
    void LetGo();
    TBool StepPages(TReal32 aDt);
    void PivotTo(TReal32 aTo);
    TScroll* PageScroll();                  // of what is on top: a page or the open album
    void DrawEq();
    // keyboard (gpu_keys.cpp)
    TReal32 KeysH() const;
    void HideKeys();
    void Typed();
    void KeyDown(TInt aKey);
    void KeyUp();
    void DrawTyped(const TDesC& aText, const TDesC& aHint, TReal32 x, TReal32 y, TReal32 w, TBool aCursor);
    void DrawKey(TInt aKey, const TDesC& aLabel, TReal32 x, TReal32 y, TReal32 w, TReal32 h);
    void DrawKeys();
    void StepKeys(TInt64 aNow);
    void Switch(TReal32 x, TReal32 y, TBool aOn, TInt aAct);
    void EqDrag(const TPoint& p);
    TRect OnScreen(TReal32 x, TReal32 y, TReal32 w, TReal32 h) const;
    TBool WantReal() const { return iWantTurn == 1 && iFull.iWidth < iFull.iHeight && iPTo > 0 && M().VideoBar(); }
    void PlaceVideo();
    void Picture(TReal32 x, TReal32 y, TReal32 w, TReal32 h);
    TReal32 VideoTop() const;
    void DrawVideoLand(TReal32 aOy);
    void DrawSkip(TReal32 x, TReal32 y, TReal32 w, TReal32 h);
    void DrawGlass();
    void QualityPill(TReal32 x, TReal32 y, TReal32 aAlpha);
    void DlPill(TReal32 x, TReal32 y, TReal32 aAlpha);
    void TopRow(TReal32 aY, TReal32 aAlpha, TBool aTiles);
    void Seg(TReal32 x, TReal32 y, const TDesC& a1, const TDesC& a2, TInt aOn, TReal32 aAlpha, TInt aAct);
    void VideoTap();
    TBool StepVideo(TInt64 aNow, TReal32 aDt);
    void Turn();
    TBool VideoFull() const { return Land() && iPTo > 0 && M().VideoBar(); }
    void DrawControls(TReal32 aCx, TReal32 aX1, TReal32 aX2, TReal32 aSeekY, TReal32 aCtlY, TReal32 aVolY, TReal32 aRowY, TReal32 aOy);
    void DrawList(TReal32 x, TReal32 aTop, TReal32 w, TReal32 aBottom, TReal32 aOy, TReal32 aAlpha);
    void DrawLyrics(TReal32 x, TReal32 aTop, TReal32 w, TReal32 aBottom, TReal32 aOy, TReal32 aAlpha);
    void DrawMenu();
    void DrawToast(TInt64 aNow);
    void Slider(TReal32 x1, TReal32 x2, TReal32 y, TReal32 aAt, TReal32 aAvail, TReal32 aGrow);
    void SideCover(TInt aI, TReal32 aD, TReal32 aOpen);
    void Face(const CCover* aC, const TReal32* aX, const TReal32* aSc, TReal32 aTop, TReal32 aBottom, TReal32 aLight, TBool aMirror);
    void Art(const CCover* aC, TReal32 x, TReal32 y, TReal32 s, TReal32 aR, TReal32 aAlpha, TBool aSmall);
    CCover* AlbumCover(TInt aAlbum, TBool aWant);
    CCover* ItemCover(const CUiItem* aItem, TBool aWant);
    TInt Near() const;
    TReal32 BarH() const;
    void Ahead();                           // asks for the covers around the centre
    // player
    TInt PosMs();
    void SetList(TInt aKind, TBool aOn);
    void BuildRelated();
    void BuildLyrics(TReal32 aW);
    TInt LyricLine();
    void Do(TInt aAct, TInt aArg);
    void Hold(TInt aAct, TInt aArg);
    static TBool IsButton(TInt aAct);
    void DragTo(const TPoint& aP, TInt64 aNow);
    void Drop(const TPoint& aP, TInt64 aNow);
    void SeekTo(TReal32 aX);
    void VolTo(const TPoint& aP, TBool aEnd);
    void OpenArtist(TInt aAct);
    void SetTick();
    static TInt TickCb(TAny* aSelf);
    void Stats(TInt64 aNow, TInt64 aDrawUs, TBool aMoving);

    MGpuHost& iHost;
    CGl2d* iGl;
    CFrames* iFrames;
    CCovers* iCovers;
    CGpuText* iText;
    CSensrvChannel* iSensor;
    CPeriodic* iTick;                       // lyrics and the toast need a frame now and then
    TBool iShown, iFg, iLost;
    TInt iTurn, iWantTurn;
    TBool iReal;                            // the phone's screen itself is turned (full screen video)
    TSize iFull;                            // the window upright
    TInt iSens, iForce;                     // how the phone is held; the full screen buttons' own turn until that changes, -1 none
    TInt iTop;                              // the status bar above the window, upright
    TReal32 iShade;                         // 0..1: the page fades in after a turn or a start
    TInt64 iLast;
    // what lies over the flow: level 1.. of iLev; iNav slides to iNavTo
    RPointerArray<CPageView> iLev;
    CPageView* iLibLev;                     // the level that is the library, its lists are in iPvV
    CPageView* iTileLev;                    // the level that is the page of tiles
    CPageView* iPvV[KPivotMax];
    TReal32 iNav, iNavVel;
    TInt iNavTo;
    TReal32 iPv, iPvVel, iPvTo;             // the header shown; runs past both ends, the headers go round
    TInt iPvN;
    TBool iHotOn, iWantCovers, iIdle;
    TInt iMoreRow;                          // "Load more" came into sight
    TInt64 iMoreT;
    TReal32 iFast;                          // the fast scroll bar shows
    TReal32 iZoomX, iZoomY, iZoomS;         // the cover under the finger
    TScroll* iVS;                           // what the finger scrolls, down and sideways
    TScroll* iHS;
    TBool iHomeMore;                        // the chips are near their end: more rows of the home page
    TScroll iSrc;                           // the flow's chips
    TInt iSrcAt, iAlbN;
    TReal32 iBarX;
    TBool iBarShows;
    // equaliser
    TReal32 iEqP, iEqVel, iEqTo;
    TScroll iEqChips;
    TReal32 iEqY1, iEqY2, iEqX1, iEqX2, iEqVal;
    TInt iEqBand;
    // keyboard
    TReal32 iKb, iKbVel, iKbTo;
    TBool iKbLive, iKbShift, iKbNum;
    TInt iKbKey, iKbMax;                    // the key held, 0 none
    TInt64 iKbRep;
    TBuf<128> iKbText;
    TBuf<64> iKbPrompt;
    // video
    TRect iVideo;
    TBool iVidMem;                          // a video was up in the last frame
    TReal32 iCtl;                           // full screen: the controls over the picture
    TBool iCtlOn;
    TInt64 iCtlT;                           // last touched
    TInt64 iTapT, iSkipT;                   // the last tap on the picture; the last jump of 10 s
    TInt iTapSide, iSkip;                   // -1 left, 1 right, 0 middle; seconds jumped in this row of taps
    TReal32 iSkipA;
    TBool iSkipDue;                         // the jump is sent once the taps stop
    // the volume slider the keys bring up
    TReal32 iGlass, iGlY, iGlH;
    TInt64 iGlassT;
    TBool iVolUpright;                      // the finger is on that one
    // flow
    TReal32 iCx, iCy, iSize, iAx, iAy, iAs;
    TReal32 iPos, iVel, iTarget;
    TReal32 iOpen, iOpenVel, iOpenTo;
    HBufC8* iKeep;                          // first song of the centre album: found again after a rescan
    TScroll iPage;
    TInt iPageMins;                         // the open album's length, -1 not known
    // the player sheet
    TReal32 iP, iPVel, iPTo;
    TReal32 iL, iLVel, iLTo;                // a list over the cover 0..1
    TInt iKind;                             // TList
    TScroll iList;
    TReal32 iCoverDx, iCoverVel;
    HBufC8* iCurId;
    HBufC8* iOldId;                         // the cover before this one, while the new one fades in
    TReal32 iSong;                          // 0..1 since the song changed
    TReal32 iSeekGrow, iVolGrow, iVolShow, iVolVel;
    TInt iSeekMs;
    TInt64 iSeekT;                          // until then the slider stays where the finger left it
    TReal32 iSeekX1, iSeekX2, iVolX1, iVolX2;
    TInt iVolSent;
    TInt iScrub;                            // next / previous held: -1, 0, 1
    TReal32 iScrubMs, iScrubS;
    RArray<TRelRow> iRel;
    RArray<TLine> iLines;
    TReal32 iLinesW;
    TInt iLinesGen;
    TInt iLine, iLineOld;
    TReal32 iLineFade;
    TInt64 iListTouch;
    // the menu
    TBool iMenuOn;
    TReal32 iMenu, iMenuVel;
    HBufC* iMenuTitle;
    CDesCArrayFlat* iMenuRows;
    TScroll iMenuScroll;
    // toast
    TBuf<100> iToast;
    TInt64 iToastEnd;
    // touch
    RArray<THot> iHots;
    THot iHot;
    TBool iDown, iMoved, iHeld;
    TInt iGrab;
    TPoint iDownPt, iLastPt;
    TInt64 iDownT;
    TReal32 iDownAt;                        // what the finger holds, when it took it
    TReal32 iPress;
    TInt64 iTrailT[6];
    TPoint iTrailP[6];
    TInt iTrail;
    void Velocity(TInt64 aNow, TReal32& aVx, TReal32& aVy) const;
    // frame statistics
    TInt iStN, iStSlow, iStRuns;
    TInt64 iStStart, iStLast, iStWorst, iStDraw;
    };
#endif
