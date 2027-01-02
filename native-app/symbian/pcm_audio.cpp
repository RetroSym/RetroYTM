#include "pcm_audio.h"
#include <mmf/server/mmfdatabuffer.h>
#include <string.h>
#include "log.h"

enum { EPcmIdle = 0, EPcmOpening, EPcmReady, EPcmPlaying };
enum { EPcmNotifyNone = 0, EPcmNotifyOpen, EPcmNotifyComplete };

static TBool RateBit(unsigned int aRate, TUint& aBit)
{
    switch (aRate) {
    case 8000: aBit = EMMFSampleRate8000Hz; return ETrue;
    case 11025: aBit = EMMFSampleRate11025Hz; return ETrue;
    case 12000: aBit = EMMFSampleRate12000Hz; return ETrue;
    case 16000: aBit = EMMFSampleRate16000Hz; return ETrue;
    case 22050: aBit = EMMFSampleRate22050Hz; return ETrue;
    case 24000: aBit = EMMFSampleRate24000Hz; return ETrue;
    case 32000: aBit = EMMFSampleRate32000Hz; return ETrue;
    case 44100: aBit = EMMFSampleRate44100Hz; return ETrue;
    case 48000: aBit = EMMFSampleRate48000Hz; return ETrue;
    default: return EFalse;
    }
}

static unsigned int ChooseOutRate(unsigned int aInRate)
{
    TUint bit = 0;
    if (RateBit(aInRate, bit)) return aInRate;
    if (aInRate > 48000) {
        if (aInRate % 48000 == 0) return 48000;
        if (aInRate % 44100 == 0) return 44100;
        return 48000;
    }
    return aInRate < 44100 ? 44100 : 48000;
}

#ifdef YT_MP3_VFP
extern "C" int mp3_vfp_probe(void);
static TInt VfpProbeThread(TAny*) { return mp3_vfp_probe() ? 1 : 0; }

// Runs one hardware-FPU instruction in a throw-away thread: when user-mode VFP is off the thread
// panics (only that thread), and the MP3 decoder stays on its soft-float build.
static TBool VfpWorks()
{
    static TInt state = -1;                       // -1 not tried, 0 no, 1 yes
    if (state >= 0) return state == 1;
    RThread t;
    TInt e = t.Create(_L("rytm_vfp_probe"), VfpProbeThread, 8192, 4096, 65536, NULL);
    if (e != KErrNone) { LogF("vfp probe: thread create %d", e); state = 0; return EFalse; }
    TRequestStatus st;
    t.Logon(st);
    t.Resume();
    User::WaitForRequest(st);
    TExitType ex = t.ExitType();
    TInt reason = t.ExitReason();
    t.Close();
    state = (ex == EExitKill && reason == 1) ? 1 : 0;
    LogF("vfp probe: exit type %d reason %d -> %s", (TInt)ex, reason, state ? "hardware FPU works" : "not usable");
    return state == 1;
}
#endif

static volatile TInt gOmtpFix = 0;
void PcmSetOmtpFix(TBool aOn) { gOmtpFix = aOn ? 1 : 0; }
TBool PcmOmtpOn() { return gOmtpFix != 0; }
static yt::PeqSet gEqSet;
static volatile TInt gEqGen = 0;
void PcmSetEq(const yt::PeqSet& aSet) { gEqSet = aSet; gEqGen++; }
TBool PcmEqOn() { return gEqSet.n > 0; }
static volatile TInt gVocalPct = 0;
static volatile TInt gVocalMono = 0;
void PcmSetVocalCut(TInt aPct) { gVocalPct = aPct < 0 ? 0 : (aPct > 100 ? 100 : aPct); }
TInt PcmVocalCut() { return gVocalPct; }
TBool PcmVocalMono() { return gVocalMono != 0; }
static volatile TUint gUiTick = 0;
void PcmUiActive() { gUiTick = User::NTickCount(); }

CPcmAudio* CPcmAudio::NewL(MPcmAudioObserver& aObs, RFs& aFs)
{
    CPcmAudio* p = new (ELeave) CPcmAudio(aObs, aFs);
    CleanupStack::PushL(p);
    p->ConstructL();
    CleanupStack::Pop(p);
    return p;
}

