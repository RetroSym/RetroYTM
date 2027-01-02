// ui_model: what the UI shows and the interface it pulls it through.
// The integration feeds it from core/ytm (yt::Shelf / yt::Item, UTF-8
// std::string): CUiItem::NewL takes plain UTF-8 char pointers so a yt::Item
// converts with .c_str(). Until then CUiFakeModel (ui_fakemodel.cpp) serves
// made-up shelves, a fake player clock and synced lyrics.
#ifndef UI_MODEL_H
#define UI_MODEL_H
#include <e32base.h>
#include <bamdesca.h>

enum TUiKind { EKindSong = 0, EKindVideo, EKindAlbum, EKindPlaylist, EKindArtist, EKindMood };

class CUiItem : public CBase
    {
public:
    // UTF-8 in (NULL = empty). Text goes through the romanise hook (ui_text.h).
    static CUiItem* NewL(TInt aKind, const char* aId, const char* aTitle, const char* aArtist,
                         const char* aAlbum, const char* aSub, const char* aThumb, TInt aDurSecs);
    ~CUiItem();
    CUiItem* CloneL() const;
    TInt iKind;
    HBufC8* iId;          // video / browse id (UTF-8)
    HBufC* iTitle;
    HBufC* iArtist;
    HBufC* iAlbum;
    HBufC* iSub;          // "Artist . 3:21" style line when the parser makes one
    HBufC8* iThumb;       // thumbnail URL (UTF-8), empty = none
    TInt iDurSecs;
    TUint32 iColor;       // placeholder / mood colour (0 = theme default)
    // integration extras (UTF-8, NULL = none): playlist id to play an album /
    // playlist, browse params (moods), the text before romanising (lyrics,
    // scrobbling, the queue need the original)
    HBufC8* iPlid;
    HBufC8* iParams;
    HBufC8* iRawTitle;
    HBufC8* iRawArtist;
    TBool iHires;         // a hi-res file on the phone
    TInt iQuality;        // sort key for Quality (CLocalSong::QualityScore), 0 = unknown / streamed
    TBool IsTrack() const { return iKind == EKindSong || iKind == EKindVideo; }
    };

// a library / settings row the model supplies (MUiModel::RowsL)
class CUiRow : public CBase
    {
public:
    // aIcon < 0: a section title (aTitle only)
    static CUiRow* NewLC(TInt aArg, const TDesC& aTitle, const TDesC& aSub, TInt aIcon);
    ~CUiRow();
    TInt iArg;
    TInt iIcon;
    HBufC* iTitle;
    HBufC* iSub;
    };

enum TUiShelfStyle { EShelfAuto = 0, EShelfList, EShelfRow };

class CUiShelf : public CBase
    {
public:
    static CUiShelf* NewL(const char* aTitle, TInt aStyle = EShelfAuto);
    ~CUiShelf();
    void AppendL(CUiItem* aItem) { iItems.AppendL(aItem); }   // takes ownership
    HBufC* iTitle;
    HBufC* iStrap;        // small caps line above the title, may be NULL
    TInt iStyle;
    RPointerArray<CUiItem> iItems;
    };

// a feed taken out of the model while another page uses it (KeepFeed / RestoreFeed)
class CUiFeedKeep : public CBase
    {
public:
    ~CUiFeedKeep() { iShelves.ResetAndDestroy(); delete iId; delete iCont; delete iQuery; }
    RPointerArray<CUiShelf> iShelves;
    HBufC8* iId;
    HBufC8* iCont;        // the next page
    TBool iContNew;
    HBufC* iQuery;
    TInt iFilter;
    };

class CUiLyrics : public CBase
    {
public:
    ~CUiLyrics();
    void AppendL(TInt aMs, const char* aLine);
    TBool iSynced;
    RArray<TInt> iTimes;        // ms per line (synced)
    RPointerArray<HBufC> iLines;
    };

enum TUiLoad { ELoadNone = 0, ELoadBusy, ELoadOk, ELoadError };
// the library's big headers
enum TUiPivot { EPvSongs = 0, EPvHires, EPvAlbums, EPvArtists, EPvPlaylists, EPvFolders, EPvLangs, EPvYouTube, EPvCount };
enum TUiFeed { EFeedHome = 0, EFeedExplore, EFeedSearch, EFeedDetail, EFeedRelated, EFeedCount };
enum TUiPlayState { EUiStopped = 0, EUiLoading, EUiPlaying, EUiPaused, EUiError };
enum TUiRepeat { EUiRepeatOff = 0, EUiRepeatAll, EUiRepeatOne };

