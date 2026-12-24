// hires.cpp: see hires.h.
#include "hires.h"
#include <stdio.h>
#include "textconv.h"
#include "log.h"

using namespace yt::hr;

static const TInt KStartBufferMs = 4000;          // audio buffered before playback opens
static const TInt KAnalyseAfterMs = 8000;         // the analyser starts when this much is in
static const TInt KMaxHeadBytes = 4 * 1024 * 1024; // metadata (a cover) bigger than this: not streamed
static const TInt KMaxFramesPerSlice = 3;

static yt::Str U64(unsigned long long v)
{
    char b[24];
    int n = 0;
    do { b[n++] = (char)('0' + (int)(v % 10)); v /= 10; } while (v && n < 23);
    yt::Str s;
    while (n > 0) s += b[--n];
    return s;
}

CHiResEngine* CHiResEngine::NewL(CNetHub& aHub, RFs& aFs, const TDesC& aDataDir, const TDesC8& aVersion)
{
    CHiResEngine* e = new (ELeave) CHiResEngine(aHub, aFs);
    CleanupStack::PushL(e);
    e->ConstructL(aDataDir, aVersion);
    CleanupStack::Pop(e);
    return e;
}

void CHiResEngine::ConstructL(const TDesC& aDataDir, const TDesC8& aVersion)
{
    iDataDir.Copy(aDataDir);
    if (iDataDir.Length() == 0 || iDataDir[iDataDir.Length() - 1] != '\\') iDataDir.Append('\\');
    iTimer = CPeriodic::NewL(CActive::EPriorityStandard);
    iIdle = CIdle::NewL(CActive::EPriorityIdle);
    LoadKeys();
    iTidal = new (ELeave) TidalCatalogue(iKeys);
    iQobuz = new (ELeave) QobuzStub(iKeys);
    iRes.AddProvider(&iArchive);
    iRes.AddProvider(iTidal);
    iRes.AddProvider(iQobuz);
    yt::Str ua("RetroYTM/");
    ua += tc::Str8(aVersion);
    ua += " ( https://github.com/RetroSym/RetroYTM )";
    iRes.SetUserAgent(ua);
    // a temporary stream file left from an earlier run
    TFileName old(iDataDir);
    old.Append(_L("cache\\hires_stream.hrs"));
    iFs.Delete(old);
    LogLine("hires: engine ready (sources: Internet Archive; TIDAL catalogue; Qobuz stub)");
}

CHiResEngine::~CHiResEngine()
{
    Stop();
    delete iTimer;
    delete iIdle;
    delete iTidal;
    delete iQobuz;
}

void CHiResEngine::LoadKeys()
{
    // hires_keys.txt: tidal_client_id=..., tidal_client_secret=..., tidal_country=IN,
    // qobuz_app_id=..., qobuz_app_secret=...  (never logged)
    TFileName p(iDataDir);
    p.Append(_L("hires_keys.txt"));
    RFile f;
    if (f.Open(iFs, p, EFileRead | EFileShareAny) != KErrNone) return;
    TInt size = 0;
    f.Size(size);
    if (size <= 0 || size > 8192) { f.Close(); return; }
    HBufC8* b = HBufC8::New(size);
    if (!b) { f.Close(); return; }
    TPtr8 bp = b->Des();
    f.Read(bp);
    f.Close();
    yt::Str all = tc::Str8(*b);
    delete b;
    size_t i = 0;
    while (i < all.size()) {
        size_t j = all.find('\n', i);
        if (j == yt::Str::npos) j = all.size();
        yt::Str line = all.substr(i, j - i);
        while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == ' ')) line.erase(line.size() - 1);
        size_t eq = line.find('=');
        if (eq != yt::Str::npos && line.size() > 0 && line[0] != '#') {
            yt::Str k = line.substr(0, eq), v = line.substr(eq + 1);
            if (k == "tidal_client_id") iKeys.tidalClientId = v;
            else if (k == "tidal_client_secret") iKeys.tidalClientSecret = v;
            else if (k == "tidal_country") iKeys.tidalCountry = v;
            else if (k == "qobuz_app_id") iKeys.qobuzAppId = v;
            else if (k == "qobuz_app_secret") iKeys.qobuzAppSecret = v;
        }
        i = j + 1;
    }
    LogF("hires: keys file read (tidal %d, qobuz %d)", iKeys.tidalClientId.empty() ? 0 : 1,
         iKeys.qobuzAppId.empty() ? 0 : 1);
}