CPcmAudio::CPcmAudio(MPcmAudioObserver& aObs, RFs& aFs)
    : CActive(CActive::EPriorityStandard), iObs(aObs), iFs(aFs), iIsMp3(EFalse), iIsOgg(EFalse), iIsOpus(EFalse), iPerfFrames(0), iPerfTicks(0), iDs(NULL),
      iDecodeBuf(NULL), iMaxBlock(4096), iTmp(NULL), iTmpCapFrames(0),
      iQ(NULL), iQCap(0), iQHead(0), iQCount(0),
      iSrcRate(0), iSrcBits(0), iChannels(0), iOutRate(0), iTotalSamples(0),
      iDurationMs(0), iUseRes(EFalse), iState(EPcmIdle), iClosing(EFalse),
      iConfigured(EFalse), iEof(ETrue), iDecodeErr(KErrNone), iVolPm(500),
      iSavedMs(0), iBaseOutFrame(0), iSentOutFrames(0), iPlayTick(0),
      iNotifyKind(EPcmNotifyNone), iNotifyErr(KErrNone),
      iPrefill(NULL), iPlayPending(EFalse), iReinit(EFalse), iDsStarted(EFalse), iAwaitFirst(EFalse), iBeginTick(0), iSkipping(EFalse), iSkipBefore(0), iSkipTarget(0)
{
    iPeqGen = -1;
    iVocalRate = 0;
    CActiveScheduler::Add(this);
}

void CPcmAudio::ConstructL()
{
    iDecodeBuf = new (ELeave) int[(size_t)4096 * 2];
    iMaxBlock = 4096;
    iPrefill = CIdle::NewL(CActive::EPriorityLow);
}

CPcmAudio::~CPcmAudio()
{
    Close();
    delete iPrefill;
    Deque();
    delete[] iQ;
    delete[] iTmp;
    delete[] iDecodeBuf;
}

TBool CPcmAudio::DecOpen() { return iIsOpus ? iOpus.Open(&iInput) : (iIsOgg ? iOgg.Open(&iInput) : (iIsMp3 ? iMp3.Open(&iInput) : iDec.Open(&iInput))); }
const yt::FlacInfo& CPcmAudio::DecInfo() const { return iIsOpus ? iOpus.Info() : (iIsOgg ? iOgg.Info() : (iIsMp3 ? iMp3.Info() : iDec.Info())); }
int CPcmAudio::DecDecode(int* aOut) { return iIsOpus ? iOpus.DecodeFrame(aOut) : (iIsOgg ? iOgg.DecodeFrame(aOut) : (iIsMp3 ? iMp3.DecodeFrame(aOut) : iDec.DecodeFrame(aOut))); }
TBool CPcmAudio::DecSeek(unsigned long long aSample) { return iIsOpus ? iOpus.SeekSample(aSample) : (iIsOgg ? iOgg.SeekSample(aSample) : (iIsMp3 ? iMp3.SeekSample(aSample) : iDec.SeekSample(aSample))); }
TBool CPcmAudio::DecRewind() { return iIsOpus ? iOpus.Rewind() : (iIsOgg ? iOgg.Rewind() : (iIsMp3 ? iMp3.Rewind() : iDec.Rewind())); }
unsigned long long CPcmAudio::DecFrames() const { return iIsOpus ? iOpus.DecodedFrames() : (iIsOgg ? iOgg.DecodedFrames() : (iIsMp3 ? iMp3.DecodedFrames() : iDec.DecodedFrames())); }
const char* CPcmAudio::DecError() const { return iIsOpus ? iOpus.Error() : (iIsOgg ? iOgg.Error() : (iIsMp3 ? iMp3.Error() : iDec.Error())); }

