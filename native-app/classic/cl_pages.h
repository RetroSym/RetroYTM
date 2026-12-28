// cl_pages: the screens of Symbian Classic. One list control shows every list page (Home, Explore,
// Library, an album, a playlist...): the pages themselves are only data. Now playing is its own control.
#ifndef CL_PAGES_H
#define CL_PAGES_H
#include <coecntrl.h>
#include <coecobs.h>
#include <bamdesca.h>
#include <eiklbo.h>
#include <eikedwob.h>
#include <aknlongtapdetector.h>
#include "classic_if.h"
#include "ui_keys.h"

class CGulIcon;
class CEikLabel;
class CAknInfoPopupNoteController;
class CAknSlider;
class CAknButton;
class CAknSearchField;
class CAknDoubleLargeStyleListBox;
class CAknsBasicBackgroundControlContext;

CGulIcon* ClIconL(const TAknsItemID& aId, TInt aSize);     // an icon of the theme, aSize 0: as it comes
void ClTextColorL(CEikLabel* const* aLabels, TInt aCount);     // the theme's text colour
void ClTime(TInt aSecs, TDes& aOut);                       // 3:58

class CClPage : public CBase
    {
public:
    static CClPage* NewLC(TInt aType, const TDesC& aTitle);
    ~CClPage();
    TInt Feed() const;                  // the model feed it shows, -1: its own items
    void SetTextL(HBufC*& aWhere, const TDesC& aText);
    TInt iType;                         // TUiPageType
    TInt iKey;                          // the model's name for a list page
    HBufC* iTitle;
    HBufC* iEmpty;                      // what an empty list says
    CUiItem* iItem;                     // the album, playlist or artist of a detail page
    RPointerArray<CUiItem> iOwn;
    CUiFeedKeep* iKeep;                 // under another page: its feed, which that page may use too
    TBool iAsked;
    TInt iTop;                          // the first row shown, for Back
    HBufC* iQuery;                      // a search page: what is typed, may be NULL
    TInt iFilter;                       // songs, videos, albums, artists, playlists
    TBool iOnline;                      // YouTube Music was asked for iQuery, else only this phone
    TBool iOverNow;                     // opened from Now playing: Back goes there
    };

// a cover with lines of text: beside it (the head of an album) or below it (Now playing)
class CCoverPane : public CCoeControl
    {
public:
    enum { KLines = 4 };
    CCoverPane(MClassicHost& aHost) : iHost(aHost) {}
    ~CCoverPane();
    void ConstructL(CCoeControl& aParent);
    void SetL(const TDesC8& aUrl, const TDesC& a1, const TDesC& a2, const TDesC& a3, const TDesC& a4);
    void SetStyle(TBool aBeside, TInt aRoom) { iBeside = aBeside; iRoom = aRoom; }    // before SetRect
    void SetVideo(TBool aOn) { iVideo = aOn; }      // 16:9, and another window draws there; before SetRect
    TRect Cover() const { return iCover; }
    TRect Room() const { return iRest; }        // the place left free for the controls of the page
    TBool CoverReady(const TDesC8& aUrl);
    void ThemeL();
private:
    void SizeChanged();
    TInt CountComponentControls() const { return KLines; }
    CCoeControl* ComponentControl(TInt aI) const;
    void Draw(const TRect& aRect) const;
    MClassicHost& iHost;
    HBufC8* iUrl;
    HBufC* iText[KLines];
    CEikLabel* iLabel[KLines];
    CGulIcon* iNone;                    // the theme's picture for a song without a cover
    TRect iCover, iRest;
    TBool iBeside;
    TBool iVideo;
    TInt iRoom;
    };

enum TClRowKind { ERowHead = 0, ERowItem, ERowLib, ERowMore, ERowError, ERowWords /* a search to repeat */, ERowOnline, ERowFound, ERowSimilar };
TInt ClSortKey(const CClPage& aPage);       // the setting that keeps how its songs are sorted
TBool ClAccountLikes(const CClPage& aPage); // Liked music, which comes oldest first
class TClRow
    {
public:
    TInt iKind;
    const CUiItem* iItem;
    const RPointerArray<CUiItem>* iList;        // iItem is [iIndex] of it: what plays after it
    TInt iIndex;                                // a library row: its icon
    const CUiShelf* iShelf;                     // a heading: all of it opens as a page
    const TDesC* iText;
    const TDesC* iSub;
    TInt iArg;
    };

class MClListHost
    {
public:
    virtual void RowTapped(TInt aRow) = 0;
    virtual void RowHeld(TInt aRow, const TPoint& aScreen) = 0;
    virtual void WantMore() = 0;                // the end of a feed that goes on came into view
    virtual void Typed(TBool aDone) = 0;        // the text of the search field; aDone: the keyboard closed
    };

