// player.h: native port of pys60/player.py: queue, shuffle/repeat, history, cache
// index, progressive HLS download appended to <cache>\<id>.aac, playback through
// CMdaAudioPlayerUtility (MMF) opened once START_SECS are available, auto-refetch of a broken
// cached file once, local files, export to the download folder, prefetch of the
// next song, offline songs, sleep timer, and the RemCon volume keys.
// Network and parsing come in through symbian/player_io.h (no net.h / core/ here).
// Everything runs on the UI thread's active scheduler.
#ifndef YT_PLAYER_H
#define YT_PLAYER_H
#include <e32base.h>
#include <f32file.h>
#include <mdaaudiosampleplayer.h>
#include "queue.h"
#include "multipress.h"
#include "cache.h"
#include "player_io.h"
#include "volkeys.h"
#include "soundfx.h"
#include "pcm_audio.h"

enum TPlayerState { EPlayIdle = 0, EPlayLoading, EPlayPlaying, EPlayPaused, EPlayError };
enum TDownloadState { EDlsNone = 0, EDlsQueued, EDlsLoading, EDlsDone, EDlsPartial, EDlsError };

class MPlayerObserver
{
public:
    virtual void PlayerStateChanged(TPlayerState aState) = 0;
    // about 4 times a second while playing
    virtual void PlayerPosition(TInt aPosMs, TInt aDurMs, TInt aAvailMs) = 0;
    // natural end of a song, before the next one starts
    virtual void PlayerTrackEnded(const TQItem& aItem) = 0;
    virtual void PlayerError(TInt aCode, const TDesC& aMsg) = 0;
    // optional (default: ignore)
    virtual void PlayerTrackChanged(TInt /*aIndex*/, const TQItem& /*aItem*/) {}
    virtual void PlayerChanged() {}                       // queue/download/buffer state changed (py changed())
    virtual void PlayerVolumeChanged(TInt /*aStep 0..10*/) {} // caller persists it
    virtual void PlayerNeedMore(const TQItem& /*aLast*/) {}   // autoplay/radio: fill the queue
    virtual void PlayerSleepFired() {}
    virtual void PlayerButton(const TDesC& /*aWhat*/) {}      // a headset / volume button arrived (button test)
};

class CDownload;

