// ui_view: the one full-screen control. Owns the back buffer (a CWsBitmap the
// frame is composed into, then one BitBlt to the window), the frame clock,
// frame stats, the chrome (top bar, mini player, bottom tabs: cached bitmaps),
// the screens (three tab roots, a page stack, the player overlay) and the
// pressed look / toast. Screens ask it for fonts, thumbnails, the model.
#ifndef UI_VIEW_H
#define UI_VIEW_H
#include <coecntrl.h>
#include <f32file.h>
#include <bamdesca.h>
#include "ui_engine.h"
#include "ui_thumbs.h"

class CUiPage;
class CUiPlayer;
class CUiEq;
class CIdle;

enum TUiTab { ETabHome = 0, ETabExplore, ETabLibrary, ETabCount };

// keypad: one box the highlight can stand on (the action a tap there would run)
class TUiKeyTarget
    {
public:
    TUiAction iAct;
    TBool iChrome;              // top bar, mini player, tabs (the view's own boxes)
    TBool iUnion;               // the action gave no box: the probe cells that hit it
    };

class CUiView : public CCoeControl, public MUiFrameClient, public MUiModelObserver,
                public MUiThumbsObserver, public MUiHost
    {
public:
    static CUiView* NewL(MUiModel& aModel, MUiThumbSource* aThumbSource, RFs& aFs);
    ~CUiView();
    CUiThumbs& Thumbs() { return *iThumbs; }
    // start screen: the 60-row scroll test over Home (milestone A)
    void ShowBenchL();

    // ---- services for the screens
    TInt W() const { return iSize.iWidth; }
    TInt H() const { return iSize.iHeight; }
    // a layout unit: 1/360 of the shorter screen side (portrait 360x640: 1 px;
    // E6 640x480: 4/3 px, the screen is then 480x360 units)
    TInt U(TInt v) const { return v * iUnit / 360; }
    TBool Land() const { return iSize.iWidth > iSize.iHeight; }   // landscape layouts
    TInt TabsW() const;              // landscape: width of the tabs in the bottom bar
    CUiFonts& Fonts() { return *iFonts; }
    TDisplayMode Mode() const { return iMode; }
    MUiModel& Model() { return iModel; }
    TRect ContentRect() const;
    void Redraw();                   // a frame soon (the clock runs until nothing moves)
    void ChromeChanged() { iTopDirty = ETrue; iBottomDirty = ETrue; Redraw(); }
    void DoAction(const TUiAction& aAct);
    void Toast(const TDesC& aText);
    // thumbnail or placeholder in an s x s square
    // artwork with smooth round corners; aRound EFalse draws it as a circle (artists)
    void Art(TUiPainter& aP, const CUiItem* aItem, TInt x, TInt y, TInt s, TBool aRound = ETrue);
    void ArtUrl(TUiPainter& aP, const TDesC8& aUrl, TUint32 aColor, TInt x, TInt y, TInt s, TInt aR = -1);
    TInt ArtRadius(TInt aSize) const;     // corner radius for artwork of that size
    // painting far from the view: draw cached thumbnails only, note what was left out
    void SetThumbFetch(TBool aFetch) { iThumbFetch = aFetch; if (aFetch) iThumbMissed = EFalse; }
    void BeginThumbScope(TBool aFetch) { iThumbFetch = aFetch; iThumbMissed = EFalse; }
    TBool ThumbMissed() const { return iThumbMissed; }
    void KickIdle();                 // background work waiting (tiles to paint again)
    // 25% white veil over a box (the pressed look)
    void Veil(CFbsBitGc& aGc, const TRect& aBox);
    void PlayButton(TUiPainter& aP, TInt cx, TInt cy, TInt aSize, TBool aBig, TUint32 aBg, TUint32 aFg);
    TBool HasMini();
    // MUiHost (the model's way back into the UI)
    void HostToast(const TDesC& aText);
    void HostListL(const TDesC& aTitle, const TDesC& aEmpty, RPointerArray<CUiItem>& aItems,
                   TInt aKey, TBool aReplace);
    void HostOpenL(TInt aPageType, const CUiItem* aItem);
    void HostRefresh();
    void HostBack();
    void HostExit();
    TInt HostPageType();
    TInt HostPageKey();
    // a menu as a dark bottom sheet over the dimmed screen; returns the option
    // picked or -1. Waits (nested scheduler) like the dialog it replaces.
    // KErrNotSupported when a sheet is already up (the caller then uses a dialog).
    TInt HostChoose(const TDesC& aTitle, const MDesCArray& aOptions);
    void PushL(CUiPage* aPage);      // takes ownership
    void Back();
    void Exit();
    // keypad mode: no touch screen (S60 3rd Edition) or the keypad.txt test flag; the
    // view then keeps a softkey bar at the bottom and moves a highlight with the keys
    TBool Keypad() const { return iKeypad; }
private:
    CUiView(MUiModel& aModel, RFs& aFs);
    void ConstructL(MUiThumbSource* aThumbSource);
    // CCoeControl
    void Draw(const TRect& aRect) const;
    void SizeChanged();
    void HandlePointerEventL(const TPointerEvent& aEvent);
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType);
    void HandleResourceChange(TInt aType);
    // MUiFrameClient
    void Frame();
    // MUiModelObserver
    void ModelChanged(TInt aWhat, TInt aFeed);
    // MUiThumbsObserver
    void ThumbReady(const TDesC8& aUrl);

    CUiScreen* Active();
    CUiPage* TopPage();
    void Render();
    void RenderTop();
    void RenderBottom();
    void RenderBottomLand(TUiPainter& p);
    void DrawTab(TUiPainter& p, TInt i, TInt x1, TInt x2, TInt ty);
    void DrawMini(TUiPainter& p, const CUiItem* it, TInt x1, TInt y1, TInt x2, TInt y2);
    // the menu sheet (HostChoose)
    TRect SheetRect() const;            // where the sheet sits when fully up
    TInt SheetHeadH() const { return U(60); }
    TInt SheetRowH() const { return U(48); }
    TRect SheetList() const;            // the rows' area (fully up)
    TInt SheetRowAt(const TPoint& aPt) const;
    void RenderSheet(TUiPainter& p);
    TBool SheetAnimate(TInt64 aNow);
    void SheetPointer(const TPointerEvent& aEvent);
    TBool SheetKey(TUint aCode);
    void SheetClose(TInt aResult);
    void DimScreen();
    TBool ChromeHit(const TPoint& aPt, TUiAction& aAct);
    TInt SelPillX();
    void SetTab(TInt aTab);
    void OpenPlayer(TBool aOpen);
    void OpenEq(TInt aMode);         // TUiEqMode
    void CloseEqQuiet();             // the equaliser goes away with the player
    void QueryL();
    void Stats(TInt64 aNow, TInt64 aRenderUs);
    void StatsFlush(TInt64 aNow, TBool aFinal);
    void CreateBuffersL();
    void SetUnit();
    void Relayout();                 // the screen size changed (rotation)
    static TInt IdleCb(TAny* aSelf);
    static TInt ToastCb(TAny* aSelf);
    // keypad (ui_view.cpp, keypad part)
    void KeypadInit();
    TInt KeyBarHeight(const TSize& aWin) const;
    void KeyCollect();               // every box on the screen, by probing a grid
    TInt KeyFind() const;            // the highlighted box among them, -1 gone
    void KeyShowFirst();
    void KeyMove(TInt aDir);         // yt::FocusDir
    void KeySelect();
    void KeyOptions();
    void KeyBack();
    void KeyAdjustEnd();
    void KeyAfter(CUiScreen* aBefore);
    TBool KeyGlobal(TUint aCode);    // number keys: 5 play/pause, 4 previous, 6 next, 0 player, * search
    void SetFocus(const TUiKeyTarget& aT, CUiScreen* aScreen);
    void RenderFocus(TUiPainter& aP);
    void RenderKeyBar(TUiPainter& aP);

    MUiModel& iModel;
    RFs& iFs;
    TSize iSize;
    TInt iUnit;                 // Min(width, height)
    TDisplayMode iMode;
    CUiCanvas* iBack;
    CUiCanvas* iFontCanvas;     // fonts come from this (lives as long as the view)
    CUiFonts* iFonts;
    CUiCanvas* iTop;
    CUiCanvas* iBottom;
    CUiCanvas* iVeilWhite;
    CUiCanvas* iVeilMask;       // EGray256 at 0x40
    CUiCanvas* iDimBlack;       // black, the size of the veils
    CUiCanvas* iDimMask;        // EGray256 at 0xA0 (black veil under a sheet)
    TBool iTopDirty;
    TBool iBottomDirty;
    CUiThumbs* iThumbs;
    CUiFrameTimer* iTimer;
    CIdle* iIdle;
    CPeriodic* iToastTimer;

    CUiPage* iRoots[ETabCount];
    RPointerArray<CUiPage> iStack;
    CUiPlayer* iPlayer;
    TBool iPlayerOpen;
    CUiEq* iEq;
    TInt iEqMode;               // TUiEqMode
    TBool iEqFromSheet;         // Back from the full screen returns to the sheet
    TInt iTab;

    // chrome touch
    TBool iFingerDown;
    TBool iChromeTouch;
    TUiAction iChromeAct;
    TPoint iDownPt;
    TBool iDirty;
    TBool iFirstDrawn;     // boot log: first frame drawn

    HBufC* iToast;
    TInt64 iToastUntil;
    TBool iThumbFetch;
    TBool iThumbMissed;

    // frame stats (logged every 2 s while animating)
    TInt64 iStatStart;
    TInt64 iLastFrame;
    TInt iStatFrames;
    TInt64 iStatWorst;
    TInt64 iStatRender;
    TInt64 iStatRenderWorst;
    TInt iStatTiles;
    TInt64 iStatGapSum;
    TInt iStatGaps;
    TBool iAnimating;

    // menu sheet
    CActiveSchedulerWait iSheetWait;
    const MDesCArray* iSheetOpts;   // not owned (lives for the HostChoose call)
    HBufC* iSheetTitle;
    TBool iSheetOpen;
    TBool iSheetBase;           // the dimmed screen is in the back buffer
    TBool iSheetIcons;          // some row has an icon (text then starts after the icon column)
    TInt64 iSheetT0;            // slide-in start
    TInt iSheetSlide;           // px still below its place (0 = fully up)
    TInt iSheetScroll;
    TInt iSheetMaxScroll;
    TInt iSheetFocus;           // row chosen with the keys, -1 none
    TInt iSheetPress;           // row under the finger, -1 none
    TBool iSheetDown;           // finger went down while the sheet was up
    TPoint iSheetDownPt;
    TInt iSheetDownScroll;
    TBool iSheetMoved;
    TInt iSheetResult;

    // keypad
    TBool iKeypad;              // softkey bar shown, highlight starts by itself
    TInt iKeyBarH;              // its height (0 = none); iSize is the window minus it
    TSize iWin;                 // the window (the whole screen)
    RArray<TUiKeyTarget> iKeyTargets;
    TBool iFocusOn;
    TUiAction iFocus;           // the highlighted box (its action identifies it)
    TBool iFocusChrome;
    CUiScreen* iFocusScr;       // the screen it belongs to (compared only)
    TBool iKeyAdjust;           // a slider is grabbed (seek bar, equaliser band)
    TBool iFocusAuto;           // put the highlight on the next screen once it has boxes
    TInt64 iFocusAutoT;
    };
#endif