class CListPage : public CCoeControl, public MDesCArray, public MEikListBoxObserver, public MAknLongTapDetectorCallBack,
                  public MEikEdwinObserver
    {
public:
    CListPage(MClassicHost& aHost, MClListHost& aObs) : iHost(aHost), iObs(aObs) {}
    ~CListPage();
    void ConstructL(const TRect& aRect, MObjectProvider* aParent);
    void FillL(CClPage& aPage, MUiModel& aModel);      // aPage.iTop: the row that shows first
    void Drop();                                // its rows are about to go
    const TClRow* Row(TInt aI) const { return aI >= 0 && aI < iRows.Count() ? &iRows[aI] : NULL; }
    TInt TopRow() const;
    const RPointerArray<CUiItem>* Tracks() const;       // the songs of the page, NULL: it has none
    TBool Sortable() const { return iSortable; }
    void CoverReady(const TDesC8& aUrl);
    void SetPlaying(const CUiItem* aItem);
    void Redraw();                              // the marks of the rows changed
    void FindText(TDes& aOut) const;
    void SetFindTextL(const TDesC& aText);
    // MDesCArray: the list asks for a row's text just before it draws it
    TInt MdcaCount() const { return iRows.Count(); }
    TPtrC16 MdcaPoint(TInt aI) const;
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType);
    void HandleResourceChange(TInt aType);
private:
    void ShelvesL(CClPage& aPage, const RPointerArray<CUiShelf>& aShelves, MUiModel& aModel);
    TBool SongsL(CClPage& aPage, const RPointerArray<CUiItem>& aSrc, MUiModel& aModel);
    void SearchL(CClPage& aPage, MUiModel& aModel, TDes& aEmpty);
    void FeedL(CClPage& aPage, MUiModel& aModel, TInt aFeed, TDes& aEmpty);
    void LineL(TInt aKind, const TDesC& aText, const TDesC& aSub, TInt aIcon = -1);
    void FindOnL(TBool aOn);
    void HandleEdwinEventL(CEikEdwin* aEdwin, TEdwinEvent aEvent);
    void AddL(TInt aKind, const CUiItem* aItem, const RPointerArray<CUiItem>* aList = NULL, TInt aIndex = 0);
    TInt IconOf(const TClRow& aRow) const;
    TInt CoverIcon(const TDesC8& aUrl) const;
    void IconsL();
    void SizeChanged();
    void FocusChanged(TDrawNow aDrawNow);
    TInt CountComponentControls() const { return iHeadOn || iFindOn ? 2 : 1; }
    CCoeControl* ComponentControl(TInt aI) const;
    void Draw(const TRect& aRect) const;
    TTypeUid::Ptr MopSupplyObject(TTypeUid aId);
    void HandlePointerEventL(const TPointerEvent& aEvent);
    void HandleListBoxEventL(CEikListBox* aList, TListBoxEvent aEvent);
    void HandleLongTapEventL(const TPoint& aAt, const TPoint& aScreen);

    enum { KCovers = 24 };              // more than a screen of rows
    MClassicHost& iHost;
    MClListHost& iObs;
    CAknDoubleLargeStyleListBox* iList;
    CAknsBasicBackgroundControlContext* iBg;
    CAknLongTapDetector* iTap;
    CCoverPane* iHead;
    TBool iHeadOn;
    CAknSearchField* iFind;             // NULL until a search page is opened
    TBool iFindOn;
    MUiModel* iModel;                   // of the last FillL
    RPointerArray<CUiItem> iSorted;     // the page's songs in the order chosen, not owned
    TBool iSortable;
    TBool iHeld;                        // a long press: its release is not a tap
    RArray<TClRow> iRows;
    RPointerArray<CUiRow> iLib;
    RPointerArray<HBufC> iTexts;
    TInt iIconSize;
    TBuf8<64> iPlayingBuf;              // the id of the current song
    mutable TBuf<256> iRowText;
    // the covers of the rows drawn last, after the theme's icons in the list's icon array
    mutable HBufC8* iSlotUrl[KCovers];
    mutable TInt iSlotUsed[KCovers];
    mutable TInt iClock;
    };

class MClNowHost
    {
public:
    virtual void NowCommand(TInt aCmd, TInt aArg) = 0;      // TUiCommand
    virtual void NowSmall() = 0;                            // leave full screen
    };

class CNowPage : public CCoeControl, public MCoeControlObserver
    {
public:
    CNowPage(MClassicHost& aHost, MClNowHost& aObs) : iHost(aHost), iObs(aObs) {}
    ~CNowPage();
    void ConstructL(const TRect& aRect, MObjectProvider* aParent);
    void SongL(MUiModel& aModel);           // the song, its cover, playing or paused
    void PositionL(MUiModel& aModel);
    void CoverReady(const TDesC8& aUrl);
    TRect VideoRect() const;                // where the picture goes, on the screen
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType);
    void HandleResourceChange(TInt aType);
