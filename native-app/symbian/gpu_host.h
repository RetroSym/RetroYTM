// gpu_host: the app's side of the graphics-chip screens (gpu_if.h): loads retroytmgl.dll, groups the
// phone's music into albums for the cover flow, finds covers. Owned by CUiView.
#ifndef GPU_HOST_H
#define GPU_HOST_H
#include "gpu_if.h"

#include "ui_view.h"
class CUiView;
class CLocalScan;

class CTurnLock;

class CGpuHost : public CBase, public MGpuHost
    {
public:
    static CGpuHost* NewL(CUiView& aView, MUiModel& aModel, RFs& aFs);
    ~CGpuHost();
    MGpuUi* Ui() { return iUi; }            // NULL: this phone draws with the processor
    void StartL(const TRect& aRect);        // loads the DLL (once) and builds the screens
    void Stop();                            // the screens go, the DLL stays
    TBool LibraryChanged();                 // groups the songs again when the list changed
    void HomeChanged();
    void RestartSoon() { iFails--; GpuLost(); }      // the screens again, laid out for another size                     // YouTube Music's Home has other rows
    // MGpuHost
    MUiModel& GpuModel() { return iModel; }
    TInt GpuSources() { return iHome.Count(); }     // 1.. are shelves, 0 this phone (offline)
    const TDesC& GpuSourceName(TInt aSource);
    TInt GpuSource() { return iSource; }
    void GpuSetSource(TInt aSource);
    TInt GpuAlbums() { return iSource ? iHome[iSource - 1]->iItems.Count() : (iOnline ? 0 : Albums().Count()); }
    TBool GpuAlbumCover(TInt aAlbum, TInt aTry, TPtrC8& aId);
    void GpuAlbum(TInt aAlbum, TGpuAlbum& aOut);
    void GpuSong(TInt aAlbum, TInt aSong, TPtrC& aTitle, TDes8& aId, TInt& aSecs, TBool& aHires);
    TInt GpuHires() { return iHrSongs.Count(); }
    TBool GpuHiresOn() { return iHiresOn && !iSource && !iOnline; }
    void GpuPlayAlbum(TInt aAlbum, TInt aSong, TBool aShuffle);
    void GpuSongMenu(TInt aAlbum, TInt aSong);
    TInt GpuCoverSrc(const TDesC8& aId, TDes& aFile, TDes& aSong);
    TBool GpuCutCover(RFs& aFs, const TDesC& aSong, const TDesC& aFile);
    CImageDecoder* GpuDecoderL(RFs& aFs, const TDesC& aFile);
    void GpuIcon(TInt aIcon, TInt aSize, TUint8* aOut);
    void GpuDo(TInt aWhat, TInt aArg, const CUiItem* aItem);
    TInt GpuPivots() { return iView.Pivots(); }
    void GpuPivotName(TInt aI, TDes& aOut);
    MGpuPage* GpuPivotPage(TInt aI);
    void GpuPivotOn(TInt aI);
    void GpuTile(TInt aI, TDes& aName, TDes& aSub) { iView.GpuTile(aI, aName, aSub); }
    TBool GpuIdle();
    void GpuGone(MGpuPage* aPage);
    void GpuSheetDone(TInt aRow);
    void GpuTyped(const TDesC& aText);
    void GpuTextDone(TBool aOk, const TDesC& aText);
    void GpuLost();
    void GpuLog(const TDesC& aText);
    const TDesC& GpuDataDir();
    void GpuMoving();
    TBool GpuTurns();
    TBool GpuTurnLocked();
    void GpuScreen(TBool aLandscape);
    TBool Turned() const { return iTurned; }    // the screen lies for a video: nothing of the app is laid out again
private:
    CTurnLock* iLock;
    // copies: a rescan replaces the scanner's own song objects
    class CSong : public CBase
        {
    public:
        ~CSong() { delete iTitle; delete iArtist; delete iAlbum; }
        HBufC* iTitle; HBufC* iArtist; HBufC* iAlbum;
        TBuf8<16> iId;
        TInt iSecs;
        TInt iRank;                         // its album's place in AlbumOrder
        TBool iHires;
        };
    struct TAlbum { TInt iFirst, iCount; TPtrC iTitle, iArtist; };
    CGpuHost(CUiView& aView, MUiModel& aModel, RFs& aFs) : iView(aView), iModel(aModel), iFs(aFs) {}
    void GroupL(CLocalScan& aScan);
    static void AlbumsL(const RPointerArray<CSong>& aSongs, RArray<TAlbum>& aOut, TBool aSplit);
    void ResetSongs();
    // what the flow shows of this phone: everything, or the hi-res songs alone
    const RPointerArray<CSong>& Songs() const { return iHiresOn ? iHrSongs : iSongs; }
    const RArray<TAlbum>& Albums() const { return iHiresOn ? iHrAlbums : iAlbums; }
    static TInt AlbumOrder(const CSong& a, const CSong& b);
    static TInt RawOrder(const CSong& a, const CSong& b);
    void RankL();
    static TInt Order(const CSong& a, const CSong& b);
    static TInt FlowOrder(const TAlbum& a, const TAlbum& b);
    void AlbumItemsL(TInt aAlbum, RPointerArray<CUiItem>& aOut);
    static TInt LostCb(TAny* aSelf);
    CUiView& iView;
    MUiModel& iModel;
    RFs& iFs;
    RLibrary iLib;
    TBool iLoaded, iTurned;
    TInt iFails;
    MGpuUi* iUi;
    CAsyncCallBack* iLostCb;
    TInt iGen;
    RPointerArray<CSong> iSongs;            // by album, then title
    RArray<TAlbum> iAlbums;                 // by artist, then title
    RPointerArray<CSong> iHrSongs;          // the hi-res ones of iSongs (not owned)
    RArray<TAlbum> iHrAlbums;
    TBool iHiresOn;
    RPointerArray<CUiShelf> iHome;          // the rows of Home the flow can show (the model's)
    TInt iSource;
    TBool iOnline;                          // the flow shows YouTube Music, never the phone's albums
    };
#endif