void CHiResEngine::ProviderLines(RPointerArray<HBufC>& aOut)
{
    Provider* ps[3] = { &iArchive, iTidal, iQobuz };
    for (TInt i = 0; i < 3; i++) {
        yt::Str s(ps[i]->Name());
        s += ": ";
        s += ps[i]->AccessNote();
        HBufC* h = NULL;
        TRAPD(e, h = tc::ToUtf16L(s));
        if (e == KErrNone && h && aOut.Append(h) != KErrNone) delete h;
    }
}

// ------------------------------------------------------------------ start / stop
TInt CHiResEngine::Start(const TQItem& aItem, const TDesC& aPath, TInt aTier, TInt aTag, MHiResObserver& aObs)
{
    Stop();
    iObs = &aObs;
    iTag = aTag;
    iTier = aTier;
    iPath.Copy(aPath);
    iStatus = THiResStatus();
    tc::ToUtf16(TierWanted(aTier), iStatus.iWanted);
    TrackRef ref;
    tc::ToUtf8(aItem.iTitle, ref.title);
    tc::ToUtf8(aItem.iArtist, ref.artist);
    tc::ToUtf8(aItem.iAlbum, ref.album);
    ref.durMs = aItem.iDurSecs > 0 ? (unsigned)aItem.iDurSecs * 1000U : 0;
    iRes.Start(ref, aTier, true);
    iResolving = ETrue;
    SetStage(EHrFinding);
    LogF("hires: finding a lossless match (tier %d)", aTier);
    PumpResolve();
    return KErrNone;
}

void CHiResEngine::Stop()
{
    iHub.CancelClient(*this);
    if (iTimer) iTimer->Cancel();
    StopAnalysis();
    iResolving = EFalse;
    iProbed = EFalse;
    if (iPath.Length()) iFs.Delete(iPath);      // temporary buffer only: nothing is kept
    iTag = 0;
    iObs = NULL;
}

void CHiResEngine::SetStage(TInt aStage) { iStatus.iStage = aStage; }

void CHiResEngine::Event(TInt aEv)
{
    if (iObs && iTag) iObs->HiResEvent(iTag, aEv);
}

void CHiResEngine::Fail(const yt::Str& aWhy)
{
    StopAnalysis();
    if (iTimer) iTimer->Cancel();
    iHub.CancelClient(*this);
    iResolving = EFalse;
    SetStage(EHrFailed);
    tc::ToUtf16(aWhy, iStatus.iWhy);
    LogLine(("hires: failed: " + aWhy).c_str());
    Event(EHrEvFailed);
}

// ------------------------------------------------------------------ resolve
void CHiResEngine::PumpResolve()
{
    for (TInt guard = 0; guard < 32; guard++) {
        HttpReq q;
        if (!iRes.Next(q)) { ResolveFinished(); return; }
        iReqTag++;
        TInt id = q.post ? iHub.Post(*this, iReqTag, q.url, q.headers, q.body, KNetPrioUser)
                         : iHub.Get(*this, iReqTag, q.url, q.headers, KNetPrioUser);
        if (id > 0) return;
        iRes.Feed(id, 0, "", 0);            // could not queue: the resolver moves on
    }
    ResolveFinished();
}

