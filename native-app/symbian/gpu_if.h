// gpu_if: the line between the app (retroytmn.exe) and its graphics-chip screens (retroytmgl.dll).
// The DLL imports OpenGL ES 2.0 and the sensor API, which the N79 / N82 lack: there it does not
// load and the app keeps drawing with the processor (ui_view). Everything crosses as virtual calls.
#ifndef GPU_IF_H
#define GPU_IF_H
#include "ui_model.h"

class CCoeControl;
struct TPointerEvent;
class CFbsBitmap;
class CImageDecoder;
class RFs;

enum TGpuDo
    {
    EGpuLibrary = 0,     // open the library over the flow
    EGpuHires,           // the flow: only the hi-res songs, or everything again
    EGpuSearch,          // search: this phone's music, or YouTube Music when online
    EGpuAv,              // Song / Video switch, arg 0 song, 1 video, 2 the video's quality, 3 download the video
    EGpuOpen,            // aItem: a song or page from Related
    EGpuBack,            // the arrow on a page
    EGpuAppMenu,
    EGpuMode,            // offline <-> online
    EGpuArtist,          // open the artist of aItem (a song)
    EGpuOpenAlbum,       // open the flow's entry arg (a page of YouTube Music)
    EGpuTile             // the library's page of tiles: open the one arg says (TGpuTile)
    };

// offline: everything on the phone on one page, each a tap away
enum TGpuTile { EGtSongs = 0, EGtVideos, EGtAlbums, EGtArtists, EGtPlaylists, EGtHires, EGtDownloads, EGtFolders, EGtLangs, EGtCount };

// ---- a page of the app (CUiPage) as rows
enum TGpuRowKind
    {
    EGrTitle = 0, EGrStrap, EGrText, EGrError, EGrItem, EGrCards, EGrChips, EGrSet, EGrLib, EGrMoods,
    EGrRecent, EGrMore, EGrSkel
    };
class TGpuRow
    {
public:
    TInt iKind;
    const CUiItem* iItem;
    const CUiItem* iItem2;                    // moods: the right one
    const RPointerArray<CUiItem>* iList;      // cards
    TPtrC iText, iText2;                      // settings: iText2 is the value
    TInt iIcon;
    TBool iMore;                              // titles: "See all"; EGrMore: loading now
    TInt iSel;                                // -1 no select mode, 0 / 1
    };
enum TGpuPageFlags
    {
    EGfHead = 1,         // a big cover on top, like an album
    EGfSort = 2,         // a tap on the line under the title changes the order
    EGfHires = 4,        // the hi-res header: buttons for its kinds of list
    EGfShuffle = 16,
    EGfSelect = 32,      // choosing songs
    EGfNoDl = 64,        // nothing to download here
    EGfQuery = 128,      // the line is the search text
    EGfNumbers = 256,    // one album: numbers in place of covers
    EGfRound = 512,      // an artist's picture
    EGfLetters = 1024    // sorted by name: letters beside the fast scroll bar
    };
class TGpuHead
    {
public:
    TPtrC iTitle, iArtist, iLine;
    TPtrC8 iCover;
    TInt iFlags;
    TInt iKind;          // EGfHires: the chosen button
    };
enum TGpuPageAct { EGaRow = 0 /* aSub: card, chip or tile */, EGaMenu, EGaSort, EGaHires /* aRow: kind */, EGaShuffle, EGaPlay, EGaQuery, EGaSelAll, EGaBulk /* aRow: TUiBulk */ };

class MGpuPage
    {
public:
    virtual TInt GpuGen() = 0;                       // changes when the rows were built again
    virtual TInt GpuRows() = 0;
    virtual void GpuRow(TInt aRow, TGpuRow& aOut) = 0;
    virtual void GpuHead(TGpuHead& aOut) = 0;
    virtual TInt GpuChips(TInt& aOn) = 0;            // how many, and the chosen one or -1
    virtual const TDesC& GpuChip(TInt aI) = 0;
    virtual void GpuAct(TInt aAct, TInt aRow, TInt aSub) = 0;   // may delete the page
    };

class TGpuAlbum { public: TPtrC iTitle, iArtist; TInt iSongs; const CUiItem* iItem; };   // iItem: YouTube Music's, no songs known