void CPcmAudio::Open(const TDesC& aPath)
{
    Close();
    iState = EPcmOpening;
    LogLine("pcm open");

    TInt err = iInput.Open(iFs, aPath);
    if (err != KErrNone) {
        LogF("pcm file open failed %d", err);
        QueueNotify(EPcmNotifyOpen, err);
        return;
    }
    TInt dotAt = aPath.LocateReverse('.');
    iIsMp3 = dotAt >= 0 && aPath.Mid(dotAt).CompareF(_L(".mp3")) == 0;
    iIsOgg = dotAt >= 0 && (aPath.Mid(dotAt).CompareF(_L(".ogg")) == 0 || aPath.Mid(dotAt).CompareF(_L(".oga")) == 0);
    iIsOpus = dotAt >= 0 && aPath.Mid(dotAt).CompareF(_L(".opus")) == 0;
    if (iIsOgg && yt::OggIsOpus(&iInput)) { iIsOpus = ETrue; iIsOgg = EFalse; }   // .ogg / .oga may hold Opus
#ifdef YT_MP3_VFP
    if (iIsMp3) {
        TBool hw = VfpWorks();
        iMp3.SetHardFloat(hw ? true : false);
        LogF("pcm mp3 decoder: %s", hw ? "hardware FPU" : "soft float");
    }
#endif
    if (!DecOpen()) {
        LogF("pcm open failed (%s): %s", iIsOpus ? "opus" : (iIsOgg ? "ogg" : (iIsMp3 ? "mp3" : "flac")), DecError());
        iInput.Close();
        QueueNotify(EPcmNotifyOpen, KErrCorrupt);
        return;
    }
    const yt::FlacInfo& info = DecInfo();
    iSrcRate = (TInt)info.sampleRate;
    iSrcBits = (TInt)info.bitsPerSample;
    iChannels = (TInt)info.channels;
    iTotalSamples = info.totalSamples;
    LogF("pcm %s %d Hz %d-bit %d ch", iIsOpus ? "opus" : (iIsOgg ? "ogg" : (iIsMp3 ? "mp3" : "flac")), iSrcRate, iSrcBits, iChannels);

    if (iChannels < 1 || iChannels > 2 || iSrcRate == 0 ||
        (iSrcBits != 16 && iSrcBits != 20 && iSrcBits != 24 && iSrcBits != 32)) {
        iInput.Close();
        QueueNotify(EPcmNotifyOpen, KErrNotSupported);
        return;
    }

    TInt maxBlock = (TInt)info.maxBlockSize;
    if (maxBlock < 16 || maxBlock > 65536) maxBlock = 4096;
    if (maxBlock > iMaxBlock) {
        delete[] iDecodeBuf;
        iDecodeBuf = new int[(size_t)maxBlock * iChannels];
        if (!iDecodeBuf) {
            iInput.Close();
            QueueNotify(EPcmNotifyOpen, KErrNoMemory);
            return;
        }
        iMaxBlock = maxBlock;
    }

    iOutRate = (TInt)ChooseOutRate((unsigned int)iSrcRate);
    iUseRes = ETrue;
    if (iSrcBits == 16 && iOutRate == iSrcRate) iUseRes = EFalse;
    if (iUseRes && !iRes.Init((unsigned int)iSrcRate, (unsigned int)iOutRate, iChannels, iSrcBits)) {
        LogF("pcm resampler init failed");
        iInput.Close();
        QueueNotify(EPcmNotifyOpen, KErrNotSupported);
        return;
    }
    LogF("pcm out %d Hz, resample %d", iOutRate, (TInt)iUseRes);

    if (iTotalSamples > 0)
        iDurationMs = (TInt)((iTotalSamples * 1000ULL) / (unsigned long long)iSrcRate);
    else
        iDurationMs = 0;
    iSavedMs = 0;
    iBaseOutFrame = 0;
    iSentOutFrames = 0;
    iQHead = iQCount = 0;
    iEof = EFalse;
    iDecodeErr = KErrNone;
    iConfigured = EFalse;
    iClosing = EFalse;
    iReinit = EFalse;
    iDsStarted = EFalse;

    TRAPD(e, iDs = CMMFDevSound::NewL());
    if (e != KErrNone || !iDs) {
        LogF("pcm devsound new failed %d", e);
        iInput.Close();
        QueueNotify(EPcmNotifyOpen, e != KErrNone ? e : KErrNoMemory);
        return;
    }
    TRAPD(e2, iDs->InitializeL(*this, EMMFStatePlaying));
    if (e2 != KErrNone) {
        LogF("pcm devsound init leave %d", e2);
        delete iDs;
        iDs = NULL;
        iInput.Close();
        QueueNotify(EPcmNotifyOpen, e2);
        return;
    }
}

