// hires.h: Hi-Res Streaming Mode engine on the phone. Runs the core resolver (core/hrsource) over
// CNetHub, then streams the chosen FLAC in byte ranges (core/hrstream) into one temporary file
// that CPcmAudio reads while it grows, checks the stream's own header (core/hrprobe) before it
// calls anything lossless or Hi-Res, and analyses the first seconds in idle slices.
// Developer keys for providers that need them: E:\Data\RetroYTMN\hires_keys.txt (key=value,
// never logged). See native-app/HIRES-STREAMING.md.
#ifndef YT_HIRES_H
#define YT_HIRES_H
#include <e32base.h>
#include <f32file.h>
#include "adapters.h"
#include "hires_io.h"
#include "hrsource.h"
#include "hrstream.h"
#include "hrprobe.h"
#include "flac.h"
#include "flac_file.h"

class CHiResEngine : public CBase, public IHiResSource, public MNetClient, public MPcmStreamGate
{
public:
    static CHiResEngine* NewL(CNetHub& aHub, RFs& aFs, const TDesC& aDataDir, const TDesC8& aVersion);
    ~CHiResEngine();
    // IHiResSource
    virtual TInt Start(const TQItem& aItem, const TDesC& aPath, TInt aTier, TInt aTag, MHiResObserver& aObs);
    virtual void Stop();
    virtual TInt Tag() const { return iTag; }
    virtual const THiResStatus& Status() const { return iStatus; }
    virtual TBool CanStart() const;
    virtual MPcmStreamGate* Gate() { return this; }
    virtual TInt AvailableMs(TInt aDurMs) const;
    virtual TInt BufferPercent() const;
    virtual TInt DurationMs() const { return (TInt)iProbe.durMs; }
    // MPcmStreamGate
    virtual TBool PcmCanRead(TInt64 aPos);
    // what each provider needs (Settings > Hi-Res sources)
    void ProviderLines(RPointerArray<HBufC>& aOut);

private:
    CHiResEngine(CNetHub& aHub, RFs& aFs) : iHub(aHub), iFs(aFs), iObs(NULL), iTag(0), iReqTag(0),
        iResolving(EFalse), iProbed(EFalse), iPieceAt(0), iTimer(NULL), iIdle(NULL), iAnalysing(EFalse),
        iAnDec(NULL), iAnBuf(NULL), iTidal(NULL), iQobuz(NULL) {}
    void ConstructL(const TDesC& aDataDir, const TDesC8& aVersion);
    void LoadKeys();
    virtual void NetReply(TInt aTag, TInt aErr, TInt aHttp, const TDesC8& aBody);
    void PumpResolve();
    void ResolveFinished();
    void StartStream();
    void PumpStream();
    void PieceArrived(TInt aErr, TInt aHttp, const TDesC8& aBody);
    void TryProbe();
    TBool RejectAndRetry(const yt::Str& aWhy);
    void Fail(const yt::Str& aWhy);
    void Event(TInt aEv);
    void SetStage(TInt aStage);
    void FillFormat(const yt::hr::AudioFormat& aF, TBool aVerified);
    void ResetStream();
    static TInt TimerCb(TAny* aPtr);
    static TInt IdleCb(TAny* aPtr);
    TBool AnalyseStep();
    void StopAnalysis();

    CNetHub& iHub;
    RFs& iFs;
    MHiResObserver* iObs;
    TInt iTag;               // the player's tag for this song (0 = none)
    TInt iReqTag;            // our CNetHub tag for the request out now
    TBool iResolving;
    yt::hr::Resolver iRes;
    yt::hr::ArchiveProvider iArchive;
    yt::hr::ProviderKeys iKeys;
    yt::hr::StreamPlan iPlan;
    yt::hr::ProbeInfo iProbe;
    TBool iProbed;
    yt::Str iUrl, iHeaders;
    TFileName iPath, iDataDir;
    TInt iTier;
    TUint iPieceAt;          // tick of the piece request
    TUint iBytesPerSec;
    TUint iMargin;
    CPeriodic* iTimer;
    CIdle* iIdle;
    // analysis of the first seconds (own file handle and decoder)
    TBool iAnalysing;
    RFlacInput iAnIn;
    yt::FlacDecoder* iAnDec;
    TInt* iAnBuf;
    yt::hr::Analyser iAn;
    yt::hr::AudioFormat iFmt;
    THiResStatus iStatus;
    yt::hr::TidalCatalogue* iTidal;
    yt::hr::QobuzStub* iQobuz;
};
#endif