enum TUiCommand
    {
    ECmdToggle = 1, ECmdNext, ECmdPrev, ECmdSeekMs, ECmdJump, ECmdLike, ECmdDislike,
    ECmdShuffle, ECmdRepeat, ECmdVolume, ECmdVolumeSet, ECmdItemMenu, ECmdQueueMenu, ECmdPlayerMenu,
    ECmdVolumeFine,         // a finger on the slider: 0..1000, | 0x10000 when it lets go (saved then)
    ECmdScrubMs             // the seek slider is being dragged at this time (a video shows its frame); -1 let go
    };

enum TUiSetting { ESetRomanize = 0, ESetAutoplay, ESetHighQuality, ESetSortLiked, ESetSortOther, ESetOmtpFix, ESetOfflineMode, ESetVolBar,
                  ESetRotation /* read only: -1 not chosen */, ESetSortSongs, ESetCount };

// MUiModel::Bulk operations (multi-select on track lists)
enum TUiBulk { EBulkDownload = 1, EBulkQueue, EBulkPlaylist };

// what changed (MUiModelObserver::ModelChanged bit flags)
enum TUiChange
    {
    EChgFeed = 1,         // a feed's state/content (aFeed tells which, -1 = all)
    EChgPlayer = 2,       // current item / play state
    EChgPosition = 4,     // position only (1 s ticks)
    EChgQueue = 8,
    EChgLyrics = 16,
    EChgLibrary = 32,
    EChgEq = 64,          // equaliser / sound effects state
    EChgVolume = 128      // the volume keys were pressed
    };

// ---- equaliser (MUiModel::Eq / SetEq): 8 bands at fixed frequencies, levels in mB
enum { KUiEqBands = 8 };
enum TUiEqHas { EUiEqBands = 1, EUiEqBass = 2, EUiEqWide = 4, EUiEqLoud = 8 };
class TUiEq
    {
public:
    TBool iOn;                  // master switch
    TInt iPreset;               // index into Strings(EStrEqPresets)
    TInt iLevel[KUiEqBands];    // what plays now, mB
    TInt iHz[KUiEqBands];       // the bands' frequencies
    TInt iMinMb, iMaxMb;        // slider range
    TBool iBass;                // bass boost on
    TInt iWide;                 // stereo widening 0..100
    TBool iLoud;                // loudness on
    TInt iHas;                  // TUiEqHas bits the phone offers, -1 = not known yet (no song opened)
    TInt iPhoneBands;           // the phone's own band count, 0 = not known yet
    };
// MUiModel::SetEq: what to change
enum TUiEqSet
    {
    EEqSetOn = 0,       // aValue 0/1
    EEqSetPreset,       // aValue = preset index
    EEqSetBand,         // aArg = band, aValue = mB
    EEqSetBass,         // aValue 0/1
    EEqSetWide,         // aValue 0..100, aArg 1 = still dragging (no save yet)
    EEqSetLoud,         // aValue 0/1
    EEqSetReset,        // everything back to flat, effects off (the switch stays)
    EEqCommit           // a drag ended: save the settings now
    };

class MUiHost;
struct TPointerEvent;
class CUiFonts;
class CLocalScan;

class MUiModelObserver
    {
public:
    virtual void ModelChanged(TInt aWhat, TInt aFeed) = 0;
    };