class MGpuHost
    {
public:
    virtual MUiModel& GpuModel() = 0;
    // what the flow shows: source 0 = the phone's music, one entry per album; then Home's rows
    virtual TInt GpuSources() = 0;
    virtual const TDesC& GpuSourceName(TInt aSource) = 0;
    virtual TInt GpuSource() = 0;
    virtual void GpuSetSource(TInt aSource) = 0;
    virtual TBool GpuAlbumCover(TInt aAlbum, TInt aTry, TPtrC8& aId) = 0;    // EFalse: no more to try
    virtual TInt GpuAlbums() = 0;
    virtual void GpuAlbum(TInt aAlbum, TGpuAlbum& aOut) = 0;
    virtual void GpuSong(TInt aAlbum, TInt aSong, TPtrC& aTitle, TDes8& aId, TInt& aSecs, TBool& aHires) = 0;   // aSecs 0: not known
    virtual TInt GpuHires() = 0;                     // hi-res songs on the phone
    virtual TBool GpuHiresOn() = 0;                  // the flow shows only those
    virtual void GpuPlayAlbum(TInt aAlbum, TInt aSong, TBool aShuffle) = 0;
    virtual void GpuSongMenu(TInt aAlbum, TInt aSong) = 0;
    // a cover's file for a "loc:" id or picture address. KErrNone: aFile (and, for a song on the phone,
    // the song to cut it from); KErrNotReady: being fetched, CoverReady follows; else there is none
    virtual TInt GpuCoverSrc(const TDesC8& aId, TDes& aFile, TDes& aSong) = 0;
    // these two run on the DLL's cover thread
    virtual TBool GpuCutCover(RFs& aFs, const TDesC& aSong, const TDesC& aFile) = 0;
    virtual CImageDecoder* GpuDecoderL(RFs& aFs, const TDesC& aFile) = 0;
    // an icon's coverage, aSize x aSize bytes
    virtual void GpuIcon(TInt aIcon, TInt aSize, TUint8* aOut) = 0;
    virtual void GpuDo(TInt aWhat, TInt aArg, const CUiItem* aItem) = 0;
    // the library's big headers
    virtual TInt GpuPivots() = 0;
    virtual void GpuPivotName(TInt aI, TDes& aOut) = 0;
    virtual MGpuPage* GpuPivotPage(TInt aI) = 0;     // NULL: its rows are not made yet
    virtual void GpuPivotOn(TInt aI) = 0;
    virtual void GpuTile(TInt aI, TDes& aName, TDes& aSub) = 0;
    virtual TBool GpuIdle() = 0;                     // nothing moves: do some waiting work; ETrue: there is more
    virtual void GpuGone(MGpuPage* aPage) = 0;       // slid away: it can be deleted
    virtual void GpuSheetDone(TInt aRow) = 0;        // the menu: row picked or -1
    virtual void GpuTyped(const TDesC& aText) = 0;   // the live keyboard: the text now
    virtual void GpuTextDone(TBool aOk, const TDesC& aText) = 0;
    virtual void GpuLost() = 0;                      // the graphics chip was taken away: build the screens again
    virtual void GpuLog(const TDesC& aText) = 0;
    virtual const TDesC& GpuDataDir() = 0;           // "E:\Data\RetroYTMN\"
    virtual void GpuMoving() = 0;                    // a frame of a movement: song decoding waits
    virtual void GpuScreen(TBool aLandscape) = 0;    // turn the phone's screen itself, or back as set
    virtual TBool GpuTurns() = 0;                    // follow the phone when it is turned
    virtual TBool GpuTurnLocked() = 0;               // the phone's own auto-rotate is off: upright
    };

class MGpuUi
    {
public:
    virtual void Release() = 0;                      // deletes it
    virtual void ShowFlow() = 0;                     // the album flow
    virtual void ShowPlayer() = 0;
    virtual void ShowLibrary(TInt aPivot, TBool aSlide) = 0;
    virtual void ShowTiles(TBool aSlide) = 0;        // under the library and the pages
    virtual void TurnLockChanged() = 0;
    virtual void Push(MGpuPage* aPage, TBool aSlide) = 0;
    virtual void Pop() = 0;                          // the top page (or the library) slides away
    virtual void PivotsChanged() = 0;                // other headers (online / offline)
    virtual void Refresh() = 0;                      // a page has other rows: draw
    virtual void ShowEq() = 0;
    // aLive: types into the search page (GpuTyped); else a line of its own until GpuTextDone
    virtual void Keyboard(const TDesC& aPrompt, const TDesC& aText, TInt aMax, TBool aLive) = 0;
    virtual void Pointer(const TPointerEvent& aEvent) = 0;   // a touch on the video's window (screen position)
    virtual void Hide() = 0;
    virtual TBool Shown() = 0;
    virtual TBool Back() = 0;                        // EFalse: nothing left to close
    virtual void ClosePlayer() = 0;
    virtual TBool PlayerOpen() = 0;
    virtual void SetForeground(TBool aOn) = 0;
    virtual void ModelChanged(TInt aWhat, TInt aFeed) = 0;
    virtual void AlbumsChanged() = 0;
    virtual void CoverReady(const TDesC8& aId) = 0;
    virtual void Toast(const TDesC& aText) = 0;
    virtual void Sheet(const TDesC& aTitle, const MDesCArray& aRows) = 0;   // aRows lives until GpuSheetDone
    virtual void SheetGone() = 0;
    };

typedef MGpuUi* (*TGpuUiNewL)(MGpuHost& aHost, const TRect& aRect);          // the DLL's only export
#endif