private:
    void PlayL(MUiModel& aModel);           // the picture of the middle button
    void ButtonsL();
    void TextL(TInt aI, const TDesC& aText);
    void SizeChanged();
    TInt CountComponentControls() const;
    CCoeControl* ComponentControl(TInt aI) const;
    void Draw(const TRect& aRect) const;
    TTypeUid::Ptr MopSupplyObject(TTypeUid aId);
    void HandlePointerEventL(const TPointerEvent& aEvent);
    void HandleControlEventL(CCoeControl* aControl, TCoeEvent aEvent);
    MClassicHost& iHost;
    MClNowHost& iObs;
    CAknsBasicBackgroundControlContext* iBg;
    CCoverPane* iPane;
    CAknSlider* iSlider;
    CAknButton* iButton[3];                 // previous, play or pause, next
    enum { KTexts = 3 };
    CEikLabel* iText[KTexts];               // over the slider: time played, format, length
    TInt iMax;                              // the slider's range, seconds
    TInt iShown;                            // the second it shows
    TBool iPlays;
    TBool iDrag;
    TBool iVideo;
    };

// The controls of the full-screen video: one bar at the bottom, a window of its own over the picture.
// It is there as long as the full screen; one tap on the picture shows or hides it, a double tap jumps.
class CFullBar : public CCoeControl, public MCoeControlObserver
    {
public:
    CFullBar(MUiModel& aModel, MClNowHost& aObs) : iModel(aModel), iObs(aObs) {}
    ~CFullBar();
    void ConstructL(MObjectProvider* aParent);
    void Place();                           // the screen has another size
    void PositionL();
    void PicturePointer(const TPointerEvent& aEvent);       // on the whole screen
    void HandleResourceChange(TInt aType);
private:
    void ButtonsL();
    void Show(TBool aOn);
    void JumpL(TInt aSide);
    static TInt TapCb(TAny* aSelf);
    static TInt HideCb(TAny* aSelf);
    void HideLater();
    void SizeChanged();
    TInt CountComponentControls() const;
    CCoeControl* ComponentControl(TInt aI) const;
    void Draw(const TRect& aRect) const;
    TTypeUid::Ptr MopSupplyObject(TTypeUid aId);
    void HandlePointerEventL(const TPointerEvent& aEvent);
    void HandleControlEventL(CCoeControl* aControl, TCoeEvent aEvent);
    MUiModel& iModel;
    MClNowHost& iObs;
    CAknsBasicBackgroundControlContext* iBg;
    CAknSlider* iSlider;
    CAknButton* iButton[2];                 // play or pause, small picture
    CEikLabel* iText[2];                    // time played, length
    CAknInfoPopupNoteController* iPop;      // "+10 s  1:34"
    CPeriodic* iTap;                        // runs while a second tap may follow
    CPeriodic* iHide;
    TInt iSide;                             // of the last tap: -1 left, 1 right
    TBool iDown, iJumped;
    TInt iMax, iShown;                      // seconds
    TBool iPlays, iDrag;
    };

// The lyrics: Avkon has no control for lines that follow the song, so this one draws them itself, with
// the theme's fonts, colours and the highlight of its lists.
class CLyricsPage : public CCoeControl
    {
public:
    CLyricsPage(MClNowHost& aObs) : iObs(aObs), iLine(-1), iFollow(ETrue) {}
    ~CLyricsPage();
    void ConstructL(const TRect& aRect, MObjectProvider* aParent);
    void FillL(MUiModel& aModel);           // another song, or its lyrics came
    void Position(MUiModel& aModel);
    void Follow() { iFollow = ETrue; }      // the line that is sung stays in the middle again
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType);
    void HandleResourceChange(TInt aType);
private:
    class TRow
        {
    public:
        TInt iAt, iLen;                     // in iText
        TInt iLine;                         // of the lyrics, -1: a line about them
        TInt iY;
        };
    void WrapL();
    void AddL(const TDesC& aText, TInt aLine, TInt& aY);
    TInt Limit() const { return Max(0, iHeight - Size().iHeight); }
    void Middle(TBool aGlide);
    void ScrollTo(TInt aTop);
    void Run();
    static TInt TickCb(TAny* aSelf);
    void Tick();
    void SizeChanged();
    void Draw(const TRect& aRect) const;
    TTypeUid::Ptr MopSupplyObject(TTypeUid aId);
    void HandlePointerEventL(const TPointerEvent& aEvent);
    MClNowHost& iObs;
    CAknsBasicBackgroundControlContext* iBg;
    CPeriodic* iTimer;                      // only while it moves
    RPointerArray<HBufC> iLines;            // of the lyrics, copied: the model drops them with the song
    RArray<TInt> iTimes;                    // empty: not synced
    HBufC* iNote;                           // instead of the lyrics
    HBufC* iText;                           // the wrapped rows, one after the other
    RArray<TRow> iRows;
    TInt iHeight, iTop, iGoal;
    TInt iSpeed;                            // pixels a step, after a flick
    TInt iLine;                             // sung now
    TBool iFollow;
    TBool iMoved;
    TInt iDownY, iDownTop, iLastY;
    };
#endif
