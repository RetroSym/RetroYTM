// karaoke_view: Karaoke mode over any interface (Modern, the new look, Symbian Classic): the song's
// lyrics full screen, the line being sung large and filling in colour as it goes, the one before
// and the next ones around it. Its bottom strip turns the singer's voice down or up again (the
// app's own player only: phone FLAC, MP3, Ogg and Opus files). A tap elsewhere or any key closes it.
#ifndef YT_KARAOKE_VIEW_H
#define YT_KARAOKE_VIEW_H
#include <coecntrl.h>

class CUiLyrics;
class CFont;

enum TKaraokeVoice { EKvOff = 0, EKvCut, EKvNotHere, EKvMono };

class MKaraokeHost
{
public:
    virtual TInt KaraokeLyrics(const CUiLyrics*& aLyrics) = 0;   // TUiLoad
    virtual TInt KaraokePosMs() = 0;
    virtual TInt KaraokeDurMs() = 0;
    virtual void KaraokeTitle(TDes& aTitle) = 0;
    virtual TInt KaraokeVoice() = 0;                    // TKaraokeVoice
    virtual void KaraokeToggleVoice() = 0;
    virtual void KaraokeClosed() = 0;                   // delete the view now (from a callback)
};

class CKaraokeView : public CCoeControl
{
public:
    static CKaraokeView* NewL(MKaraokeHost& aHost);
    ~CKaraokeView();
private:
    CKaraokeView(MKaraokeHost& aHost);
    void ConstructL();
    void Draw(const TRect& aRect) const;
    void HandlePointerEventL(const TPointerEvent& aEvent);
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType);
    void HandleResourceChange(TInt aType);
    void Close();
    static TInt CloseCb(TAny* aSelf);
    static TInt TickCb(TAny* aSelf);
    TRect VoiceRect() const;
    void DrawWrapped(CWindowGc& aGc, const CFont* aFont, const TDesC& aText, TInt aY, TInt aMaxLines,
                     TRgb aCol, TInt aFillPm, TRgb aFillCol, TInt& aUsedH) const;
    MKaraokeHost& iHost;
    CAsyncCallBack* iCloser;
    CPeriodic* iTick;
    TBool iStacked;
    CFont* iBig;        // the line being sung
    CFont* iMid;        // the others
};
#endif
