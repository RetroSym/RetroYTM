// hrstream.cpp: see hrstream.h.
#include "hrstream.h"

namespace yt {
namespace hr {

StreamPlan::StreamPlan()
    : iTotal(0), iHave(0), iFrom(0), iTo(0), iChunk(kChunkBytes), iOut(false), iComplete(false), iFails(0),
      iRetryAt(0), iSpeed(0), iSamples(0)
{
}

void StreamPlan::Begin(unsigned long long aTotal, unsigned aChunk)
{
    iTotal = aTotal;
    iHave = 0;
    iFrom = iTo = 0;
    iChunk = aChunk ? aChunk : kChunkBytes;
    iOut = iComplete = false;
    iFails = 0;
    iRetryAt = 0;
    iSpeed = 0;
    iSamples = 0;
}

bool StreamPlan::NextRange(unsigned aNowMs, unsigned long long& aFrom, unsigned long long& aTo)
{
    if (iComplete || iOut) return false;
    if (iFails > 0 && (int)(aNowMs - iRetryAt) < 0) return false;
    iFrom = iHave;
    iTo = iHave + iChunk - 1;
    if (iTotal && iTo >= iTotal) iTo = iTotal - 1;
    if (iTotal && iFrom >= iTotal) { iComplete = true; return false; }
    aFrom = iFrom;
    aTo = iTo;
    iOut = true;
    return true;
}

int StreamPlan::PieceDone(int aHttp, unsigned long long aGot, unsigned aMs)
{
    if (!iOut) return ChunkFatal;
    iOut = false;
    unsigned long long want = iTo - iFrom + 1;
    if (aHttp == 200) {
        // the server ignored the range: fine only when it sent the whole (small) file at once
        if (iFrom == 0 && (iTotal == 0 ? aGot < want : aGot == iTotal)) {
            iHave = aGot;
            iTotal = aGot;
            iComplete = true;
            iFails = 0;
            return ChunkDone;
        }
        return ChunkNoRange;
    }
    if (aHttp != 206) return ChunkFatal;
    if (aGot == 0 || aGot > want) return ChunkFatal;
    iHave += aGot;
    iFails = 0;
    if (aMs > 0) {
        unsigned long long bps = aGot * 1000ULL / aMs;
        if (bps > 0xFFFFFFFFULL) bps = 0xFFFFFFFFULL;
        // weighted moving average; the first pieces count fully
        iSpeed = iSamples == 0 ? (unsigned)bps : (unsigned)((iSpeed * 2ULL + bps) / 3ULL);
        iSamples++;
    }
    if ((iTotal && iHave >= iTotal) || (!iTotal && aGot < want)) {
        if (!iTotal) iTotal = iHave;
        iComplete = true;
        return ChunkDone;
    }
    return ChunkOk;
}

int StreamPlan::PieceFailed(int aErr, int aHttp, unsigned aNowMs)
{
    (void)aErr;
    iOut = false;
    if (aHttp == 416 && iTotal == 0 && iHave > 0) {   // asked past the end of a file of unknown size
        iTotal = iHave;
        iComplete = true;
        return ChunkDone;
    }
    if (aHttp >= 400 && aHttp < 500 && aHttp != 408 && aHttp != 429) return ChunkFatal;
    iFails++;
    if (iFails > kMaxFailsInRow) return ChunkFatal;
    unsigned wait = 1000U << (iFails > 5 ? 5 : iFails);   // 2, 4, 8, 16, 32, 32 s
    if (wait > 32000) wait = 32000;
    iRetryAt = aNowMs + wait;
    return ChunkRetry;
}

void StreamPlan::Abort() { iOut = false; }

bool StreamPlan::CanStart(unsigned long long aAudioOffset, unsigned aBytesPerSec, unsigned aStartMs) const
{
    if (iComplete) return true;
    unsigned long long need = aAudioOffset + (unsigned long long)aBytesPerSec * aStartMs / 1000ULL;
    return iHave >= need;
}

bool StreamPlan::CanRead(unsigned long long aPos, unsigned aMargin) const
{
    if (iComplete) return true;
    return aPos + aMargin <= iHave;
}

unsigned StreamPlan::AheadMs(unsigned long long aPos, unsigned aBytesPerSec) const
{
    if (!aBytesPerSec || aPos >= iHave) return 0;
    unsigned long long ms = (iHave - aPos) * 1000ULL / aBytesPerSec;
    return ms > 0x7FFFFFFFULL ? 0x7FFFFFFF : (unsigned)ms;
}

bool StreamPlan::TooSlowFor(unsigned aBytesPerSec) const
{
    if (iSamples < 2 || !iSpeed) return false;    // one piece is not a measurement
    return (unsigned long long)iSpeed * 100ULL < (unsigned long long)aBytesPerSec * 115ULL;
}

unsigned long long StreamPlan::BytePosForMs(unsigned aMs, unsigned aDurMs, unsigned long long aAudioOffset,
                                            unsigned long long aTotal)
{
    if (!aDurMs || aTotal <= aAudioOffset) return aAudioOffset;
    if (aMs > aDurMs) aMs = aDurMs;
    return aAudioOffset + (aTotal - aAudioOffset) * aMs / aDurMs;
}

}  // namespace hr
}  // namespace yt