class MUiModel
    {
public:
    virtual ~MUiModel() {}
    virtual void SetObserver(MUiModelObserver* aObs) = 0;
    // feeds: state + the shelves (valid until the next EChgFeed for that feed)
    virtual TInt Feed(TInt aFeed, const RPointerArray<CUiShelf>*& aShelves) = 0;
    // start (re)loading: aItem for detail/related, aQuery+aFilter for search
    virtual void Request(TInt aFeed, const CUiItem* aItem, const TDesC& aQuery, TInt aFilter) = 0;
    virtual const TDesC& FeedError(TInt aFeed) = 0;
    // player
    virtual const CUiItem* Current() = 0;
    virtual TInt PlayState() = 0;
    virtual TInt PositionMs() = 0;
    virtual TInt DurationMs() = 0;
    virtual TInt AvailableMs() = 0;          // buffered / downloaded so far
    virtual TInt BufferingPercent() = 0;     // -1 = unknown
    virtual TBool Shuffle() = 0;
    virtual TInt Repeat() = 0;
    virtual TInt VolumePermille() = 0;
    // "FLAC 24-bit / 48 kHz" of the current song into aOut; returns 0 = nothing to show, 1 = offline, 2 = streaming
    virtual TInt PlayerFormat(TDes& aOut) { aOut.Zero(); return 0; }
    // the player's Song / Video switch: -1 hidden, 0 the song plays, 1 the video is on,
    // 2 looking for the song's video
    virtual TInt AvMode() { return -1; }
    virtual TInt VideoHeight() { return 0; }          // the picture's quality, 360 for 360p
    // the minimised video: a bar the view keeps room for and places (empty: covered by something)
    virtual TBool VideoBar() { return EFalse; }
    virtual void PlaceVideoBar(const TRect& /*aRect*/, TInt /*aTurn*/ = 0) {}   // aTurn: the picture lies sideways, see CVideoScreen::SetTurn
    virtual TInt Queue(const RPointerArray<CUiItem>*& aItems) = 0;   // returns the current index
    virtual TInt Lyrics(const CUiLyrics*& aLyrics) = 0;              // TUiLoad
    virtual TBool Liked(const CUiItem& aItem) = 0;
    // play aItems[aIndex] with the rest as the queue (copies what it needs)
    virtual void PlayItemsL(const RPointerArray<CUiItem>& aItems, TInt aIndex, TBool aShuffle) = 0;
    virtual void Command(TInt aCmd, const CUiItem* aItem, TInt aArg) = 0;
    virtual TInt Setting(TInt aKey) = 0;
    virtual void SetSetting(TInt aKey, TInt aValue) = 0;
    // ---- optional (the real model); the defaults keep CUiFakeModel as it was
    virtual void SetHost(MUiHost* /*aHost*/) {}
    // rows of the library / settings page (aPage = TUiPageType); EFalse = built-in rows
    virtual TBool RowsL(TInt /*aPage*/, RPointerArray<CUiRow>& /*aRows*/) { return EFalse; }
    // a UI action (TUiActType) the model does itself (menus, library rows,
    // settings rows); ETrue = handled, EFalse = the view's default
    virtual TBool UiAction(TInt /*aAct*/, TInt /*aArg*/, const CUiItem* /*aItem*/) { return EFalse; }
    // string lists (TUiStrings); returns the selected index (chips) or -1
    virtual TInt Strings(TInt /*aWhich*/, const RPointerArray<HBufC>*& aOut) { aOut = NULL; return -1; }
    // a next page for the feed exists / load it (EChgFeed follows)
    virtual TBool CanMore(TInt /*aFeed*/) { return EFalse; }
    virtual void More(TInt /*aFeed*/) {}
    // a next page for the feed is being loaded now
    virtual TBool MoreBusy(TInt /*aFeed*/) { return EFalse; }
    // 0 = not a download, 1 = download queued / loading, 2 = saved on the phone
    virtual TInt DownloadMark(const CUiItem& /*aItem*/) { return 0; }
    // 0..1000 of the video being downloaded now (aSong: only if it is this song's), -1 none
    virtual TInt VideoNow(const CUiItem* /*aSong*/) { return -1; }
    virtual void VideoTotals(TInt& aCount, TInt& aMb) { aCount = aMb = 0; }     // asks the card
    // a row of a video that is being downloaded now: 0..1000 and its line; -1 for all others
    virtual TInt VideoLoading(const CUiItem& /*aItem*/, TDes& /*aLine*/) { return -1; }
    // an operation on many songs (TUiBulk); the model toasts the outcome
    virtual void Bulk(TInt /*aOp*/, const RPointerArray<CUiItem>& /*aItems*/) {}
    // for the graphics-chip screens: the phone's music (NULL: none), one of its songs as an item (NULL:
    // gone), and where a cover comes from (MGpuHost::GpuCoverSrc)
    virtual CLocalScan* LocalMusic() { return NULL; }
    virtual CUiItem* LocalSongL(const TDesC8& /*aId*/) { return NULL; }
    virtual TInt CoverSrc(const TDesC8& /*aId*/, TDes& /*aFile*/, TDes& /*aSong*/) { return KErrNotFound; }
    // the library's lists (aPivot: TUiPivot), aEmpty: what to say when there is nothing
    virtual void LibraryItemsL(TInt /*aPivot*/, TBool /*aHiRes*/, RPointerArray<CUiItem>& /*aItems*/, TDes& /*aEmpty*/) {}
    virtual TInt HiResSongs() { return 0; }
    virtual void LocalFindL(const TDesC& /*aQuery*/, TInt /*aMax*/, RPointerArray<CUiItem>& /*aItems*/) {}
    virtual TInt LocalMatches(const TDesC& /*aQuery*/) { return 0; }
    virtual CUiFeedKeep* KeepFeed(TInt /*aFeed*/) { return NULL; }          // NULL: nothing loaded
    virtual void RestoreFeed(TInt /*aFeed*/, CUiFeedKeep* aKeep) { delete aKeep; }   // takes aKeep
    // the video inside the player (VideoBar() on): what it waits for, or nothing
    virtual void VideoText(TDes& aOut) { aOut.Zero(); }
    // the equaliser: EFalse = this model has none (the screens stay hidden)
    virtual TBool Eq(TUiEq& /*aOut*/) { return EFalse; }
    virtual void SetEq(TInt /*aWhat*/, TInt /*aArg*/, TInt /*aValue*/) {}
    };

