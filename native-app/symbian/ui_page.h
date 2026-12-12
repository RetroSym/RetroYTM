// ui_page: a scrollable page made of blocks (pys60 Ui.blocks/draw_block):
// Home, Explore, Library, Search, Settings, Detail (album/playlist/artist),
// List (a shelf's items, the 60-row scroll test). The content is painted into
// cached tiles (CUiTiles); card rows and chips are sideways strips (CUiStrip)
// blitted on top at their own scroll.
#ifndef UI_PAGE_H
#define UI_PAGE_H
#include "ui_engine.h"

class CUiView;

enum TUiPageType
    {
    EPageHome = 0, EPageExplore, EPageLibrary, EPageSearch, EPageSettings, EPageDetail, EPageList
    };

// library / settings row keys (EActLib / EActSetting arg)
enum TUiLibKey
    {
    ELibLiked = 1, ELibHistory, ELibLocal, ELibDownloads, ELibCached, ELibMyPlaylists, ELibNewPlaylist,
    ELibSettings, ELibBench
    };
const TInt KSetBench = 100;
const TInt KSetExit = 101;

enum TUiBlockKind
    {
    EBTitle = 0, EBStrap, EBText, EBError, EBItem, EBRow, EBChips, EBRecent, EBMore, EBSkel,
    EBLib, EBMoods, EBHeader, EBListHead, EBGap
    };

class TUiBlock
    {
public:
    TInt iKind;
    TInt iY;
    TInt iH;
    const CUiItem* iItem;
    const CUiItem* iItem2;                  // moods: second tile
    const CUiShelf* iShelf;                 // title "More", rows
    const RPointerArray<CUiItem>* iList;    // context list of an item row
    TInt iIndex;                            // index in iList
    const TDesC* iText;
    const TDesC* iText2;
    TInt iIcon;
    TInt iAct;                              // lib / setting rows: action type
    TInt iArg;
    CUiStrip* iStrip;                       // rows, chips (owned by the page)
    };

class CUiPage : public CUiScreen, public MUiContent, public MUiStripContent
    {
public:
    static CUiPage* NewL(CUiView& aView, TInt aType, const CUiItem* aItem = NULL, const TDesC* aTitle = NULL);
    ~CUiPage();
    TInt Type() const { return iType; }
    TBool IsRoot() const { return iType == EPageHome || iType == EPageExplore || iType == EPageLibrary; }
    // own items for list pages (takes ownership)
    void AdoptItemL(CUiItem* aItem);
    void ResetItems();                       // list pages: drop the own items
    void SetKey(TInt aKey) { iKey = aKey; }
    TInt Key() const { return iKey; }
    void SetEmptyL(const TDesC& aText);      // list pages: text when there are no items
    void SetSubL(const TDesC& aSub);
    void SetQueryL(const TDesC& aQuery);
    const TDesC& Query() const { return iQuery ? *iQuery : KNullDesC(); }
    TInt Filter() const { return iFilter; }
    void Rebuild();
    // actions a page handles itself (chips, retry, play all); EFalse = view's
    TBool HandleAction(const TUiAction& aAct);

    // CUiScreen
    void Draw(TUiPainter& aP, const TRect& aArea);
    TBool Animate(TInt64 aNow);
    void PointerDown(const TPoint& aPt, TInt64 aT);
    void PointerDrag(const TPoint& aPt, TInt64 aT);
    void PointerUp(const TPoint& aPt, TInt64 aT);
    TBool Key(TInt aScan);
    void ModelChanged(TInt aWhat, TInt aFeed);
    void ThumbReady(const TDesC8& aUrl);
    TBool Idle();
    void Activated();
    void Deactivated();
    TBool Busy() const;
    const TDesC& Title() const;
    // MUiContent
    void PaintContent(TUiPainter& aP, TInt aY0, TInt aY1);
    void TileBegin(TBool aFetchThumbs);
    TBool TileEnd();
    // MUiStripContent
    void PaintStrip(TUiPainter& aP, TInt aId, TInt aW, TInt aH);
private:
    CUiPage(CUiView& aView, TInt aType);
    void ConstructL(const CUiItem* aItem, const TDesC* aTitle);
    void ClearBlocks();
    void DoRebuild();
    void BuildL();
    TUiBlock& AddL(TInt aKind, TInt aH);
    const TDesC* TextL(const TDesC& aText);
    void FeedBlocksL(TInt aFeed, TBool aDetail);
    void StatusBlocksL(TInt aState, TInt aFeed);
    void LibRowL(TInt aAct, TInt aArg, const TDesC& aTitle, const TDesC& aSub, TInt aIcon);
    void RowL(const CUiShelf* aShelf);
    void ChipsL();
    TInt ChipCount() const;
    const TDesC& ChipName(TInt i) const;
    TInt ChipOn() const;
    void ModelRowsL();
    void StringRowsL(TInt aWhich, TInt aMax);
    void DrawBlock(TUiPainter& aP, const TUiBlock& aB);
    void DrawItem(TUiPainter& aP, const CUiItem& aIt, TInt y, TInt bh);
    void DrawRoundBtn(TUiPainter& aP, TInt cx, TInt cy, TInt aSize, TInt aIcon, TBool aFilled);
    TInt BlockAt(TInt aContentY) const;
    TBool HitTest(const TPoint& aPt, TUiAction& aAct);
    const RPointerArray<CUiItem>* Tracks() const;
    TInt ViewH() const;
    void UpdateMax();

    TInt iType;
    TInt iKey;                      // model's key of a list page (0 none)
    HBufC* iEmpty;                  // list page: text when empty
    TBool iHomeChips;               // the chips strip shows the model's home chips
    CUiItem* iItem;                 // detail page subject (own copy)
    HBufC* iTitle;
    HBufC* iSub;
    HBufC* iQuery;
    TInt iFilter;
    TInt iFeed;                     // model feed shown (-1 none)
    TBool iRequested;
    RPointerArray<CUiItem> iOwn;    // list pages
    RArray<TUiBlock> iBlocks;
    RPointerArray<CUiStrip> iStrips;
    RPointerArray<HBufC> iTexts;
    RArray<TInt> iChipX;            // chip edges (strip coordinates)
    TInt iTotal;
    TBool iBuilt;
    TBool iActive;
    TBool iBuilding;
    TBool iPending;
    CUiTiles* iTiles;
    TUiScroller iScroll;
    TRect iArea;

    // touch
    TBool iDown;
    TPoint iDownPt;
    TInt64 iDownT;
    TInt iDrag;                     // 0 none, 1 vertical, 2 sideways
    CUiStrip* iDragStrip;
    CUiStrip* iFlingStrip;
    TBool iStopped;                 // the touch stopped a fling
    TBool iBarDrag;                 // dragging the scroll bar (fast scroll with a letter)
    TBool BarHit(const TPoint& aPt) const;
    void BarTo(TInt aY);
    TUiAction iPress;
    };
#endif