void CPcmAudio::Close()
{
    iClosing = ETrue;
    Cancel();
    if (iPrefill) iPrefill->Cancel();
    iPlayPending = EFalse;
    iReinit = EFalse;
    iDsStarted = EFalse;
    iAwaitFirst = EFalse;
    iSkipping = EFalse;
    iNotifyKind = EPcmNotifyNone;
    if (iDs) {
        iDs->Stop();
        delete iDs;
        iDs = NULL;
    }
    iInput.Close();
    iConfigured = EFalse;
    iState = EPcmIdle;
    iEof = ETrue;
    iQHead = iQCount = 0;
    iClosing = EFalse;
}

void CPcmAudio::QueueNotify(TInt aKind, TInt aErr)
{
    if (IsActive()) return;
    iNotifyKind = aKind;
    iNotifyErr = aErr;
    iStatus = KRequestPending;
    SetActive();
    TRequestStatus* s = &iStatus;
    User::RequestComplete(s, KErrNone);
}

void CPcmAudio::RunL()
{
    TInt kind = iNotifyKind;
    TInt err = iNotifyErr;
    iNotifyKind = EPcmNotifyNone;
    if (kind == EPcmNotifyOpen) {
        LogF("pcm opened err %d dur %d ms", err, err == KErrNone ? iDurationMs : 0);
        iObs.PcmOpened(err, err == KErrNone ? iDurationMs : 0);
    } else if (kind == EPcmNotifyComplete) {
        LogF("pcm completed err %d", err);
        iObs.PcmCompleted(err);
    }
}

void CPcmAudio::InitializeComplete(TInt aError)
{
    if (iClosing) return;
    if (iReinit) {
        // the fresh DevSound made for a resume / seek is ready: configure it, then PlayInitL runs from the prefill
        iReinit = EFalse;
        LogF("pcm: new DevSound ready, err %d, state %d", aError, iState);
        if (iState != EPcmPlaying) return;           // stopped or paused meanwhile
        TUint rb = 0;
        TInt ce = aError;
        if (ce == KErrNone && !RateBit((unsigned int)iOutRate, rb)) ce = KErrNotSupported;
        if (ce == KErrNone) {
            TMMFCapabilities caps;
            caps.iRate = rb;
            caps.iEncoding = EMMFSoundEncoding16BitPCM;
            caps.iChannels = iChannels == 1 ? EMMFMono : EMMFStereo;
            caps.iBufferSize = 8192;
            TRAP(ce, iDs->SetConfigL(caps));
        }
        if (ce != KErrNone) {
            LogF("pcm: new DevSound config failed %d", ce);
            iPlayPending = EFalse;
            iState = EPcmReady;
            QueueNotify(EPcmNotifyComplete, ce);
            return;
        }
        iConfigured = ETrue;
        ApplyVolumeNow();
        StartPrefill();
        return;
    }
    if (iState != EPcmOpening) return;
    if (aError != KErrNone) {
        LogF("pcm devsound init error %d", aError);
        QueueNotify(EPcmNotifyOpen, aError);
        return;
    }
    TUint rateBit = 0;
    if (!RateBit((unsigned int)iOutRate, rateBit)) {
        QueueNotify(EPcmNotifyOpen, KErrNotSupported);
        return;
    }
    TMMFCapabilities caps;
    caps.iRate = rateBit;
    caps.iEncoding = EMMFSoundEncoding16BitPCM;
    caps.iChannels = iChannels == 1 ? EMMFMono : EMMFStereo;
    caps.iBufferSize = 8192;   // ~46 ms stereo at 44.1 kHz / 43 ms at 48 kHz
    TInt e = KErrNone;
    TRAP(e, iDs->SetConfigL(caps));
    if (e != KErrNone) {
        LogF("pcm SetConfigL failed %d", e);
        QueueNotify(EPcmNotifyOpen, e);
        return;
    }
    iConfigured = ETrue;
    ApplyVolumeNow();
    iState = EPcmReady;
    QueueNotify(EPcmNotifyOpen, KErrNone);
}

void CPcmAudio::ApplyVolumeNow()
{
    if (iDs && iConfigured)
        iDs->SetVolume(iVolPm * iDs->MaxVolume() / 1000);
}

void CPcmAudio::SetVolumePm(TInt aPm)
{
    iVolPm = Max(0, Min(1000, aPm));
    ApplyVolumeNow();
}

TInt CPcmAudio::MaxVolume() const
{
    return iDs ? iDs->MaxVolume() : 10000;
}