void CHiResEngine::NetReply(TInt aTag, TInt aErr, TInt aHttp, const TDesC8& aBody)
{
    if (aTag != iReqTag || !iTag) return;
    if (iResolving) {
        iRes.Feed(aErr, aHttp, (const char*)aBody.Ptr(), (size_t)aBody.Length());
        PumpResolve();
        return;
    }
    PieceArrived(aErr, aHttp, aBody);
}

void CHiResEngine::ResolveFinished()
{
    iResolving = EFalse;
    for (size_t i = 0; i < iRes.Log().size(); i++) LogLine(("hires: " + iRes.Log()[i]).c_str());
    if (!iRes.Found()) {
        Fail(iRes.Why());
        return;
    }
    StartStream();
}

void CHiResEngine::FillFormat(const AudioFormat& aF, TBool aVerified)
{
    tc::ToUtf16(FormatLabel(aF), iStatus.iFormat);
    iStatus.iBits = (TInt)aF.bits;
    iStatus.iRate = (TInt)aF.rate;
    iStatus.iKbps = (TInt)aF.kbps;
    iStatus.iChannels = (TInt)aF.channels;
    iStatus.iLossless = IsLossless(aF) ? ETrue : EFalse;
    iStatus.iVerified = aVerified;
    iStatus.iHiRes = (aVerified && IsHiRes(aF)) ? ETrue : EFalse;   // never before the header is read
    DeviceCaps caps;
    yt::Str out;
    if (aVerified) {
        AudioFormat o = DeviceOutput(aF, caps);
        char b[16];
        sprintf(b, "%u-bit / ", o.bits);
        out = (OutputConverts(aF, caps) ? "Plays as " : "Plays unchanged: ");
        out += b;
        out += RateLabel(o.rate);
        out += " on this phone";
    }
    tc::ToUtf16(out, iStatus.iOutput);
}

// ------------------------------------------------------------------ stream
void CHiResEngine::ResetStream()
{
    StopAnalysis();
    iProbed = EFalse;
    iProbe = ProbeInfo();
    iBytesPerSec = 0;
    iMargin = 262144;
    iFs.Delete(iPath);
    RFile f;
    if (f.Replace(iFs, iPath, EFileWrite | EFileShareAny) == KErrNone) f.Close();
}

void CHiResEngine::StartStream()
{
    HttpReq q;
    if (!iRes.StreamRequest(q)) { Fail(iRes.Why()); return; }
    iUrl = q.url;
    iHeaders = q.headers;
    iFmt = iRes.BestFormat();
    Provider* p = iRes.BestProvider();
    tc::ToUtf16(yt::Str(p ? p->Name() : "?"), iStatus.iSource);
    FillFormat(iFmt, EFalse);
    iStatus.iNote.Zero();
    iStatus.iAnalysed = EFalse;
    SetStage(EHrChecking);
    ResetStream();
    iPlan.Begin(iFmt.bytes, kChunkBytes);
    LogLine(("hires: streaming " + iRes.Best().provider + " " + iRes.Best().id).c_str());
    Event(EHrEvChanged);
    PumpStream();
}

TInt CHiResEngine::TimerCb(TAny* aPtr)
{
    CHiResEngine* e = static_cast<CHiResEngine*>(aPtr);
    e->PumpStream();
    return 0;
}

void CHiResEngine::PumpStream()
{
    if (iResolving || !iTag || iStatus.iStage == EHrFailed) return;
    if (iPlan.Complete()) { if (iTimer) iTimer->Cancel(); return; }
    if (iPlan.Waiting()) return;
    unsigned long long a = 0, b = 0;
    if (!iPlan.NextRange(User::NTickCount(), a, b)) {
        // waiting out a back-off: look again in a second
        if (iTimer && !iTimer->IsActive()) iTimer->Start(1000000, 1000000, TCallBack(TimerCb, this));
        return;
    }
    if (iTimer) iTimer->Cancel();
    yt::Str h = iHeaders;
    if (!h.empty()) h += "\r\n";
    h += "Range: bytes=" + U64(a) + "-" + U64(b);
    iReqTag++;
    iPieceAt = User::NTickCount();
    TInt id = iHub.Get(*this, iReqTag, iUrl, h, KNetPrioPlayback);
    if (id <= 0) {
        iPlan.PieceFailed(id, 0, User::NTickCount());
        if (iTimer && !iTimer->IsActive()) iTimer->Start(1000000, 1000000, TCallBack(TimerCb, this));
    }
}