enum TUiStrings { EStrRecent = 0, EStrSuggest, EStrChips, EStrEqPresets };

// What the model may ask of the view (CUiView implements it).
class MUiHost
    {
public:
    virtual void HostToast(const TDesC& aText) = 0;
    // a list page of items (takes the items, aItems is left empty). aReplace:
    // when the top page has aKey, its items are replaced instead (no push)
    virtual void HostListL(const TDesC& aTitle, const TDesC& aEmpty, RPointerArray<CUiItem>& aItems,
                           TInt aKey, TBool aReplace) = 0;
    virtual void HostOpenL(TInt aPageType, const CUiItem* aItem) = 0;   // detail / settings / search
    virtual void HostRefresh() = 0;          // rebuild the page on top (rows changed)
    virtual void HostStatusBar(TBool /*aShow*/) {}     // Settings > Display > Status bar
    virtual void HostMinimize() {}                   // send the app to the background (music keeps playing)
    virtual void HostCoverReady(const TDesC8& /*aId*/) {}   // a fetched cover is on the phone now
    virtual void HostPlayerClose() {}        // Now Playing down to the mini player
    virtual void HostPlayerOpen() {}
    virtual void HostScaleChanged() {}       // Settings > Display > Size changed: unit + layout again
    virtual void HostFlush() {}              // draw what is pending now (a tap answers before slow work)
    virtual void HostBack() = 0;
    virtual void HostExit() = 0;
    virtual TInt HostPageType() = 0;         // TUiPageType of the page on top
    virtual TInt HostPageKey() = 0;          // key of a list page from HostListL, else 0
    // an option that begins with '\n' is a heading (graphics-chip screens only)
    // a menu (dark bottom sheet): the option picked, -1 when dismissed,
    // KErrNotSupported when it can't be shown (the model then uses a dialog)
    virtual TInt HostText(const TDesC& /*aPrompt*/, TDes& /*aText*/) { return KErrNotSupported; }   // 1 typed, 0 given up
    virtual TInt HostChoose(const TDesC& aTitle, const MDesCArray& aOptions) = 0;
    // offline mode on: no Home / Explore / Library tabs, the start page is an empty list page
    // with aKey (the model fills it with HostListL replace). Off: the tabs and Home again.
    virtual void HostOfflineRoot(TBool /*aOn*/, TInt /*aKey*/, const TDesC& /*aTitle*/) {}
    // the UI's fonts and screen mode (TDisplayMode), for screens the model draws itself (video)
    virtual CUiFonts* HostFonts() { return NULL; }
    virtual TInt HostMode() { return 0; }
    // the graphics-chip screens show (menus carry "Name\tvalue", the video sits in the player)
    virtual TBool HostGpu() { return EFalse; }
    virtual void HostEq() {}                 // the equaliser over everything
    // select mode with aItem chosen on the page on top; aDo EFalse: could it?
    virtual TBool HostSelect(const CUiItem* /*aItem*/, TBool /*aDo*/) { return EFalse; }
    virtual void HostPointer(const TPointerEvent& /*aEvent*/) {}     // a touch on the embedded video
    // the video's picture is placed inside the host's own player (PlaceVideoBar), not on a screen of its own
    virtual TBool HostOwnVideo() { return HostGpu(); }
    };

// Where thumbnails come from: the UI asks for a URL, the source later calls
// CUiThumbs::FileReady(url, path) or FileFailed(url).
class MUiThumbSource
    {
public:
    virtual void FetchThumb(const TDesC8& aUrl) = 0;
    };
#endif
