// settings.h: persisted settings (settings.txt) and the library (likes.txt, recent searches)
// under E:\Data\RetroYTMN\. Plain "key=value" UTF-8 lines. History / offline lists are owned by
// CPlayer (history.txt, downloads.txt in the same folder); LoadHistoryL / LoadOfflineL read them.
#ifndef YT_SETTINGS_H
#define YT_SETTINGS_H
#include <e32base.h>
#include <f32file.h>
#include "queue.h"
#include "cache.h"
#include "ytstr.h"

_LIT(KDataDirDefault, "E:\\Data\\RetroYTMN\\");

// App data folder: E:, then F:, then C: only as a last resort (phones without a card). Fills aDir,
// returns ETrue when it is on C: (callers then keep their caches small).
TBool YtPickDataDir(RFs& aFs, TDes& aDir);

// the interface (yt::UiStyle) before and without the service: read, or set and save
TInt YtUiStyle(RFs& aFs);
TInt YtSetUiStyle(RFs& aFs, TInt aStyle);

class CSettings : public CBase
{
public:
    static CSettings* NewL(RFs& aFs, const TDesC& aDir);   // loads (missing file = defaults)
    ~CSettings();
    TInt Save();                                            // writes now; an error is logged and returned

    // public state: change then call Save()
    TInt iVolumeStep;      // 0..10 (player volume)
    TInt iRepeat;          // TRepeat
    TBool iShuffle;
    TBool iAutoplay;
    TBool iRomanize;
    TBool iHighQuality;
    TBool iOmtpFix;                    // phase fix: CTIA headset in an OMTP jack (own PCM player only)
    TInt iSleepMin;        // default sleep timer minutes, 0 = off
    TInt iIap;             // 0 = default
    RPointerArray<HBufC> iMusicDirs;   // "F:\\Music\\" ...; defaults filled when empty
    TFileName iDownloadDir;            // "" = keep in app storage
    yt::Str iLbToken;                  // ListenBrainz user token
    yt::Str iVisitor, iClientVersion;  // cached session (see CYtSession)
    TInt iSessionAt;                   // unix seconds the session was fetched
    TInt iStartOn;                     // 0 = Home, 1 = On this phone
    TBool iOfflineMode;                // user switch: never start a network connection
    TBool iLastOffline;                // the last session found no network: start on the phone's music
    TBuf<24> iResumeId;                // last song (local id) and position, restored at start
    TInt iResumeMs;
    TInt iSortLiked;                   // track list sort (CUiPage TSort): liked music / other lists
    TInt iSortSongs;                // the library's songs
    TInt iSortOther;
    TBuf8<128> iEq;
    TBuf<64> iEqProfile;               // IEM / headphone profile file in <data dir>eq\ ("" = none)                    // equaliser and sound effects (core/eq.h EqFormat text)
    TInt iUiScale;                     // 0 Normal, 1 Large, 2 Larger (CUiView unit x1.0 / 1.15 / 1.3)
    TInt iStatusBar;                   // 1 = the phone status bar stays visible (default), 0 = hidden, full screen
    TInt iLyricsOffline;               // lyrics still load in offline mode when a connection is there: 1 (default) / 0
    TInt iLevel;                       // volume levelling: 1 on (default), 0 off
    TInt iXfadeSecs;                   // fade between songs: 0 off (default), 2..10 s
    TInt iAlarmOn;                     // wake-up alarm: 1 on, 0 off (default)
    TInt iAlarmMin;                    // its time, minutes after midnight (default 7:00)
    TInt iHoldSkip;                    // hold volume up / down = next / previous song: 1 on (default), 0 off
    TInt iMultiPress;                  // headset button: 2 presses = next, 3 = previous: 1 on (default), 0 off
    TInt iVideoStart;                  // the Video switch starts the video: 0 from its beginning, 1 at the song's moment
    TInt iVolBar;                      // Now Playing volume bar: 0 always, 1 only when changing volume
    TInt iRegion;                      // 0 = auto (phone locale), else an index into the region list (ytm.cpp)
    TInt iRotation;                    // screen rotation: -1 device default, 0 auto, 1 portrait, 2 landscape
    TInt iUiStyle;                     // yt::UiStyle: 0 not picked (asked at start, not written), 1 Modern, 2 Classic
    const TDesC& Dir() const { return iDir; }
    void SetMusicDirsDefault();
    void AddMusicDirL(const TDesC& aDir);
    void RemoveMusicDir(TInt aI);
private:
    CSettings(RFs& aFs) : iFs(aFs) {}
    void LoadL();
    void SaveL();
    RFs& iFs;
    TFileName iDir, iFile;
};

class CLibrary : public CBase
{
public:
    static CLibrary* NewL(RFs& aFs, const TDesC& aDir);
    ~CLibrary();
    // likes (cache of the liked songs, newest first; the account copy is separate)
    const RQItemArray& Likes() const { return iLikes; }
    TBool IsLiked(const TDesC& aId) const;
    TBool AddLikeL(const TQItem& aItem);        // ETrue if added
    TBool RemoveLike(const TDesC& aId);         // ETrue if it was there
    TBool ToggleLikeL(const TQItem& aItem);     // returns new liked state
    // recent searches, newest first, max 10
    const RPointerArray<HBufC>& Searches() const { return iSearches; }
    void AddSearchL(const TDesC& aQuery);
    void ClearSearches();
    // CPlayer's files (read-only snapshots)
    void LoadHistoryL(RQItemArray& aOut);
    void LoadOfflineL(RQItemArray& aOut);
private:
    CLibrary(RFs& aFs) : iFs(aFs) {}
    void LoadL();
    void SaveLikes();
    void SaveSearches();
    RFs& iFs;
    TFileName iDir;
    RQItemArray iLikes;
    RPointerArray<HBufC> iSearches;
};
#endif
