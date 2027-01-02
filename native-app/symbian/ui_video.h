// ui_video: the video screen. A full-screen window-owning control above the main view,
// with CVideoPlayerUtility (MMF, mediaclientvideo.lib) drawing into its window.
// Laid out like the Android YouTube watch screen:
//   portrait  (360x640): the video in the top 16:9 band, never covered. Under it the controls
//                        (the red seek line with the times, then close, back 10 s, play, next,
//                        full screen and the menu), painted off screen with the UI's smooth
//                        painter; under them the watch list (MVideoPanel: title, channel,
//                        buttons, up next), painted by the UI into a bitmap that this control blits.
//   landscape (640x360): the video fills the screen. A tap pauses and shows strips over the top
//                        and bottom; the phone draws the video itself, so nothing can be painted
//                        on it: the video is clipped to the band between the strips meanwhile.
// A double tap on the left or right third jumps 10 s back or forward.
// The model (CRealModel) owns the job: it fetches the MP4 (CVideoFetch), shows progress
// here, then calls OpenL. Volume and media keys come from CPlayer's RemCon target
// (CPlayer::SetKeyTarget), re-registered by the model each time a video starts.
// Draw() only paints from member state: no player, file or network calls in it.
#ifndef RT_UI_VIDEO_H
#define RT_UI_VIDEO_H
#include <coecntrl.h>
#include <videoplayer.h>
#include "volkeys.h"

class CUiFonts;
class CUiCanvas;
class TUiPainter;

// the list under the video (CUiWatch); coordinates are the panel's own (0,0 = its top left)
class MVideoPanelHost
{
public:
    virtual void PanelRedraw() = 0;             // the bitmap changed: blit it now
    virtual void PanelRedrawAll() = 0;          // the poster came: the whole screen, soon
};

class MVideoPanel
{
public:
    virtual void PanelAttach(MVideoPanelHost* aHost) = 0;   // NULL: the screen is hidden
    virtual void PanelResize(const TSize& aSize) = 0;       // (0,0): not shown (landscape)
    virtual CFbsBitmap* PanelBitmap() = 0;                  // painted already; NULL: nothing yet
    virtual void PanelPointer(TInt aType, const TPoint& aPt) = 0;    // 0 down, 1 drag, 2 up
    // the video's 16:9 thumbnail at width aW when it is in memory (only looks: no fetch)
    virtual CFbsBitmap* PanelPoster(TInt aW) = 0;
    // the UI's fonts and screen mode, so the controls are drawn like the rest of the app
    virtual CUiFonts* PanelFonts() = 0;
    virtual TDisplayMode PanelMode() = 0;
};

class MVideoScreenObserver
{
public:
    virtual void VideoBack() = 0;               // Back pressed: leave the screen
    virtual void VideoMinimize() = 0;           // swiped down: to the video bar
    virtual void VideoExpand() = 0;             // the bar tapped: the whole screen again
    virtual void VideoClose() = 0;              // the bar's X
    virtual void VideoEnded() = 0;              // played to the end
    virtual void VideoNext() = 0;               // Next pressed
    virtual void VideoMenu() = 0;               // the "..." button (quality, listen, download...)
    virtual void VideoError(TInt aErr) = 0;     // the phone could not open or play the file
    virtual void VideoStarted() = 0;            // playback (re)started: re-register the keys
    virtual void VideoVolume(TInt aStep) = 0;   // 0..10, the model saves it
    // streaming: the window ended and more is coming / a seek outside the window / where it is
    virtual void VideoWindowEnded() = 0;
    virtual void VideoSeek(TInt aMs) = 0;       // a position in the whole video
    virtual void VideoPosition(TInt aMs) = 0;   // every half second while playing
    // the bare picture (ShowBareL): something the screen under it shows has changed / a touch on it
    virtual void VideoChanged() {}
    virtual void VideoPointer(const TPointerEvent& /*aEvent*/) {}   // iPosition: on the whole screen
};

// seek previews: the frame of the video at a time (a cell of a storyboard sheet). NULL = none (yet);
// the provider fetches it and calls PreviewReady when it came.
class CFbsBitmap;
class MVideoPreview
{
public:
    virtual CFbsBitmap* PreviewFrame(TInt aMs, TRect& aSrc) = 0;
    virtual TBool HasPreview() = 0;
};