// A DevSound that has played and been Stop()ped does not restart reliably on the 808 (no buffer
// request, or a late PlayError); a fresh one does, as after Open(). The decoder and file stay open.
TBool CPcmAudio::ReinitDevSound()
{
    iReinit = EFalse;
    if (iDs) {
        iDs->Stop();
        delete iDs;                   // no callbacks from the old one after this
        iDs = NULL;
    }
    iConfigured = EFalse;
    iDsStarted = EFalse;
    iAwaitFirst = EFalse;
    TRAPD(e, iDs = CMMFDevSound::NewL());
    if (e == KErrNone && iDs) TRAP(e, iDs->InitializeL(*this, EMMFStatePlaying));
    if (e != KErrNone || !iDs) {
        LogF("pcm: new DevSound failed %d", e);
        delete iDs;
        iDs = NULL;
        return EFalse;
    }
    iReinit = ETrue;
    return ETrue;
}

void CPcmAudio::Play()
{
    if (iState != EPcmReady) return;
    LogF("pcm: resume at %d ms (%s)", iSavedMs, iDsStarted ? "fresh DevSound" : "first start");
    if (iDsStarted && !ReinitDevSound()) {
        QueueNotify(EPcmNotifyComplete, KErrNoMemory);
        return;
    }
    if (!iDs) return;
    RestartAtMs(iSavedMs);
    iEof = iDecodeErr != KErrNone ? ETrue : iEof;
    iPlayTick = User::NTickCount();
    iState = EPcmPlaying;
    iPlayPending = ETrue;      // PlayInitL runs from PrefillStep once data is ready
    StartPrefill();
}

void CPcmAudio::BeginDevSound()
{
    iPlayPending = EFalse;
    iPlayTick = User::NTickCount();
    iBeginTick = iPlayTick;
    iAwaitFirst = ETrue;
    iDsStarted = ETrue;
    LogF("pcm: PlayInitL, %d samples queued, eof %d", iQCount, (TInt)iEof);
    TInt e = KErrNone;
    TRAP(e, iDs->PlayInitL());
    if (e != KErrNone) {
        LogF("pcm PlayInitL leave %d", e);
        iState = EPcmReady;
        QueueNotify(EPcmNotifyComplete, e);
    }
}

TInt CPcmAudio::PrefillTarget() const
{
    return iOutRate * iChannels * 5;     // 5 s of PCM decoded ahead: a long scroll lives on it
}

TInt CPcmAudio::PrefillLeast() const
{
    return iOutRate * iChannels * 2 / 5; // 0.4 s: enough to start, and never less than this
}

void CPcmAudio::StartPrefill()
{
    if (iPrefill && !iPrefill->IsActive()) iPrefill->Start(TCallBack(PrefillCb, this));
}

TInt CPcmAudio::PrefillCb(TAny* aPtr)
{
    return static_cast<CPcmAudio*>(aPtr)->PrefillStep() ? 1 : 0;
}

TBool CPcmAudio::PrefillStep()
{
    if (iClosing || iState != EPcmPlaying || !iDs) return EFalse;
    if (iReinit && !iEof && iQCount >= PrefillLeast()) return EFalse;   // enough decoded: wait for the new DevSound
    if (iPlayPending && !iReinit && (iQCount >= PrefillLeast() || iEof)) {
        BeginDevSound();
        if (iState != EPcmPlaying) return EFalse;
    }
    if (iEof) return EFalse;
    if ((!iPlayPending || iReinit) && iQCount >= PrefillTarget()) return EFalse;
    // while the finger is on the screen or it is scrolling, one decoded frame (7-30 ms) would
    // stall a drawn frame: coast on the queued audio and let BufferToBeFilled restart us later
    if (!iPlayPending && iQCount >= PrefillLeast() && (User::NTickCount() - gUiTick) < 300) return EFalse;
    StepDecode();                        // one FLAC frame (or one skip frame) per slice
    return ETrue;
}

void CPcmAudio::Pause()
{
    if (iState != EPcmPlaying) return;
    iSavedMs = PositionMs();
    LogF("pcm: pause at %d ms", iSavedMs);
    if (iPrefill) iPrefill->Cancel();
    iPlayPending = EFalse;
    if (iDs) iDs->Stop();
    iState = EPcmReady;
}

