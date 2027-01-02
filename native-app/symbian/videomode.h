// videomode: the player's Song / Video switch. A tap on Video asks YouTube Music which music
// video goes with the song playing (core/vmap: the /next answer's counterpart and its segment
// map), then the song pauses and its video plays on RetroTube's video screen (ui_video,
// streamed by vfetch) from its beginning (or where it was left). Headphones (or Back) goes back to the song where it was
// paused; the song plays on if the video was playing. With the setting "Video starts: at the song's
// moment" the position goes along both ways instead.
// A swipe down makes the video a bar over the tabs: it plays on, a tap opens it again, X or a
// song that starts closes it (X: the song stays paused).
// No video for the song (or a file on the phone): "Video not available", the song plays on.
// The video's end, or Next, goes to the next song (as sound).
// Memory: one video at a time, 360p by default (the 808 plays it in its own media server);
// the audio player only pauses, so nothing of the song is loaded again.
// All callbacks run on the UI thread's active scheduler.
#ifndef YT_VIDEOMODE_H
#define YT_VIDEOMODE_H
#include <e32base.h>
#include "adapters.h"
#include "vfetch.h"
#include "ui_video.h"
#include "vmap.h"
#include "viddl.h"

class CPlayer;
class CUiCanvas;

class MVideoModeHost
{
public:
    virtual void VmToast(const TDesC& aText) = 0;
    virtual void VmChanged() = 0;                       // the switch's state changed: redraw
    virtual CUiFonts* VmFonts() = 0;
    virtual TDisplayMode VmMode() = 0;
    virtual void VmVolume(TInt aStep) = 0;              // the video screen's volume (0..10), to save
    virtual TInt VmChoose(const TDesC& aTitle, const MDesCArray& aOptions) = 0;   // -1 none
    virtual TInt VmHeight() = 0;                        // the video quality to ask for (360 default)
    virtual TBool VmSameMoment() = 0;                   // start at the song's moment (else from 0:00)
    virtual void VmSetHeight(TInt aHeight) = 0;
    // the video is over, or Next: 0 the next song, 1 the host opens another video, 2 nothing follows
    virtual TInt VmNextVideo() { return 0; }
    virtual void VmClosePlayer() = 0;                   // Now Playing away: the page under it
    virtual void VmRestoreRotation() = 0;               // the app's own rotation setting again
    // the picture alone inside the app's player, which draws and does the rest (graphics-chip screens)
    virtual TBool VmBare() { return EFalse; }
    virtual void VmPosition() {}                        // its place, state or message changed
    virtual void VmPointer(const TPointerEvent& /*aEvent*/) {}
};

