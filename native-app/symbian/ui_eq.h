// ui_eq: the equaliser, in two forms.
//  sheet  the quick sheet over Now Playing (the player stays visible, dimmed, above it):
//         master switch, preset chips, 8 small band sliders, effect pills and a link
//         to the full screen. A tap above the sheet, a swipe down or Back closes it.
//  full   the full screen: preset chips, 8 tall band sliders with their dB values,
//         a card with bass boost, wide stereo (with its strength) and loudness, and
//         Reset to flat.
// Moving any band switches to the Custom preset (the user's own); the model saves when
// the finger lifts. Everything goes through MUiModel::Eq / SetEq.
#ifndef UI_EQ_H
#define UI_EQ_H
#include "ui_engine.h"

class CUiView;

enum TUiEqMode { EEqClosed = 0, EEqSheet, EEqFull };

// the equaliser icon (three sliders), used on the player's top bar
void UiEqIcon(TUiPainter& aP, TInt cx, TInt cy, TInt s, TUint32 aCol);

class CUiEq : public CUiScreen
    {
public:
    static CUiEq* NewL(CUiView& aView, CUiScreen& aUnder);
    ~CUiEq();
    void SetMode(TInt aMode);
    TInt Mode() const { return iMode; }
    // CUiScreen
    TBool FullScreen() const { return ETrue; }
    void Draw(TUiPainter& aP, const TRect& aArea);
    void PointerDown(const TPoint& aPt, TInt64 aT);
    void PointerDrag(const TPoint& aPt, TInt64 aT);
    void PointerUp(const TPoint& aPt, TInt64 aT);
    void ModelChanged(TInt aWhat, TInt aFeed);
    void Activated();
    void Deactivated();
    void SizeChanged();
    TBool Busy() const { return iDown; }
    const TDesC& Title() const;
    // keypad (see CUiScreen). A box is EActNop with iArg = hit * 100 + its own arg + 1.
    TBool Probe(const TPoint& aPt, TUiAction& aAct);
    void KeyActivate(const TUiAction& aAct);
    TBool KeyAdjustable(const TUiAction& aAct) const;
    void KeyAdjust(const TUiAction& aAct, TInt aDx, TInt aDy);
    void KeyAdjustDone(const TUiAction& aAct);
    TBool KeyScroll(const TPoint& aAt, TInt aDx, TInt aDy);
private:
    enum THit
        {
        EHNone = 0, EHOutside, EHBack, EHSwitch, EHChip, EHChipRow, EHBand, EHFx, EHWide,
        EHLink, EHReset, EHHandle
        };
    CUiEq(CUiView& aView, CUiScreen& aUnder) : CUiScreen(aView), iUnder(aUnder) {}
    void Layout();
    void AllocUnderL();
    void FreeUnder();
    void DrawUnder();
    void DrawSwitch(TUiPainter& aP, const TRect& aBox, TBool aOn);
    void DrawChips(TUiPainter& aP);
    void DrawBands(TUiPainter& aP, TBool aBig);
    void DrawFxPills(TUiPainter& aP);
    void DrawFxCard(TUiPainter& aP);
    TInt Hit(const TPoint& aPt, TInt& aArg, TRect& aBox);
    TInt LevelAt(TInt aY) const;
    TInt YOf(TInt aMb) const;
    void BandTo(TInt aBand, TInt aY);
    void WideTo(TInt aX);
    TBool FxOffered(TInt aFx) const;
    TBool FxOn(TInt aFx) const;
    void TapFx(TInt aFx);
    void Close();

    CUiScreen& iUnder;          // the player
    TInt iMode;
    TUiEq iEq;                  // the state shown (read from the model before each frame)
    TBool iHaveEq;
    // the dimmed player under the sheet, painted once (again when the player changes)
    CUiCanvas* iUnderCv;
    CUiCanvas* iBlack;
    CUiCanvas* iDimMask;
    TBool iUnderDirty;
    TBool iUnderOn;             // the switch as last painted into iUnderCv

    // layout (screen pixels)
    TRect iPanel;               // the sheet, or the whole screen
    TRect iSwitch;              // the master switch
    TRect iBackBox;             // full: back arrow
    TRect iChipRow;             // the preset chips (scroll sideways)
    TInt iBandX1, iBandX2;      // the 8 band columns
    TInt iTrackT, iTrackB;      // slider track ends (top = most boost)
    TInt iDbY, iHzY;            // label rows (full: dB above the tracks)
    TRect iFx[3];               // sheet: the pills; full: the card rows
    TRect iFxSw[3];             // full: each row's switch
    TInt iWideX1, iWideX2, iWideY;  // full: the stereo width slider
    TRect iLink;                // sheet: "Full equaliser"
    TRect iReset;               // full: "Reset to flat"
    TInt iNoteY;                // a line about what the phone offers (-1 = none)

    // touch
    TBool iDown;
    TPoint iDownPt;
    TInt iHit;
    TInt iHitArg;
    TRect iHitBox;
    TBool iDragging;
    enum { KMaxChips = 16 };
    TInt iChipL[KMaxChips], iChipR[KMaxChips];   // chip edges as last drawn (row coordinates)
    TInt iChipCount;
    TInt iChipX;                // chip row scroll
    TInt iChipDownX;
    TInt iLastMb;
    TInt iWideMem;              // the stereo width to restore when switched back on
    };
#endif