class CVideoScreen : public CCoeControl, public MVideoPlayerUtilityObserver, public MVolKeyObserver,
                     public MVideoPanelHost
{
public:
    static CVideoScreen* NewL(MVideoScreenObserver& aObs);
    ~CVideoScreen();
    void SetPanel(MVideoPanel* aPanel);         // the list under the video (not owned)
    void SetPreview(MVideoPreview* aPreview) { iPreview = aPreview; }   // seek previews (not owned)
    void PreviewReady() { if (iPrevOn || iScrubMs >= 0) DrawDeferred(); }
    // the graphics-chip player's slider is being dragged: show the frame at aMs over the picture
    // (aMs < 0: the picture again)
    void Scrub(TInt aMs);
    // MVideoPanelHost
    void PanelRedraw();
    void PanelRedrawAll() { if (iShown) DrawDeferred(); }
    // shows the screen (portrait) with a title and the "getting the video" state
    void ShowL(const TDesC& aTitle, const TDesC& aSub);
    // the video bar: the same window made small, the video plays on. aRect: where on the screen,
    // empty = out of sight for now (a menu or the player covers it), the sound stays
    void SetMini(const TRect& aRect);
    void SetFullL();                            // from the bar to the whole screen
    TBool Mini() const { return iMini; }
    // only the picture, placed with SetMini over a screen that draws title, buttons and slider itself
    // (the graphics-chip player). aTurn: SetTurn, the picture lies sideways for a turned phone
    void ShowBareL(const TDesC& aTitle, const TDesC& aSub);
    TBool Bare() const { return iBare; }
    void SetTurn(TInt aTurn);               // 0 upright, 1 left side up, 2 right side up
    const TDesC& Message() const { return iMsg; }
    void Seek(TInt aMs) { SeekTo(aMs); Changed(); }
    void Toggle() { TogglePlay(); }
    TInt LengthMs() const { return TotalMs(); }
    void SetVolumePm(TInt aPm);
    void Hide();                                // closes the player, back to portrait
    TBool Shown() const { return iShown; }
    void SetProgress(const TDesC& aText, TInt aPermille);    // aPermille < 0: no bar
    void SetMessage(const TDesC& aText);       // an error or note in the video area
    void SetQualityLabel(const TDesC& aText) { iQuality.Copy(aText.Left(iQuality.MaxLength())); DrawDeferred(); }
    // The next OpenL plays a window of a stream: it starts at aBaseMs of a video of aTotalMs;
    // aLast: the stream ends with it. A whole file: SetWindow(0, 0, ETrue, EFalse).
    void SetWindow(TInt aBaseMs, TInt aTotalMs, TBool aLast, TBool aStream);
    // opens and plays a local MP4 from aStartMs (inside the file)
    void OpenL(const TDesC& aPath, TInt aStartMs);
    void ShowLoading();                         // waiting for the next window
    void CloseVideo();
    TInt PositionMs() const { return iBaseMs + iPosMs; }     // in the whole video
    TBool HasVideo() const { return iState >= EReady; }
    TBool Playing() const { return iState == EPlaying && !iHold; }
    TBool Held() const { return iHold && iState < EReady; }     // paused while it loads
    void Pause();
    void Resume();
    void SetVolumeStep(TInt aStep);            // 0..10
    void SetLandscape(TBool aOn);
    TBool Landscape() const { return iLandscape; }
    // MVolKeyObserver
    void VolumeKey(TInt aDir);
    void MediaKey(TInt aCmd);
private:
    enum TState { EIdle = 0, EFetching, EOpening, EReady, EPlaying, EPaused, EEnded, EFailed };
    enum TButton { EBtnNone = -1, EBtnBack = 0, EBtnPlay, EBtnNext, EBtnRotate, EBtnMenu, EBtnRew, EBtnCount };
    CVideoScreen(MVideoScreenObserver& aObs);
    void ConstructL();
    // CCoeControl
    void Draw(const TRect& aRect) const;
    void SizeChanged();
    void HandlePointerEventL(const TPointerEvent& aEvent);
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType);
    void HandleResourceChange(TInt aType);
    // MVideoPlayerUtilityObserver
    void MvpuoOpenComplete(TInt aError);
    void MvpuoPrepareComplete(TInt aError);
    void MvpuoFrameReady(CFbsBitmap& aFrame, TInt aError);
    void MvpuoPlayComplete(TInt aError);
    void MvpuoEvent(const TMMFEvent& aEvent);

    void Changed() { if (iBare) iObs.VideoChanged(); DrawDeferred(); }
    void Layout();
    void PlaceVideo();                          // display window + scale for the current layout
    void ShowBars(TBool aOn);
    TInt HitButton(const TPoint& aPt) const;
    TBool HitSeek(const TPoint& aPt) const;
    TInt SeekMsAt(TInt aX) const;
    void Press(TInt aBtn);
    void SeekTo(TInt aMs);
    void ChangeVolume(TInt aStep);              // from the slider: heard now, and saved
    void VolumeAt(TInt aX);
    void DrawVolume(CWindowGc& aGc) const;      // full screen (portrait: PaintCtl)
    void TogglePlay();
    TBool WillPlay() const { return !iHold && (iState == EPlaying || iState < EReady); }
    void Fail(TInt aErr, const TDesC& aText);
    static TInt TickCb(TAny* aSelf);
    void Tick();
    void DrawButton(CWindowGc& aGc, TInt aBtn) const;
    void DrawSeek(CWindowGc& aGc) const;
    void DrawTime(CWindowGc& aGc, TInt aX, TInt aY) const;
    void EnsureCtl();                           // the portrait controls' bitmap for this size
    void PaintCtl() const;                      // paints the portrait controls into iCtl
    void PaintMini() const;                     // the bar's title and buttons into iCtl
    void PaintCtlButton(TUiPainter& aP, TInt aBtn, TInt aOy) const;
    static void Time(TInt aMs, TDes& aOut);
    TBool InVideo(const TPoint& aPt) const;
    void Tap(const TPoint& aPt);
    TInt TotalMs() const { return iTotalMs > 0 ? iTotalMs : iBaseMs + iDurMs; }
    void DrawPreview(CWindowGc& aGc) const;
    TRect PreviewRect(TInt aMs) const;          // the box above the finger (own seek bar)
    MVideoPreview* iPreview;
    TBool iPrevOn;                              // dragging our seek bar with previews: the picture ends above the box
    TInt iScrubMs;                              // the other player's slider: the frame at this time (-1 none)

    MVideoScreenObserver& iObs;
    CVideoPlayerUtility* iVp;
    CPeriodic* iTick;                           // 500 ms: position, bar hiding
    TState iState;
    TBool iHold;                                // pause was pressed before a part shows: it stops at its first picture
    CPeriodic* iFirst;                          // one shot after a part starts: its first picture is there
    static TInt FirstCb(TAny* aSelf);
    CPeriodic* iRetry;                          // one shot: opens the file again, the phone's decoder was busy
    TInt iRetries;                              // tries left for this file
    TInt iLost;                                 // the picture was taken away: ticks since, -1 the app was in the back
    void OpenFileL();
    static TInt RetryCb(TAny* aSelf);
    TBool iShown;
    TBool iMini;                                // the video bar
    TBool iBare;
    TInt iTurn;
    TBool iLandscape;
    TBool iBars;                                // the controls show (portrait: always, under the
                                                // picture; full screen: after a tap, a few seconds)
    TInt iMsgTicks;                             // ticks before a short message goes
    TInt iBarsTicks;                            // ticks left before they hide
    TFileName iPath;
    TInt iStartMs;
    TInt iPosMs, iDurMs;                        // inside the open file
    TInt iBaseMs, iTotalMs;                     // the file's start in the whole video, its length
    TBool iLastWin, iStream;
    TInt iVolStep;
    TSize iFrame;                               // video frame size (0 = unknown)
    TBuf<160> iTitle;
    TBuf<160> iSub;
    TBuf<120> iMsg;
    TBuf<16> iQuality;
    TInt iPermille;
    // layout
    TRect iVideoArea;                           // where the video may go
    TRect iVideoRect;                           // fitted, aspect kept
    TRect iTopBar, iBottomBar;                  // portrait: the row under the picture (bottom);
                                                // full screen: the strips over the paused picture
    TRect iPanelRect;                           // portrait: the list under the video
    TInt iSeekY, iSeekX0, iSeekX1;              // the progress line
    TRect iSeek;                                // the seek bar's touch box
    TRect iBtn[EBtnCount];
    TRect iVolRect;                             // the volume slider's row (touch)
    TInt iVolY, iVolX0, iVolX1;                 // the slider's line
    // touch
    TInt iVolTouch;                             // 0 no, 1 the - or +, 2 the slider
    TInt iDown;                                 // pressed button
    TPoint iDownPt;                             // where the finger went down
    TBool iSeeking;
    TInt iSeekMs;
    TBool iPanelTouch;                          // the finger went down on the list
    TInt64 iLastTapT;                           // double tap: the first tap's time and side
    TInt iLastTapSide;
    MVideoPanel* iPanel;
    CUiCanvas* iCtl;                            // portrait: the controls under the picture,
                                                // painted with the app's smooth painter
};
#endif
