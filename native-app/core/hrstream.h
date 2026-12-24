// hrstream.h: Hi-Res Streaming Mode, the progressive buffering plan. Portable C++98, host tested
// in tests/test_hrstream.cpp.
//
// The phone fetches the file in byte ranges ("Range: bytes=A-B", one at a time, into memory),
// appends each piece to a temporary cache file, and the FLAC player reads that file while it
// grows. This class decides which range comes next, when playback may start, whether the player
// may read at a position yet, how long to wait after a network error, and whether the network is
// fast enough for the chosen format. It never touches the network or files itself.
#ifndef YT_HRSTREAM_H
#define YT_HRSTREAM_H
#include "ytstr.h"

namespace yt {
namespace hr {

enum ChunkResult { ChunkOk = 0, ChunkDone, ChunkRetry, ChunkFatal, ChunkNoRange };

class StreamPlan {
public:
    StreamPlan();
    // aTotal: file size (0 = unknown: the end is the first short piece). aChunk: piece size.
    void Begin(unsigned long long aTotal, unsigned aChunk);
    void SetTotal(unsigned long long aTotal) { iTotal = aTotal; }
    // Next range to ask for. false: nothing to ask now (complete, a request is out, or waiting
    // out a back-off; see RetryAtMs).
    bool NextRange(unsigned aNowMs, unsigned long long& aFrom, unsigned long long& aTo);
    // A piece arrived (aHttp 206 for a range, 200 = the server ignored the range). aGot: bytes.
    // aMs: how long the request took. Returns ChunkOk (more to come), ChunkDone (file complete),
    // ChunkNoRange (server sends whole files only: can't stream within memory) or ChunkFatal.
    int PieceDone(int aHttp, unsigned long long aGot, unsigned aMs);
    // A piece failed (network error, timeout, 5xx). Returns ChunkRetry (back-off set) or
    // ChunkFatal (4xx, or too many failures in a row).
    int PieceFailed(int aErr, int aHttp, unsigned aNowMs);
    // The app appended less than it got (write error): forget the out piece.
    void Abort();

    unsigned long long Have() const { return iHave; }
    unsigned long long Total() const { return iTotal; }
    bool Complete() const { return iComplete; }
    bool Waiting() const { return iOut; }
    unsigned RetryAtMs() const { return iRetryAt; }
    int FailsInRow() const { return iFails; }
    bool Stalled() const { return iFails > 0; }   // last piece failed: "network interrupted, retrying"

    // Playback may open once the header (aAudioOffset bytes) plus aStartMs of audio are in.
    bool CanStart(unsigned long long aAudioOffset, unsigned aBytesPerSec, unsigned aStartMs) const;
    // The decoder may read at aPos when aMargin more bytes are in (one FLAC frame is < 64 KB),
    // or the file is complete.
    bool CanRead(unsigned long long aPos, unsigned aMargin) const;
    // ms of audio buffered ahead of aPos.
    unsigned AheadMs(unsigned long long aPos, unsigned aBytesPerSec) const;
    // Download speed in bytes per second (moving average; 0 = not measured yet).
    unsigned Speed() const { return iSpeed; }
    // true when the speed measured so far can't keep up with aBytesPerSec (with 15 % headroom).
    bool TooSlowFor(unsigned aBytesPerSec) const;
    // Byte position of aMs in the audio (no seek table: proportional, which is what the player
    // needs to know whether a seek target is downloaded yet).
    static unsigned long long BytePosForMs(unsigned aMs, unsigned aDurMs, unsigned long long aAudioOffset,
                                           unsigned long long aTotal);

private:
    unsigned long long iTotal, iHave, iFrom, iTo;
    unsigned iChunk;
    bool iOut, iComplete;
    int iFails;
    unsigned iRetryAt;
    unsigned iSpeed;
    int iSamples;
};

const unsigned kChunkBytes = 1024 * 1024;      // memory-mode body cap in CNet is 2 MB
const int kMaxFailsInRow = 6;                  // about 2 minutes of back-off in all

}  // namespace hr
}  // namespace yt
#endif