void CPcmAudio::Stop()
{
    if (iPrefill) iPrefill->Cancel();
    iPlayPending = EFalse;
    if (iState == EPcmPlaying) {
        if (iDs) iDs->Stop();
    }
    iSavedMs = 0;
    if (iState == EPcmPlaying) iState = EPcmReady;
}

void CPcmAudio::SetPositionMs(TInt aMs)
{
    if (aMs < 0) aMs = 0;
    if (iDurationMs > 0 && aMs > iDurationMs) aMs = iDurationMs;
    iSavedMs = aMs;
    iPeq.Reset();                           // no ringing from the old position
    iVocal.Reset();
    LogF("pcm: seek to %d ms (state %d)", aMs, iState);
    if (iState == EPcmPlaying && iDs) {
        if (iPrefill) iPrefill->Cancel();
        if (iDsStarted && !iReinit && !ReinitDevSound()) {
            iPlayPending = EFalse;
            iState = EPcmReady;
            QueueNotify(EPcmNotifyComplete, KErrNoMemory);
            return;
        }
        if (!iDsStarted && !iReinit) iDs->Stop();
        RestartAtMs(aMs);
        iPlayTick = User::NTickCount();
        iPlayPending = ETrue;            // skip + decode happen in idle slices, UI stays live
        StartPrefill();
    }
}

TInt CPcmAudio::PositionMs() const
{
    if (iState == EPcmPlaying && iOutRate > 0) {
        TUint dt = User::NTickCount() - iPlayTick;
        unsigned long long extra = (unsigned long long)dt * (unsigned long long)iOutRate / 1000ULL;
        if (extra > (unsigned long long)iSentOutFrames) extra = (unsigned long long)iSentOutFrames;
        unsigned long long frame = (unsigned long long)iBaseOutFrame + extra;
        TInt ms = (TInt)(frame * 1000ULL / (unsigned long long)iOutRate);
        if (iDurationMs > 0 && ms > iDurationMs) ms = iDurationMs;
        return ms;
    }
    return iSavedMs;
}

void CPcmAudio::RestartAtMs(TInt aMs)
{
    if (aMs < 0) aMs = 0;
    if (iDurationMs > 0 && aMs > iDurationMs) aMs = iDurationMs;
    unsigned long long target = ((unsigned long long)aMs * (unsigned long long)iSrcRate) / 1000ULL;
    if (iTotalSamples > 0 && target > iTotalSamples) target = iTotalSamples;
    iSavedMs = aMs;
    iBaseOutFrame = (TInt)((target * (unsigned long long)iOutRate) / (unsigned long long)iSrcRate);
    iSentOutFrames = 0;
    iSkipping = EFalse;
    iQHead = iQCount = 0;
    iEof = EFalse;
    iDecodeErr = KErrNone;
    if (iUseRes) iRes.Reset();

    TBool positioned = DecSeek(target);
    TBool rewound = EFalse;
    if (!positioned) { positioned = DecRewind(); rewound = ETrue; }
    if (!positioned) {
        LogF("pcm seek failed: %s", DecError());
        iDecodeErr = KErrCorrupt;
        iEof = ETrue;
        return;
    }
    iSkipBefore = DecFrames();
    iSkipTarget = target;
    iSkipping = iSkipBefore < target;   // skipped in slices by StepDecode/SkipStep
    LogF("pcm: positioned at %d ms by %s, %d frames still to skip", aMs, rewound ? "REWIND (long skip)" : "seek table",
         (TInt)(target > iSkipBefore ? target - iSkipBefore : 0));
}

void CPcmAudio::EnsureTmp(TInt aFrames)
{
    if (aFrames <= iTmpCapFrames) return;
    TInt ncap = iTmpCapFrames ? iTmpCapFrames * 2 : 4096;
    while (ncap < aFrames) ncap *= 2;
    short* nt = new short[(size_t)ncap * iChannels];
    if (!nt) {
        iDecodeErr = KErrNoMemory;
        iEof = ETrue;
        return;
    }
    delete[] iTmp;
    iTmp = nt;
    iTmpCapFrames = ncap;
}