void CHiResEngine::PieceArrived(TInt aErr, TInt aHttp, const TDesC8& aBody)
{
    TUint now = User::NTickCount();
    TUint ms = now - iPieceAt;
    if (aErr == KErrNone && (aHttp == 206 || aHttp == 200)) {
        // the server ignored the range on a big file: don't write a piece we can't place
        if (aHttp == 200 && !(iPlan.Have() == 0 && (iPlan.Total() == 0 || (unsigned)aBody.Length() == iPlan.Total()))) {
            iPlan.PieceDone(aHttp, (unsigned long long)aBody.Length(), ms);
            RejectAndRetry(yt::Str("the server can't send the file in pieces"));
            return;
        }
        RFile f;
        TInt e = f.Open(iFs, iPath, EFileWrite | EFileShareAny);
        if (e == KErrNotFound) e = f.Create(iFs, iPath, EFileWrite | EFileShareAny);
        if (e == KErrNone) {
            TInt end = 0;
            f.Seek(ESeekEnd, end);
            e = f.Write(aBody);
            f.Close();
        }
        if (e != KErrNone) {
            iPlan.Abort();
            LogF("hires: cannot write the temporary file %d", e);
            Fail(yt::Str("Hi-Res stopped: the memory card is full or not writable."));
            return;
        }
        TInt r = iPlan.PieceDone(aHttp, (unsigned long long)aBody.Length(), ms);
        if (r == ChunkNoRange || r == ChunkFatal) {
            RejectAndRetry(yt::Str(r == ChunkNoRange ? "the server can't send the file in pieces" : "bad piece"));
            return;
        }
        TInt oldStage = iStatus.iStage;
        if (!iProbed) {
            TryProbe();
            if (!iTag || iStatus.iStage == EHrFailed) return;
            if (!iProbed && iStatus.iStage != EHrChecking) return;   // a retry with another file started
        }
        if (iProbed) {
            TInt stage = iPlan.Complete() ? EHrComplete : (CanStart() ? EHrStreaming : EHrBuffering);
            SetStage(stage);
            if (iBytesPerSec && iPlan.TooSlowFor(iBytesPerSec) && iStatus.iNote.Length() == 0)
                iStatus.iNote.Copy(_L("The network is slower than this stream: expect pauses."));
            if (iAnalysing && iIdle && !iIdle->IsActive()) iIdle->Start(TCallBack(IdleCb, this));
            if (stage != oldStage) Event(EHrEvChanged);
            Event(EHrEvData);
        }
        PumpStream();
        return;
    }
    TInt r = iPlan.PieceFailed(aErr, aHttp, now);
    LogF("hires: piece failed %d http %d -> %d (fails %d)", aErr, aHttp, r, iPlan.FailsInRow());
    if (r == ChunkDone) {
        SetStage(EHrComplete);
        Event(EHrEvData);
        return;
    }
    if (r == ChunkFatal) {
        if (!iProbed) {
            yt::Str why("HTTP ");
            why += U64((unsigned long long)(aHttp > 0 ? aHttp : 0));
            if (aHttp <= 0) why = "network error";
            RejectAndRetry(why);
        } else {
            Fail(yt::Str("The Hi-Res stream stopped: the network dropped too many times."));
        }
        return;
    }
    SetStage(EHrStalled);
    Event(EHrEvChanged);
    PumpStream();                              // starts the back-off timer
}

