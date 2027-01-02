// real_model: the MUiModel the app runs on. It ties the UI (ui_*) to the
// service layer (CService: YouTube Music, settings, library, local music,
// thumbnails, scrobbling) and the player (CPlayer). Behaviour follows
// pys60/appcore.py: radio for single songs, list play inside lists, autoplay,
// lyrics/related on demand, likes (phone + account), menus as list popups.
// Also the UI's thumbnail source (CService::Thumbs disk cache -> CUiThumbs).
#ifndef REAL_MODEL_H
#define REAL_MODEL_H
#include <e32base.h>
#include <f32file.h>
#include <badesca.h>
#include "ui_model.h"
#include "service.h"
#include "player.h"
#include "peq.h"
#include "about_view.h"
#include "hscard.h"
#include "alarm.h"
#include "karaoke_view.h"
#include "videomode.h"

class CUiThumbs;

// one group (artist / album / folder / language) of the local music; the name points into the songs
struct TLocGroup { TPtrC iName; TInt iCount; TInt iFirst; };

// flag file: present = the next start runs CUiFakeModel + the scroll test once (UI test mode)
_LIT(KFakeUiFlag, "E:\\Data\\RetroYTMN\\fakeui.txt");

class CRealModel : public CBase, public MUiModel, public MServiceObserver, public MPlayerObserver,
                   public MLocalScanObserver, public MThumbObserver, public MUiThumbSource, public MAboutObserver,
                   public IExportTagger, public MVideoModeHost, public MVideoDlObserver, public MWakeAlarmObserver, public MKaraokeHost
    {
public:
    static CRealModel* NewL(RFs& aFs);
    ~CRealModel();
    void SetThumbs(CUiThumbs* aThumbs) { iUiThumbs = aThumbs; }
    void StartL();                                  // after the view exists
    void SetForeground(TBool aFg);

    // ---- MUiModel
    void SetObserver(MUiModelObserver* aObs) { iObs = aObs; }
    TInt Feed(TInt aFeed, const RPointerArray<CUiShelf>*& aShelves);
    void Request(TInt aFeed, const CUiItem* aItem, const TDesC& aQuery, TInt aFilter);
    const TDesC& FeedError(TInt aFeed);
    const CUiItem* Current() { return iCurrent; }
    TInt PlayState();
    TInt PositionMs();
    TInt DurationMs();
    TInt AvailableMs();
    TInt BufferingPercent() { return VideoOn() ? -1 : iPlayer->BufferPercent(); }
    void VideoText(TDes& aOut);
    void LibraryItemsL(TInt aPivot, TBool aHiRes, RPointerArray<CUiItem>& aItems, TDes& aEmpty);
    TInt HiResSongs();
    void LocalFindL(const TDesC& aQuery, TInt aMax, RPointerArray<CUiItem>& aItems);
    TInt LocalMatches(const TDesC& aQuery);
    CUiFeedKeep* KeepFeed(TInt aFeed);
    void RestoreFeed(TInt aFeed, CUiFeedKeep* aKeep);
    TBool Shuffle() { return iPlayer->Queue().Shuffle(); }
    TInt Repeat() { return iPlayer->Queue().Repeat(); }
    TInt VolumePermille() { return iPlayer->VolumePm(); }
    TInt PlayerFormat(TDes& aOut);
    TInt AvMode();
    TInt VideoHeight() { return VideoOn() ? iVideoMode->Height() : 0; }
    TBool VideoBar() { return iVideoMode && iVideoMode->Mini(); }
    void PlaceVideoBar(const TRect& aRect, TInt aTurn) { if (iVideoMode) { iVideoMode->SetTurn(aTurn); iVideoMode->PlaceMini(aRect); } }
    // MVideoModeHost (the player's Song / Video switch)
    void VmToast(const TDesC& aText) { Toast(aText); }
    void VmChanged() { Notify(EChgPlayer); }
    CUiFonts* VmFonts() { return iHost ? iHost->HostFonts() : NULL; }
    TDisplayMode VmMode() { return iHost && iHost->HostMode() ? (TDisplayMode)iHost->HostMode() : EColor16MU; }
    void VmVolume(TInt /*aStep*/) {}            // CPlayer::SetVolume saves it (PlayerVolumeChanged)
    TInt VmChoose(const TDesC& aTitle, const MDesCArray& aOptions) { return Choose(aTitle, aOptions); }
    TBool VmSameMoment();
    void VmClosePlayer() { if (iHost) iHost->HostPlayerClose(); }
    void VmPosition() { Notify(EChgPosition); }
    TBool VmBare() { return iHost && iHost->HostOwnVideo(); }
    void VmPointer(const TPointerEvent& aEvent) { if (iHost) iHost->HostPointer(aEvent); }
    TInt VmHeight() { return iVideoHeight; }
    void VmSetHeight(TInt aHeight) { iVideoHeight = aHeight; }
    void VmRestoreRotation();
    TInt VmNextVideo();
    // MVideoDlObserver
    void VdProbed(TInt aErr, const TDesC& aMsg);
    void VdProgress();
    void VdDone(const TQItem& aSong, TInt aErr, const TDesC& aMsg);
    void AvModeL(TInt aArg);
    TInt Queue(const RPointerArray<CUiItem>*& aItems) { aItems = &iQueue; return iPlayer->Queue().Index(); }
    TInt Lyrics(const CUiLyrics*& aLyrics);
    TBool Liked(const CUiItem& aItem);
    void PlayItemsL(const RPointerArray<CUiItem>& aItems, TInt aIndex, TBool aShuffle);
    void Command(TInt aCmd, const CUiItem* aItem, TInt aArg);
    TInt Setting(TInt aKey);
    void SetSetting(TInt aKey, TInt aValue);
    void SetHost(MUiHost* aHost) { iHost = aHost; }
    TBool RowsL(TInt aPage, RPointerArray<CUiRow>& aRows);
    TBool UiAction(TInt aAct, TInt aArg, const CUiItem* aItem);
    TInt Strings(TInt aWhich, const RPointerArray<HBufC>*& aOut);
    TBool CanMore(TInt aFeed);
    void More(TInt aFeed);
    TBool MoreBusy(TInt aFeed);
    TInt DownloadMark(const CUiItem& aItem);
    TInt VideoLoading(const CUiItem& aItem, TDes& aLine);
    TInt VideoNow(const CUiItem* aSong);
    void VideoTotals(TInt& aCount, TInt& aMb);
    CLocalScan* LocalMusic();
    CUiItem* LocalSongL(const TDesC8& aId);
    TInt CoverSrc(const TDesC8& aId, TDes& aFile, TDes& aSong);
    void Bulk(TInt aOp, const RPointerArray<CUiItem>& aItems);
    TBool Eq(TUiEq& aOut);
    void SetEq(TInt aWhat, TInt aArg, TInt aValue);

    // ---- MUiThumbSource
    void FetchThumb(const TDesC8& aUrl);
    TInt NetPending();                  // heartbeat
    void NetIdleTick();                 // once a second: close the idle connection while music plays (radio coexistence)

private:
    TBool VideoOn();
    void GroupRowsL(TInt aKind, TBool aHiRes, RPointerArray<CUiItem>& aItems);
    TInt PlayableCount(const RQItemArray& aItems);
    void PlaylistRowsL(RPointerArray<CUiItem>& aItems);
    void PlayGroupL(const CUiItem& aItem, TInt aHow);
    void SleepRow(TDes& aOut);
    TBool iLibQuiet;                   // the account's playlists for the library, asked for by nobody
    void WentOffline();
    void SaveResume();
    void RestoreResume();
    CRealModel(RFs& aFs);
    void ConstructL();

    // MServiceObserver
    void HomeReady(TInt aReq, const yt::Home& aHome, TBool aMore);
    void ExploreReady(TInt aReq, const yt::Vec<yt::Shelf>& aShelves);
    void SearchReady(TInt aReq, const yt::Vec<yt::Item>& aItems, const yt::Str& aCont, TBool aMore);
    void SuggestReady(TInt aReq, const yt::Vec<yt::Str>& aTexts);
    void PageReady(TInt aReq, TReqKind aKind, const yt::Page& aPage);
    void PageMoreReady(TInt aReq, const yt::Vec<yt::Item>& aItems, const yt::Str& aCont, TBool aNew);
    void QueueReady(TInt aReq, const yt::Vec<yt::Item>& aItems);
    void LyricsReady(TInt aReq, TBool aFound, const yt::Lyrics& aLyrics);
    void LibraryReady(TInt aReq, TLibraryKind aKind, const yt::Vec<yt::Shelf>& aShelves, const yt::Str& aCont);
    void AccountReady(TInt aReq, TBool aSignedIn, const yt::Account& aAccount);
    void ActionDone(TInt aReq, TReqKind aKind, TBool aOk, const yt::Str& aExtra);
    void ServiceError(TInt aReq, TReqKind aKind, const TDesC& aMsg);
    // MPlayerObserver
    void PlayerStateChanged(TPlayerState aState);
    void PlayerPosition(TInt aPosMs, TInt aDurMs, TInt aAvailMs);
    void PlayerTrackEnded(const TQItem& aItem);
    void PlayerError(TInt aCode, const TDesC& aMsg);
    void PlayerTrackChanged(TInt aIndex, const TQItem& aItem);
    void PlayerChanged();
    void PlayerVolumeChanged(TInt aStep);
    void PlayerNeedMore(const TQItem& aLast);
    void PlayerSleepFired();
    void PlayerButton(const TDesC& aWhat);
    void AboutClosed();
    void AlbumFixLoadL();
    void AlbumFixSave();
    void AlbumFixApply();               // set CLocalSong::iAlbumFix from what was looked up
    TBool AlbumSuspect(TInt aIndex);    // the album tag only names the folder of a mixed set
    void AlbumSuspectsL();              // fill iAlbumSuspects once per scan
    void AlbumFixKick();                // start the next lookup when online
    void AlbumFixDone(const yt::Vec<yt::Item>* aItems);
    static TInt AlbumTimerCb(TAny* aSelf);
    // MLocalScanObserver
    void LocalScanDone(TInt aErr);
    // MThumbObserver
    void ThumbReady(const TDesC8& aUrl);
    void ThumbFailed(const TDesC8& aUrl);
    void ThumbDropped(const TDesC8& aUrl);
    // IExportTagger
    void FileName(const TDesC& aTitle, const TDesC& aArtist, const TDesC& aAlbum, TDes& aOut);
    HBufC8* Id3HeaderL(const TDesC& aTitle, const TDesC& aArtist, const TDesC& aAlbum);

    // glue
    CUiItem* ItemL(const yt::Item& aItem, const yt::Str* aThumb = NULL);
    CUiItem* ItemL(const TQItem& aItem);
    void ToQ(const CUiItem& aItem, TQItem& aOut);
    void ShelvesL(const yt::Vec<yt::Shelf>& aIn, RPointerArray<CUiShelf>& aOut, const yt::Str* aThumb);
    void SetFeed(TInt aFeed, RPointerArray<CUiShelf>& aNew, TInt aState);   // takes the shelves
    void SetFeedError(TInt aFeed, const TDesC& aPrefix, const TDesC& aMsg);
    void Busy(TInt aFeed, TInt aReq);
    void Notify(TInt aWhat, TInt aFeed = -1);
    void Toast(const TDesC& aText);
    void SyncPlayer(TBool aForce);
    void ReloadRoots();
    void LoadHome();
    void ThumbPump();
    void DeleteLocalL(const CUiItem& aIt);  // "Delete from phone..."
    void HiresRowL(RPointerArray<CUiItem>& aItems, const char* aId, TInt aHi, TInt aAll);
    void EditLocalL(const CUiItem& aIt);    // "Edit song info..."
    void BookmarksMenuL();                  // the player menu's "Bookmarks..."
    void ShowInfoL(const TDesC& aTitle, const TDesC& aText);
    void StatsL();                          // Library > Listening stats
    void BackupMenuL();                     // Settings > Back up or restore
    // karaoke mode (MKaraokeHost)
    TInt KaraokeLyrics(const CUiLyrics*& aLyrics) { return Lyrics(aLyrics); }
    TInt KaraokePosMs();
    TInt KaraokeDurMs();
    void KaraokeTitle(TDes& aTitle);
    TInt KaraokeVoice();
    void KaraokeToggleVoice();
    void KaraokeClosed();
    void KaraokeOpenL();
    void KaraokeVoiceNow(TBool aOn);
    // the wake-up alarm
    void WakeAlarmFired();
    void AlarmMenuL();
    TBool AlarmTimeL(TInt& aMin);           // hour, then minutes; EFalse = cancelled
    void AlarmRow(TDes& aSub);
    static TInt AlarmRampCb(TAny* aSelf);
    void AlarmRamp();
    void UpdateCard();                      // the home screen widget's card
    void CardCover(const TDesC8& aUrl);     // a cover came: the card's?
    void RegionSub(TDes& aOut);
    static TInt ThumbCb(TAny* aSelf);
    static TInt DeferCb(TAny* aSelf);
    void ScrobbleTick();

    // actions
    void PlayRadioL(const CUiItem& aItem);
    void PlayPlaylist(const CUiItem& aItem);
    void ToggleLike(const CUiItem& aItem);
    void Dislike(const CUiItem& aItem);
    void ItemMenuL(const CUiItem& aItem);
    void SongInfoL(const CUiItem& aItem);
    void QueueMenuL(TInt aIndex);
    void PlayerMenuL();
    void AppMenuL();
    void AccountMenuL();
    void AddToPlaylistL(const CUiItem& aItem);
    void BulkL(TInt aOp, const RPointerArray<CUiItem>& aItems);
    void ChoosePlaylistL();
    void ToggleDownload(const CUiItem& aItem);
    // the menu rows of what a song has on the phone or can get; their ids are TDlRow
    enum TDlRow { EDlAsk = 100, EDlSong, EDlVideo };
    void DlRowsL(const CUiItem& aItem, RArray<TInt>& aWhat, CDesCArray& aRows);
    TBool DlRowL(TInt aRow, const CUiItem& aItem);
    void AskDownloadL(const CUiItem& aItem, TBool aVideoOnly);
    void DownloadSheetL();
    static TInt SheetCb(TAny* aSelf);
    static TInt NextVideoCb(TAny* aSelf);
    TInt VideoOf(const CUiItem& aItem);            // index in iVidDl of its video, -1 none
    TBool VideoSaved(const CUiItem& aItem);
    void VideoSub(TInt aI, TDes& aOut);            // "360p, 25 MB"
    CUiItem* VideoItemL(TInt aI);
    void VideoMenuL(TInt aI);
    void PlaySavedL(TInt aI);
    void RefreshDownloads();
    void DownloadsSub(TDes& aOut);
    TInt ChooseIt(const TDesC& aTitle, const MDesCArray& aOptions);
    CVideoDl* iVidDl;
    CAsyncCallBack* iSheetCb;       // the download sheet, once its choices are known
    CAsyncCallBack* iNextVidCb;
    CUiItem* iDlItem;               // the song it is for
    TBool iDlVideoOnly;
    TInt iDlErr;
    TBuf<80> iDlMsg;
    TInt iModal;                    // menus and keyboards open now
    TBool iSheetDue;
    TBuf<24> iVidRun;               // the song whose video was opened from the list of videos
    void SleepMenuL();
    void LibraryL(TInt aArg);
    void YtLibrary(TLibraryKind aKind);
    void OpenListL(TInt aKey, TBool aReplace);
    void OpenListSoonL(TInt aKey, const TDesC& aTitle);   // page + "Loading..." now, rows from an async callback
    void OpenLocalHubSoonL(TInt aArg);
    static TInt SoonCb(TAny* aSelf);
    CAsyncCallBack* iSoon;
    TInt iSoonKey;
    void KeptSubL(CUiItem& aIt, const TQItem& aQ);
    TBool IsHiresId(const TDesC& aId);
    RArray<TUint> iHiresIds;
    TInt iHiresGen;
    TBool iHiresMade;
    void LocalHubKeptL(RPointerArray<CUiItem>& aItems);
    void ApplyOfflineRoot();
    CUiItem* LocalItemL(const CLocalSong& aS);
    yt::Str iScrId, iScrT, iScrA, iScrAl;   // scratch for LocalItemL
    const RArray<TLocGroup>& LocGroupsL(TInt aKind, TBool aHiRes);
    void HiresCountsL(TInt& aSongs, TInt& aArtists);
    RArray<TLocGroup> iLocG[10];       // kept groups: kinds 0-4, then the same of the hi-res songs
    TInt iLocGGen[10];                 // CLocalScan::Gen() they were built for (0 = none)
    void LocalHubL(RPointerArray<CUiItem>& aItems);
    void LocalSelL(RPointerArray<CUiItem>& aItems, TDes& aTitle);
    void LocalOpenL(const CUiItem& aItem);
    CUiItem* LocRowL(TInt aKind, const char* aId, const TDesC& aTitle, const TDesC& aSub, const char* aThumb, TUint32 aColor);
    HBufC8* iLocalSel;                 // the hub row whose list is open
    void SettingL(TInt aArg);
    void MusicDirsL();
    void DownloadDirL();
    TBool PickFolderL(const TDesC& aTitle, const TDesC& aStart, TDes& aOut);
    void AccessPointL();
    void SignIn(TBool aQuiet);
    void SignOutL();
    void LocalSub(TDes& aOut);
    void DirsSub(TDes& aOut);
    void SleepSub(TDes& aOut);
    TInt Choose(const TDesC& aTitle, const MDesCArray& aOptions);
    TBool QueryText(const TDesC& aPrompt, TDes& aText);

    RFs& iFs;
    CService* iSvc;
    CPlayer* iPlayer;
    MUiModelObserver* iObs;
    MUiHost* iHost;
    CUiThumbs* iUiThumbs;
    TBool iFg;
    TBool iStarted;
    TBuf<64> iLocalQuery;               // the phone-music search (EKeyLocalFind page)
    TBool iButtonTest;
    CAboutView* iAbout;                 // the About screen while it shows
    CHsCard* iCard;                     // home screen widget (NULL: helper not installed)
    CBookmarks* iMarks;                 // loaded at the first use
    CWakeAlarm* iAlarm;
    CKaraokeView* iKaraoke;             // karaoke mode while it shows
    TBool iKaraokeVoice;                // the singer's voice is to be turned down
    CPeriodic* iAlarmRamp;              // 30 s from quiet to the set volume
    TInt iAlarmStep;
    // albums looked up online for files whose album tag only names their folder (albums.txt)
    CDesCArrayFlat* iAlbumIds;          // "loc:xxxxxxxx"
    CDesCArrayFlat* iAlbumNames;        // the album, "" = looked up, none found
    TBool iAlbumLoaded;
    TInt iAlbumReq;                     // the lookup running (0 = none)
    TBuf<16> iAlbumSong;                // its song's id
    TUint iAlbumAt;                     // when it was sent (NTickCount)
    CPeriodic* iAlbumTimer;
    RArray<TInt> iAlbumSuspects;        // scan indexes of folder-dump songs, for iAlbumSuspGen
    TInt iAlbumSuspGen;
    yt::PeqSet iEqProfileSet;            // the IEM / headphone profile's filters (n 0 = none)                  // Settings > Headset button test: a message for every button (not saved)
    TBool iOfflineSwitched;             // showed the phone's music once this session

    // feeds
    RPointerArray<CUiShelf> iShelves[EFeedCount];
    TInt iState[EFeedCount];
    TInt iReq[EFeedCount];
    HBufC* iErr[EFeedCount];
    yt::Str iHomeCont, iSearchCont;
    TInt iMoreReq;                  // home / search next page in flight (0 none)
    RPointerArray<HBufC8> iChipParams;
    RPointerArray<HBufC> iChipNames;
    TInt iChip;                     // selected home chip, -1 none
    HBufC* iQuery;
    TInt iFilter;
    TInt iSuggestReq;
    RPointerArray<HBufC> iSuggest;
    RPointerArray<HBufC> iEqNames;      // the equaliser's preset names
    TInt iEqHas;                        // the sound effects last reported to the screens
    void SaveEq();
    void ApplySoftEq();
    TBool LyricsFromFile(const TQItem& aItem);   // the song's own .lrc, or lyrics kept from before
    void KeepLyrics(const yt::Lyrics& aLy);      // for iLyricsFor, in <data dir>lyrics\                  // the app's own equaliser (hi-res path) and the profile for the phone's
    void LoadEqProfile();                // st.iEqProfile -> iEqProfileSet
    void ChooseEqProfileL();
    HBufC8* iDetailId;
    yt::Str iDetailCont;            // next page of the detail page's song list ("" none)
    TBool iDetailContNew;
    TInt iDetailMoreReq;
    TBuf<24> iRelatedFor;

    // player mirror
    CUiItem* iCurrent;
    CVideoMode* iVideoMode;     // the Song / Video switch's video side (made on its first use)
    TInt iVideoHeight;          // video quality (360p unless changed in the video's menu)
    RPointerArray<CUiItem> iQueue;
    CUiLyrics* iLyrics;
    TInt iLyricsState;
    TInt iLyricsReq;
    TBuf<24> iLyricsFor;
    TInt iLastSec;
    TInt iScrobbleSec;
    TTime iSleepEnd;                // sleep timer display (0 = off)
    TBool iSleepAtEnd;

    // requests
    enum { ENextRadio = 0, ENextAppend, ENextPlay };
    TInt iNextReq, iNextMode;
    TBuf<24> iNextFor;
    TInt iLibReq;
    TBool iLibChoose;               // library answer feeds the add-to-playlist chooser
    TInt iAccountReq;
    TBool iAuthQuiet;
    TBool iScanLoud;
    yt::Vec<yt::Item> iYtPlaylists;
    TBool iHavePlaylists;
    HBufC8* iAddVid;                // song(s) waiting for the playlist chooser (ids joined with ',')
    TInt iAddCount;
    CAsyncCallBack* iDefer;

    // thumbnails for the UI
    RPointerArray<HBufC8> iThumbQ;
    CAsyncCallBack* iThumbCb;
    };
#endif