void CPcmAudio::QReserve(TInt aSamples)
{
    if (iQHead + iQCount + aSamples <= iQCap) return;
    if (iQHead > 0 && iQCount + aSamples <= iQCap) {
        if (iQCount > 0) memmove(iQ, iQ + iQHead, (size_t)iQCount * sizeof(short));
        iQHead = 0;
        return;
    }
    TInt ncap = iQCap ? iQCap * 2 : 8192;
    while (ncap < iQCount + aSamples) ncap *= 2;
    short* nq = new short[ncap];
    if (!nq) {
        iDecodeErr = KErrNoMemory;
        iEof = ETrue;
        return;
    }
    if (iQCount > 0) memcpy(nq, iQ + iQHead, (size_t)iQCount * sizeof(short));
    delete[] iQ;
    iQ = nq;
    iQCap = ncap;
    iQHead = 0;
}

void CPcmAudio::QAppend(const short* aSrc, TInt aCount)
{
    if (aCount <= 0) return;
    QReserve(aCount);
    if (iQHead + iQCount + aCount > iQCap) return;
    memcpy(iQ + iQHead + iQCount, aSrc, (size_t)aCount * sizeof(short));
    iQCount += aCount;
}

void CPcmAudio::ConsumeQ(TInt aSamples)
{
    if (aSamples <= 0) return;
    iQHead += aSamples;
    iQCount -= aSamples;
    if (iQCount <= 0) {
        iQCount = 0;
        iQHead = 0;
    }
}

void CPcmAudio::FeedDecoded(const int* aIn, TInt aSkipFrames, TInt aFrames)
{
    if (aFrames <= 0 || iDecodeErr != KErrNone) return;
    const int* in = aIn + (size_t)aSkipFrames * (size_t)iChannels;
    if (iUseRes) {
        TInt wanted = (TInt)(((TInt64)aFrames * iOutRate + iSrcRate - 1) / iSrcRate) + 512;
        EnsureTmp(wanted);
        if (iDecodeErr != KErrNone) return;
        int got = iRes.Process(in, aFrames, iTmp, iTmpCapFrames, false);
        if (got < 0) {
            iDecodeErr = KErrCorrupt;
            iEof = ETrue;
            return;
        }
        if (got > 0) QAppend(iTmp, got * iChannels);
    } else {
        TInt samples = aFrames * iChannels;
        QReserve(samples);
        if (iDecodeErr != KErrNone) return;
        short* dst = iQ + iQHead + iQCount;
        for (TInt i = 0; i < samples; i++) {
            int v = in[i];
            if (v > 32767) v = 32767;
            if (v < -32768) v = -32768;
            dst[i] = (short)v;
        }
        iQCount += samples;
    }
}

void CPcmAudio::FlushResampler()
{
    if (!iUseRes) return;
    for (;;) {
        EnsureTmp(256);
        if (iDecodeErr != KErrNone) return;
        int got = iRes.Process(0, 0, iTmp, iTmpCapFrames, true);
        if (got < 0) {
            iDecodeErr = KErrCorrupt;
            return;
        }
        if (got == 0) break;
        QAppend(iTmp, got * iChannels);
    }
}

TBool CPcmAudio::SkipStep()
{
    if (iSkipBefore >= iSkipTarget) { iSkipping = EFalse; return ETrue; }
    int n = DecDecode(iDecodeBuf);
    if (n <= 0) {
        if (n < 0) iDecodeErr = KErrCorrupt;
        iSkipping = EFalse;
        iEof = ETrue;
        return EFalse;
    }
    unsigned long long after = iSkipBefore + (unsigned long long)n;
    if (after <= iSkipTarget) {
        iSkipBefore = after;
        if (after == iSkipTarget) iSkipping = EFalse;
        return ETrue;
    }
    TInt skip = (TInt)(iSkipTarget - iSkipBefore);
    FeedDecoded(iDecodeBuf, skip, n - skip);
    iSkipBefore = after;
    iSkipping = EFalse;
    return ETrue;
}