void CHiResEngine::TryProbe()
{
    unsigned long long have = iPlan.Have();
    TInt n = have > (unsigned long long)KMaxHeadBytes ? KMaxHeadBytes : (TInt)have;
    TInt want = n < 262144 ? n : 262144;     // most headers fit; read more only when asked
    for (TInt pass = 0; pass < 2; pass++) {
        HBufC8* b = HBufC8::New(want > 0 ? want : 1);
        if (!b) { Fail(yt::Str("out of memory")); return; }
        TPtr8 bp = b->Des();
        RFile f;
        TInt e = f.Open(iFs, iPath, EFileRead | EFileShareAny);
        if (e == KErrNone) { e = f.Read(bp, want); f.Close(); }
        unsigned long long need = 0;
        TInt st = e == KErrNone ? ProbeHeader(bp.Ptr(), (size_t)bp.Length(), iProbe, &need) : ProbeBad;
        delete b;
        if (st == ProbeOk) break;
        if (st == ProbeNeedMore) {
            if (need > (unsigned long long)KMaxHeadBytes) { RejectAndRetry(yt::Str("header too big to stream")); return; }
            if (need > 0 && need <= (unsigned long long)n && (TInt)need > want && pass == 0) { want = (TInt)need; continue; }
            if (have >= (unsigned long long)KMaxHeadBytes) { RejectAndRetry(yt::Str("header too big to stream")); return; }
            return;                            // wait for the next piece
        }
        RejectAndRetry(yt::Str(st == ProbeNotAudio ? "not an audio file" : "broken FLAC header"));
        return;
    }
    if (iProbe.codec != CodecFlac) {
        RejectAndRetry("the file is " + yt::Str(CodecName(iProbe.codec)) + ", not FLAC");
        return;
    }
    unsigned long long total = iPlan.Total() ? iPlan.Total() : iFmt.bytes;
    AudioFormat v = ProbeFormat(iProbe, total);
    yt::Str note;
    if (iFmt.bits && iFmt.bits != v.bits) {
        char b[64];
        sprintf(b, "listed as %u-bit, the file is %u-bit", iFmt.bits, v.bits);
        note = b;
    }
    iFmt = v;
    FillFormat(v, ETrue);
    tc::ToUtf16(note, iStatus.iNote);
    iProbed = ETrue;
    if (total > iProbe.audioOffset && iProbe.durMs)
        iBytesPerSec = (TUint)(((total - iProbe.audioOffset) * 1000ULL) / iProbe.durMs);
    else
        iBytesPerSec = v.kbps ? v.kbps * 125 : (TUint)(iProbe.rate * iProbe.channels * (iProbe.bits / 8) * 6 / 10);
    if (!iBytesPerSec) iBytesPerSec = 200000;
    iMargin = iProbe.maxFrameBytes ? iProbe.maxFrameBytes + 8192 : 262144;
    if (iMargin < 65536) iMargin = 65536;
    LogF("hires: header %d-bit %d Hz %d ch, %d ms, audio at %d, %d B/s", (TInt)iProbe.bits, (TInt)iProbe.rate,
         (TInt)iProbe.channels, (TInt)iProbe.durMs, (TInt)iProbe.audioOffset, (TInt)iBytesPerSec);
    iAnalysing = ETrue;                        // starts once KAnalyseAfterMs are in
    Event(EHrEvChanged);
}

TBool CHiResEngine::RejectAndRetry(const yt::Str& aWhy)
{
    LogLine(("hires: rejected: " + aWhy).c_str());
    StopAnalysis();
    iHub.CancelClient(*this);
    if (iRes.Reject(aWhy)) {
        StartStream();
        return ETrue;
    }
    Fail(iRes.Why());
    return EFalse;
}

TBool CHiResEngine::CanStart() const
{
    return iProbed && iPlan.CanStart(iProbe.audioOffset, iBytesPerSec, KStartBufferMs);
}

TBool CHiResEngine::PcmCanRead(TInt64 aPos)
{
    if (aPos < 0) aPos = 0;
    return iPlan.CanRead((unsigned long long)aPos, iMargin) ? ETrue : EFalse;
}

