// pcm_audio.h: local FLAC playback through CMMFDevSound (PCM16 stereo/mono).
// Streams core/flac frames, resamples/dithers with core/resample when the 808
// DevSound does not accept the native rate/depth, and feeds DevSound buffers.
// All callbacks arrive on the UI thread's active scheduler.
#ifndef YT_PCM_AUDIO_H
#define YT_PCM_AUDIO_H
#include <e32base.h>
#include <f32file.h>
#include <mmf/server/sounddevice.h>
#include "flac.h"
#include "resample.h"
#include "flac_file.h"
#include "omtp.h"
#include "peq.h"
#include "karaoke.h"
#include "mp3dec.h"
#include "vorbisdec.h"
#include "opusdec.h"

// OMTP jack phase fix switch (set from the UI thread, read once per buffer)
void PcmSetOmtpFix(TBool aOn);
TBool PcmOmtpOn();
// the app's own equaliser for the songs this player plays (an empty set = off); safe to call any time
void PcmSetEq(const yt::PeqSet& aSet);
TBool PcmEqOn();
// karaoke: the singer's voice turned down by aPct (0 = off) in the songs this player plays
void PcmSetVocalCut(TInt aPct);
TInt PcmVocalCut();
TBool PcmVocalMono();                   // the song playing has no stereo to work with
void PcmUiActive();     // the UI calls this on every touch and drawn frame: decode-ahead then waits

class MPcmAudioObserver
{
public:
    virtual void PcmOpened(TInt aError, TInt aDurMs) = 0;
    virtual void PcmCompleted(TInt aError) = 0;   // natural end or stop error
};

class CPcmAudio : public MDevSoundObserver, public CActive
{
public:
    static CPcmAudio* NewL(MPcmAudioObserver& aObs, RFs& aFs);
    ~CPcmAudio();

    // Open local FLAC file. Async: calls PcmOpened once.
    void Open(const TDesC& aPath);
    void Close();
    void Play();
    void Pause();
    void Stop();
    void SetPositionMs(TInt aMs);
    void SetVolume(TInt aStep) { SetVolumePm(aStep * 100); }   // 0..10
    void SetVolumePm(TInt aPm);                  // 0..1000
    TInt PositionMs() const;
    TInt DurationMs() const { return iDurationMs; }
    TInt MaxVolume() const;

private:
    CPcmAudio(MPcmAudioObserver& aObs, RFs& aFs);
    void ConstructL();

    // MDevSoundObserver
    virtual void InitializeComplete(TInt aError);
    virtual void ToneFinished(TInt) {}
    virtual void BufferToBeFilled(CMMFBuffer* aBuffer);
    virtual void PlayError(TInt aError);
    virtual void BufferToBeEmptied(CMMFBuffer*) {}
    virtual void RecordError(TInt) {}
    virtual void ConvertError(TInt) {}
    virtual void DeviceMessage(TUid, const TDesC8&) {}

    // CActive notification delivery (keeps DevSound callbacks short and
    // avoids deleting DevSound from inside its own callback)
    virtual void RunL();
    virtual void DoCancel() {}

    void QueueNotify(TInt aKind, TInt aErr);
    void ApplyVolumeNow();
    void RestartAtMs(TInt aMs);
    void FeedDecoded(const int* aIn, TInt aSkipFrames, TInt aFrames);
    void FlushResampler();
    TBool StepDecode();
    TBool SkipStep();                       // one frame of seek skipping
    TBool PrefillStep();                    // CIdle slice: decode ahead / start playback
    static TInt PrefillCb(TAny* aPtr);
    void StartPrefill();
    void BeginDevSound();
    TBool ReinitDevSound();                 // drop the DevSound, make a new one (what a fresh open does)
    TInt PrefillTarget() const;
    TInt PrefillLeast() const;
    void EnsureTmp(TInt aFrames);
    void QReserve(TInt aSamples);
    void QAppend(const short* aSrc, TInt aCount);
    void ConsumeQ(TInt aSamples);

    MPcmAudioObserver& iObs;
    RFs& iFs;
    RFlacInput iInput;
    yt::FlacDecoder iDec;
    yt::VorbisDecoder iOgg;   // .ogg / .oga (Vorbis)
    TBool iIsOgg;
    yt::OpusDecoder iOpus;    // .opus, and Opus in .ogg / .oga
    TBool iIsOpus;
    yt::Mp3Decoder iMp3;      // own MP3 decode (only when the OMTP fix is on)
    TBool iIsMp3;
    TInt iPerfFrames;
    TUint iPerfTicks;
    // the two decoders behind one interface
    TBool DecOpen();
    const yt::FlacInfo& DecInfo() const;
    int DecDecode(int* aOut);
    TBool DecSeek(unsigned long long aSample);
    TBool DecRewind();
    unsigned long long DecFrames() const;
    const char* DecError() const;
    yt::Resampler iRes;
    CMMFDevSound* iDs;

    TInt* iDecodeBuf;
    TInt iMaxBlock;
    short* iTmp;
    TInt iTmpCapFrames;

    short* iQ;
    TInt iQCap, iQHead, iQCount;

    TInt iSrcRate, iSrcBits, iChannels, iOutRate;
    unsigned long long iTotalSamples;
    TInt iDurationMs;
    TBool iUseRes;

    TInt iState;             // 0 idle, 1 opening, 2 ready/paused, 3 playing
    TBool iClosing;
    TBool iConfigured;
    TBool iEof;
    TInt iDecodeErr;
    TInt iVolPm;
    TInt iSavedMs;           // position when not playing / restart point
    TInt iBaseOutFrame;
    TInt iSentOutFrames;
    TUint iPlayTick;

    TRequestStatus iStatus;
    TInt iNotifyKind;        // 0 none, 1 opened, 2 completed
    TInt iNotifyErr;

    // decode-ahead: keeps FLAC decode out of the DevSound callback so UI input stays smooth
    yt::OmtpFix iOmtp;
    yt::PeqProcessor iPeq;                  // the app's equaliser, at the output rate
    yt::VocalCut iVocal;                    // karaoke
    TInt iVocalRate;                        // the rate iVocal was set up for
    TInt iPeqGen;                           // gEqGen it was set up for (-1 = not yet)
    CIdle* iPrefill;
    TBool iPlayPending;                     // PlayInitL waits for the first decoded data
    TBool iReinit;                          // a new DevSound is initialising (resume / seek); PlayInitL waits for it
    TBool iDsStarted;                       // this DevSound has run PlayInitL once (reusing it after Stop() hangs on the 808)
    TBool iAwaitFirst;                      // log the first BufferToBeFilled after PlayInitL
    TUint iBeginTick;
    TBool iSkipping;                        // seek skip still running (sliced)
    unsigned long long iSkipBefore, iSkipTarget;
};
#endif