class CPlayer : public CBase,
                public MMdaAudioPlayerCallback,
                public MPcmAudioObserver,
                public MResolveObserver,
                public MSegmentObserver,
                public MVolKeyObserver
{
public:
    // aDataDir: app folder on the card, e.g. "E:\\RetroYTM\\" (cache\ under it, history.txt, downloads.txt).
    // aSrc/aFetch may be NULL (local files only).
    static CPlayer* NewL(MPlayerObserver& aObs, RFs& aFs, const TDesC& aDataDir,
                         IStreamSource* aSrc, ISegmentFetcher* aFetch);
    ~CPlayer();

    // ---- playback
    TInt PlayFile(const TDesC& aPath);                    // single local file; queue = just that file
    void PlayQueueL(const RQItemArray& aItems, TInt aIndex);
    void Jump(TInt aIndex);
    void Next();
    void SetOffline(TBool aOn) { iOffline = aOn; }        // offline mode: only what is on the phone plays
    TBool CanPlay(const TQItem& aItem);
    void Prev();                                          // restart if >4 s in
    void Toggle();                                        // play/pause/restart
    void Pause();
    void Resume();
    void Stop();                                          // closes audio, state Idle
    void PrepareAt(TInt aMs);                             // after PlayQueueL: paused at aMs (resume at start)
    void Seek(TInt aMs);
    TInt PositionMs();
    TInt DurationMs();
    TInt AvailableMs();                                   // audio downloaded so far
    TInt BufferPercent();                                 // 0..100 while downloading, -1 when complete
    TPlayerState State() const { return iState; }
    const TDesC& Message() const { return iMessage; }
    TInt LoudnessCb();                                    // 1/100 dB or KNoLoudness

    // ---- queue
    const CQueue& Queue() const { return *iQ; }
    const TQItem* Current() const { return iQ->Current(); }
    void AddNextL(const TQItem& aItem);
    void AddLastL(const TQItem& aItem);
    void SetQueueTailL(const RQItemArray& aItems);
    TInt AppendItemsL(const RQItemArray& aItems);      // autoplay; returns added
    void RemoveAt(TInt aI);
    void MoveAt(TInt aI, TInt aDelta);
    void SetShuffleL(TBool aOn);
    TInt CycleRepeat();
    void SetRepeat(TInt aR);
    void SetAutoplay(TBool aOn) { iAutoplay = aOn; }
    const RQItemArray& History() const { return iHistory->Items(); }
    CPlayCounts& Plays() { return *iPlays; }
    CListenStats& Stats() { return *iStats; }
    TBool OnOwnPath() const { return iPcm != NULL; }       // the app's own decoders play this song (EQ, karaoke reach it)
    void ReopenHere();                                     // open the song again at this point (another path)

    // ---- volume (steps 0..10, caller persists)
    void SetVolume(TInt aStep);
    void SetVolumeStep(TInt aDelta);                      // +1 / -1
    TInt Volume() const { return iVolStep; }
    TInt VolumePm() const { return iVolPm; }
    void SetVolumePm(TInt aPm);                  // 0..1000, says nothing (a finger is on the slider)
    CVolKeys& VolKeys() { return *iVol; }
    // ---- sound effects (equaliser, bass boost, stereo widening, loudness)
    CSoundFx& SoundFx() { return *iFx; }
    TInt StartVolumeKeys() { return iVol ? iVol->Start() : KErrNotSupported; }
    void SetHoldSkip(TBool aOn) { if (iVol) iVol->SetHoldSkip(aOn); }   // hold volume = next / previous song
    void SetMultiPress(TBool aOn);                         // headset button twice = next, three times = previous
    // volume levelling: loud songs are turned down towards the quiet ones (ReplayGain tags of
    // files on the phone, the service's loudness for streams). aReader reads a file's gain
    // (CLocalScan::FileGainCb); NULL = streams only.
    typedef TInt (*TGainReader)(RFs& aFs, const TDesC& aPath);
    void SetLevelling(TBool aOn, TGainReader aReader);
    TInt LevelPm() const { return iLevelOn ? iLevelPm : 1000; }      // the factor now applied, 1/1000
    // the video screen while it is shown: the volume and media keys go there
    void SetKeyTarget(MVolKeyObserver* aTarget) { iKeyTarget = aTarget; }

    // ---- sleep timer
    void SetSleepMinutes(TInt aMin);                      // 0 = off
    void SetSleepAtEnd(TBool aOn) { iSleepAtEnd = aOn; SetFade(1000); }
    void SetXfade(TInt aSecs);                             // fade between songs, 0 = off
    void SetRampPm(TInt aPm);                              // the wake-up alarm's slow start, 1/1000
    TBool SleepActive() const { return iSleepMin > 0 || iSleepAtEnd; }

    // ---- cache / offline songs / export
    void SetExportDir(const TDesC& aDir);                 // "" = keep in app storage
    void SetTagger(IExportTagger* aTagger) { iTagger = aTagger; }
    TBool IsCached(const TDesC& aId);
    TBool IsSaved(const TDesC& aId);                      // complete file on card
    TBool IsDownload(const TDesC& aId) const;
    TDownloadState DownloadState(const TDesC& aId);
    TInt Download(const TQItem& aItem);                   // 1 = queued, 0 = already
    void RemoveDownload(const TDesC& aId);
    TInt RetryDownloads();
    TInt ExportSaved();                                   // move saved songs to the export dir
    const RQItemArray& Downloads() const { return iDownloads; }
    TInt ClearCache();
    // a finished song on the card (download or cache): its file size and length, for the
    // quality label. EFalse when there is none (or it is still loading).
    TBool KeptFile(const TDesC& aId, TInt& aBytes, TInt& aMs);

private:
    CPlayer(MPlayerObserver& aObs, RFs& aFs, IStreamSource* aSrc, ISegmentFetcher* aFetch);
    void ConstructL(const TDesC& aDataDir);

    // MMF callbacks
    virtual void MapcInitComplete(TInt aError, const TTimeIntervalMicroSeconds& aDuration);
    virtual void MapcPlayComplete(TInt aError);
    // PCM backend callbacks
    virtual void PcmOpened(TInt aError, TInt aDurMs);
    virtual void PcmCompleted(TInt aError);
    TBool IsPcmPath(const TDesC& aPath);
    // network
    virtual void ResolveDone(TInt aTag, TInt aErr, const CStreamInfo* aInfo);
    virtual void SegmentDone(TInt aTag, TInt aErr, const TDesC8& aAdts);
    // volume keys
    virtual void VolumeKey(TInt aDir);
    virtual void MediaKey(TInt aCmd);
    virtual void KeyEvent(const TDesC& aWhat);

    static TInt TickCb(TAny* aPtr);
    void Tick();
    void UpdateTimer();
    void SetState(TPlayerState aS);
    void SetError(TInt aCode, const TDesC& aMsg);
    void Changed();
    void StartL(TInt aIndex);
    void MaybeOpen();
    void OpenAudio(const TDesC& aPath, TInt aSecsMs);
    void CloseAudio();
    void HandleOpenFail(TInt aErr);
    void ApplyVolume();
    void SetFade(TInt aPm);
    static TInt XfadeCb(TAny* aSelf);
    void XfadeStep();
    void XfadeArm();
    static TInt PressCb(TAny* aSelf);
    void PressDue();
    void UpdateLevel(const TDesC& aPath);
    void EndOfTrack();
    void SongPathFor(const TQItem& aItem, TDes& aOut);
    TBool CachedItem(const TQItem& aItem);
    TBool IsLocal(const TQItem& aItem) const { return aItem.iPath.Length() > 0; }
    TBool CurDl();                                        // iDl is the current song's download
    // downloads
    CDownload* StartDownload(const TQItem& aItem, TInt aPri);
    void DeleteDl(CDownload*& aD);
    CDownload* FindDl(TInt aTag);
    void FailDl(CDownload* aD, const TDesC& aWhy);
    void LogFirstAudio();
    void NextSeg(CDownload* aD);
    void DownloadDone(CDownload* aD);
    void Prefetch();
    void DropPrefetch();
    void Pump();
    void SaveCacheL();
    void Export(const TQItem& aItem);
    static TBool KeepOffline(const TDesC& aId, TAny* aCtx);
    void WantMore();

    MPlayerObserver& iObs;
    RFs& iFs;
    IStreamSource* iSrc;
    ISegmentFetcher* iFetch;
    IExportTagger* iTagger;
    CQueue* iQ;
    CCache* iCache;
    CHistory* iHistory;
    CPlayCounts* iPlays;           // Most played
    CListenStats* iStats;          // listening time
    TBool iCounted;                // this song's play is counted
    CVolKeys* iVol;
    MVolKeyObserver* iKeyTarget;   // video screen while shown
    CSoundFx* iFx;
    CPeriodic* iTimer;
    CMdaAudioPlayerUtility* iAudio;
    CMdaAudioPlayerUtility* iDead;   // closed in a callback, deleted later
    CPcmAudio* iPcm;
    CPcmAudio* iPcmDead;             // closed in a callback, deleted later
    TBool iPcmReady;
    TFileName iDataDir, iExportDir;
    TPlayerState iState;
    TBuf<96> iMessage;
    TInt iPosMs, iOpenedMs, iAudioDurMs, iLocalDurMs;
    TBool iOffline;
    TBool iWantPlay, iOpening, iAudioReady, iAutoplay, iSleepAtEnd;
    TInt iFails, iErrTicks, iVolStep, iVolPm, iNextTag, iSleepMin, iTickCount;
    TBool iLevelOn;                 // volume levelling switch
    TInt iLevelPm;                  // this song's levelling factor, 1/1000 (1000 = as it is)
    TInt iFadePm;                   // the sleep timer's fade-out, 1/1000
    TInt iXfadeMs;                  // fade between songs (0 off)
    TInt iRampPm;                   // the wake-up alarm's slow start
    yt::MultiPress iMulti;          // headset button: 1, 2 or 3 presses
    CPeriodic* iPressTimer;         // the end of the presses' window
    TInt iXfadePm;                  // its factor now, 1/1000
    TBool iAutoNext;                // the song was started by the one before ending (fade it in)
    TBool iStartAuto;               // EndOfTrack -> StartL
    CPeriodic* iXfadeTimer;         // 50 ms steps while a fade runs
    TGainReader iGainReader;
    TUint iLastToggleTick;
    TInt iStallPos, iStallTicks, iStallStage;   // stuck-playback watchdog (Bluetooth sinks can stall the decoder)
    TInt iSleepUntilTick;
    TBuf<24> iMoreFor;
    CDownload* iDl;      // current song
    CDownload* iPre;     // next song
    CDownload* iBg;      // song saved for offline
    RQItemArray iDlq;
    RQItemArray iDownloads;
    RArray<TBuf<24> > iRefetched;
    TInt64 iTapUs;          // StartL time of a not-local song until its first audio (0 = none)
    const char* iTapHow;    // stream / prefetched / cached ...
};
#endif