TInt CHiResEngine::AvailableMs(TInt aDurMs) const
{
    if (!iProbed) return 0;
    if (iPlan.Complete()) return aDurMs;
    if (!iBytesPerSec || iPlan.Have() <= iProbe.audioOffset) return 0;
    unsigned long long ms = (iPlan.Have() - iProbe.audioOffset) * 1000ULL / iBytesPerSec;
    if (aDurMs > 0 && ms > (unsigned long long)aDurMs) ms = (unsigned long long)aDurMs;
    return (TInt)ms;
}

TInt CHiResEngine::BufferPercent() const
{
    if (iPlan.Complete() || !iPlan.Total()) return -1;
    return (TInt)(iPlan.Have() * 100ULL / iPlan.Total());
}

// ------------------------------------------------------------------ analysis (idle slices)
TInt CHiResEngine::IdleCb(TAny* aPtr)
{
    return static_cast<CHiResEngine*>(aPtr)->AnalyseStep() ? 1 : 0;
}

void CHiResEngine::StopAnalysis()
{
    if (iIdle) iIdle->Cancel();
    iAnalysing = EFalse;
    delete iAnDec;
    iAnDec = NULL;
    delete[] iAnBuf;
    iAnBuf = NULL;
    iAnIn.Close();
}

TBool CHiResEngine::AnalyseStep()
{
    if (!iAnalysing || !iProbed || !iTag) return EFalse;
    if (!iAnDec) {
        unsigned long long need = iProbe.audioOffset + (unsigned long long)iBytesPerSec * KAnalyseAfterMs / 1000ULL;
        if (!iPlan.Complete() && iPlan.Have() < need) return EFalse;      // next piece restarts us
        if (iAnIn.Open(iFs, iPath) != KErrNone) { iAnalysing = EFalse; return EFalse; }
        iAnDec = new yt::FlacDecoder;
        if (!iAnDec || !iAnDec->Open(&iAnIn)) { StopAnalysis(); return EFalse; }
        const yt::FlacInfo& fi = iAnDec->Info();
        TInt block = fi.maxBlockSize >= 16 && fi.maxBlockSize <= 65536 ? (TInt)fi.maxBlockSize : 4096;
        iAnBuf = new TInt[(TInt)block * (TInt)fi.channels];
        if (!iAnBuf) { StopAnalysis(); return EFalse; }
        iAn.Begin(fi.bitsPerSample, fi.sampleRate, fi.channels);
        return ETrue;
    }
    for (TInt k = 0; k < KMaxFramesPerSlice && !iAn.Enough(); k++) {
        if (!PcmCanRead((TInt64)iAnIn.Tell())) return EFalse;             // wait for data
        int n = iAnDec->DecodeFrame(iAnBuf);
        if (n <= 0) break;
        iAn.Feed(iAnBuf, n);
    }
    if (!iAn.Enough() && !iPlan.Complete()) return ETrue;
    unsigned effBits = 0, effRate = 0;
    int v = iAn.Verdict(&effBits, &effRate);
    double lo, mi, ai, hi;
    iAn.Bands(&lo, &mi, &ai, &hi);
    LogF("hires: analysis verdict %d, bits %d rate %d, bands mid %d air %d high %d dB", v, (TInt)effBits,
         (TInt)effRate, (TInt)mi, (TInt)ai, (TInt)hi);
    if (v == VerdictPadded || v == VerdictUpsampled || v == VerdictLossySource) {
        yt::Str note;
        AudioFormat f = Analyser::Apply(iFmt, v, effBits, effRate, &note);
        iFmt = f;
        FillFormat(f, ETrue);
        tc::ToUtf16(note, iStatus.iNote);
    }
    iStatus.iAnalysed = ETrue;
    StopAnalysis();
    Event(EHrEvChanged);
    return EFalse;
}