TBool CPcmAudio::StepDecode()
{
    if (iEof) return EFalse;
    if (iSkipping) return SkipStep();
    TUint t0 = User::NTickCount();
    int n = DecDecode(iDecodeBuf);
    iPerfTicks += User::NTickCount() - t0;
    if (n > 0 && ++iPerfFrames >= 400) {      // decode cost: ms of CPU per second of audio
        LogF("pcm perf: %d frames, %u ms decode", (int)iPerfFrames, (unsigned)iPerfTicks);
        iPerfFrames = 0; iPerfTicks = 0;
    }
    if (n < 0) {
        LogF("pcm decode error: %s", DecError());
        iDecodeErr = KErrCorrupt;
        iEof = ETrue;
        return EFalse;
    }
    if (n == 0) {
        FlushResampler();
        iEof = ETrue;
        return iQCount > 0;
    }
    FeedDecoded(iDecodeBuf, 0, n);
    return ETrue;
}

void CPcmAudio::BufferToBeFilled(CMMFBuffer* aBuffer)
{
    if (!aBuffer || !iDs || iClosing) return;
    if (iState != EPcmPlaying) { LogF("pcm: BufferToBeFilled ignored, state %d", iState); return; }
    if (iAwaitFirst) {
        iAwaitFirst = EFalse;
        LogF("pcm: first BufferToBeFilled %u ms after PlayInitL", (unsigned)(User::NTickCount() - iBeginTick));
    }
    CMMFDataBuffer* buf = static_cast<CMMFDataBuffer*>(aBuffer);
    TDes8& data = buf->Data();
    TInt frameBytes = iChannels * 2;
    if (data.MaxLength() < frameBytes) {
        data.SetLength(0);
        if (iEof && iQCount == 0) buf->SetLastBuffer(ETrue);
        iDs->PlayData();
        return;
    }
    TInt req = aBuffer->RequestSize();
    if (req <= 0 || req > data.MaxLength()) req = data.MaxLength();
    TInt wantFrames = req / frameBytes;
    if (wantFrames <= 0) wantFrames = 1;
    TInt gotFrames = 0;
    while (gotFrames < wantFrames) {
        while (iQCount == 0 && !iEof) StepDecode();
        if (iQCount == 0) break;
        TInt avail = iQCount / iChannels;
        TInt take = wantFrames - gotFrames;
        if (take > avail) take = avail;
        TInt samples = take * iChannels;
        memcpy((TUint8*)data.Ptr() + (size_t)gotFrames * frameBytes,
               iQ + iQHead, (size_t)samples * sizeof(short));
        ConsumeQ(samples);
        gotFrames += take;
    }
    if (iPeqGen != gEqGen) {                // the equaliser changed: new filters, same stream
        iPeqGen = gEqGen;
        iPeq.Init(gEqSet, iOutRate, iChannels);
        LogF("pcm eq: %d filters at %d Hz", gEqSet.n, iOutRate);
    }
    if (iPeq.Active()) iPeq.Process((short*)data.Ptr(), gotFrames);
    if (iChannels == 2 && (gVocalPct > 0 || iVocal.Active())) {
        if (iVocalRate != iOutRate) { iVocal.Init(iOutRate); iVocalRate = iOutRate; }
        iVocal.SetAmount(gVocalPct);
        iVocal.Process((short*)data.Ptr(), gotFrames);
        gVocalMono = iVocal.Mono() ? 1 : 0;
    } else if (iChannels != 2) gVocalMono = 1;
    if (iChannels == 2) iOmtp.Process((short*)data.Ptr(), gotFrames, gOmtpFix != 0);
    TInt totalBytes = gotFrames * frameBytes;
    data.SetLength(totalBytes);
    if (iEof && iQCount == 0) buf->SetLastBuffer(ETrue);
    iSentOutFrames += gotFrames;
    iDs->PlayData();
    if (!iEof && iQCount < PrefillTarget()) StartPrefill();
}

void CPcmAudio::PlayError(TInt aError)
{
    LogF("pcm: PlayError %d, state %d, reinit %d, await first buffer %d", aError, iState, (TInt)iReinit, (TInt)iAwaitFirst);
    if (iClosing || iState != EPcmPlaying) return;
    if (aError == KErrCancel) return;      // our own Stop(); never the end of the song
    TInt pos = PositionMs();
    iSavedMs = iDurationMs > 0 ? iDurationMs : pos;
    iState = EPcmReady;
    TInt err = KErrNone;
    if (aError == KErrUnderflow || aError == KErrNone) err = iDecodeErr;
    else err = aError;
    if (err == KErrNone && iDecodeErr != KErrNone) err = iDecodeErr;
    QueueNotify(EPcmNotifyComplete, err);
}