class CThumbs;
class CVideoMode : public CBase, public MAvLookupObserver, public MVideoFetchObserver,
                   public MVideoScreenObserver, public MVideoPanel, public MVideoPreview
{
public:
    static CVideoMode* NewL(CNetHub& aHub, CYtSession& aSess, RFs& aFs, CPlayer& aPlayer, MVideoModeHost& aHost);
    ~CVideoMode();
    // the Video half of the switch: the song's video, if it has one (aIsVideo: the track is a video)
    void VideoL(const TDesC8& aId, const TDesC& aTitle, const TDesC& aArtist, TBool aIsVideo);
    void Song();                                        // the Song half: back to the song
    void Close() { if (iResolving) Song(); else if (Shown()) Leave(EFalse, EFalse); }    // the song stays paused
    TInt State() const;                                 // 0 song, 1 video, 2 looking for the video
    TBool Shown() const { return iScreen && iScreen->Shown() && !iLeaving; }
    TBool Mini() const { return Shown() && iScreen->Mini(); }
    TBool Bare() const { return iScreen && iScreen->Bare(); }
    TBool HasVideo() const { return iScreen->HasVideo(); }
    TBool Playing() const { return iScreen->Playing(); }
    TBool Held() const { return iScreen->Held(); }
    TInt PositionMs() const { return iScreen->HasVideo() ? iScreen->PositionMs() : iLastVideoMs; }
    TInt DurationMs() const { return iScreen->LengthMs(); }
    void SetSaved(MKeptVideos* aKept) { iFetch->SetSaved(aKept); }
    TInt Height() const { return iFetch->Height() ? iFetch->Height() : iHost.VmHeight(); }
    void Text(TDes& aOut) const { aOut.Copy(iScreen->Message().Left(aOut.MaxLength())); }
    void Toggle() { iScreen->Toggle(); }
    void Next() { Leave(ETrue); }
    void Seek(TInt aMs) { iLastVideoMs = aMs; iScreen->Seek(aMs); }
    void SetVolume(TInt aPm) { iScreen->SetVolumePm(aPm); }
    void SetTurn(TInt aTurn) { if (Bare()) iScreen->SetTurn(aTurn); }
    void QualityMenuL();
    void Know(const TDesC8& aSongId, const TDesC8& aVideoId);   // the song's video (one on the phone): nothing to ask
    TPtrC8 VideoIdOf(const TDesC8& aSongId) const { return iPairFor == aSongId ? TPtrC8(iVideoId) : TPtrC8(); }
    void PlaceMini(const TRect& aRect);                 // the video bar's place (empty: out of sight)
    void SongPlays();                                   // the song started: the video bar goes
    void TrackChanged();                                // the song changed: a pending look is dropped
    // seek previews (the video's storyboard sheets through the thumbnail cache)
    void SetThumbs(CThumbs* aThumbs) { iThumbs = aThumbs; }
    void ThumbReady(const TDesC8& aUrl);                // a sheet came: redraw the preview
    void Scrub(TInt aMs);               // the graphics-chip player's slider (-1: let go)
    // MVideoPreview
    CFbsBitmap* PreviewFrame(TInt aMs, TRect& aSrc);
    TBool HasPreview();

private:
    CVideoMode(CNetHub& aHub, CYtSession& aSess, RFs& aFs, CPlayer& aPlayer, MVideoModeHost& aHost);
    void ConstructL();
    void Enter();
    void Leave(TBool aNext, TBool aResume = ETrue);
    void DoLeave();
    void KeepPlace(TInt aMs);
    void EndLeave() { if (iLeaving) DoLeave(); }
    static TInt LeaveCb(TAny* aSelf) { static_cast<CVideoMode*>(aSelf)->DoLeave(); return 0; }
    void StartFetch(TInt aVideoMs);
    TInt AskHeight() { return iLower ? iLower : iHost.VmHeight(); }
    void MenuL();
    void AvFound(TBool aOk, const yt::AvPair& aPair);
    void Resolved(TBool aOk);
    // MVideoFetchObserver
    void FetchProgress(TInt aStage, TInt aPermille);
    void FetchDone(TInt aErr, const TDesC& aPath, const TDesC& aMsg);
    void FetchWindow(const TDesC& aPath, TInt aStartMs, TInt aOffsetMs, TInt aTotalMs, TBool aLast);
    // MVideoScreenObserver
    void VideoBack();
    void VideoMinimize();
    void VideoExpand();
    void VideoClose() { Leave(EFalse, EFalse); }
    void VideoEnded();
    void VideoNext();
    void VideoMenu();
    void VideoError(TInt aErr);
    void VideoStarted();
    void VideoVolume(TInt aStep);
    void VideoWindowEnded();
    void VideoSeek(TInt aMs);
    void VideoPosition(TInt aMs);
    void VideoChanged() { iHost.VmPosition(); }
    void VideoPointer(const TPointerEvent& aEvent) { iHost.VmPointer(aEvent); }
    // MVideoPanel: under the picture (portrait): the switch, the title and the artist
    void PanelAttach(MVideoPanelHost* aHost);
    void PanelResize(const TSize& aSize);
    CFbsBitmap* PanelBitmap();
    void PanelPointer(TInt aType, const TPoint& aPt);
    CFbsBitmap* PanelPoster(TInt /*aW*/) { return NULL; }
    CUiFonts* PanelFonts() { return iHost.VmFonts(); }
    TDisplayMode PanelMode() { return iHost.VmMode(); }
    void PaintPanel();
    TRect PanelSwitch() const;

    CNetHub& iHub;
    CYtSession& iSess;
    RFs& iFs;
    CPlayer& iPlayer;
    MVideoModeHost& iHost;
    CVideoFetch* iFetch;
    CVideoScreen* iScreen;
    CThumbs* iThumbs;                   // not owned
    yt::Storyboard iSb;                 // the current video's preview sheets
    TBool iSbOk;
    TBuf8<16> iSbFor;                   // the video they are for
    CPeriodic* iLeaveTimer;
    TBool iLeaving;             // back to the song: the player draws its cover, then the video is closed (DoLeave)
    TBool iLeaveNext, iLeaveResume;
    MVideoPanelHost* iPanelHost;
    CUiCanvas* iPanel;
    CAvLookup* iLook;
    TBool iResolving;
    TBuf8<16> iSongId;          // the song asked about
    TBuf8<16> iPairFor;         // iPair is for this song
    yt::AvPair iPair;
    TBuf8<16> iVideoId;
    TBuf<160> iTitle, iArtist;
    TBool iIsVideo;
    TBool iOnAtTap;             // the song played when Video was tapped
    TBool iWasPlaying;          // the song was playing when the video was asked for
    TBool iSameMoment;          // the setting when this video was opened
    TInt iStartVideoMs;         // where the video starts (0, or mapped from the song)
    TInt iLastVideoMs;          // the video's last known position
    TInt iKeptMs;               // where the video of iKeptFor was left: it goes on from there
    TBuf8<16> iKeptFor;
    TBool iPanelDown;
    TInt iLower;                // the phone had no room for the chosen quality: this one, for this video (0 no)
    TRect iMiniRect;            // where the video bar is
};
#endif
