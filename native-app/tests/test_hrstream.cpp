// Host test for core/hrstream.cpp: progressive buffering plan, plus a simulated stream: a real
// FLAC file (made with ffmpeg) arrives in 1 MB pieces with a failure and a back-off in between,
// the decoder only reads where the plan allows, and the decoded audio must equal a decode of the
// whole file (no gaps, nothing changed on the way).
#include "check.h"
#include "../core/hrstream.h"
#include "../core/hrprobe.h"
#include "../core/flac.h"
#include <stdlib.h>
#include <stdio.h>

using namespace yt::hr;

// a FlacInput over a buffer that only has aHave bytes yet
class GrowingInput : public yt::FlacInput {
public:
    GrowingInput(const unsigned char* d, size_t n) : iD(d), iN(n), iHave(0), iPos(0), iOverread(0) {}
    virtual size_t Read(unsigned char* aDst, size_t aLen)
    {
        if (iPos + aLen > iHave && iHave < iN) iOverread++;   // the plan must never let this happen
        size_t end = iPos + aLen > iHave ? iHave : iPos + aLen;
        size_t k = end > iPos ? end - iPos : 0;
        for (size_t i = 0; i < k; i++) aDst[i] = iD[iPos + i];
        iPos += k;
        return k;
    }
    virtual bool Seek(unsigned long long p) { if (p > iN) return false; iPos = (size_t)p; return true; }
    virtual unsigned long long Tell() const { return iPos; }
    virtual unsigned long long SizeBytes() const { return iN; }
    const unsigned char* iD;
    size_t iN, iHave, iPos;
    int iOverread;
};

static unsigned char* ReadAll(const char* p, size_t& n)
{
    FILE* f = fopen(p, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char* d = new unsigned char[(size_t)sz];
    n = fread(d, 1, (size_t)sz, f);
    fclose(f);
    return d;
}

static void PlanBasics()
{
    StreamPlan p;
    p.Begin(2500000, 1000000);
    unsigned long long a, b;
    CHECK(p.NextRange(0, a, b) && a == 0 && b == 999999);
    CHECK(!p.NextRange(0, a, b));                  // one request at a time
    CHECK(p.PieceDone(206, 1000000, 500) == ChunkOk);
    CHECK(p.Have() == 1000000);
    CHECK(p.Speed() == 2000000);
    CHECK(p.NextRange(0, a, b) && a == 1000000 && b == 1999999);
    // network error: back-off, no request until then
    CHECK(p.PieceFailed(-12, 0, 1000) == ChunkRetry);
    CHECK(p.Stalled());
    CHECK(!p.NextRange(2999, a, b));
    CHECK(p.NextRange(3000, a, b) && a == 1000000);
    CHECK(p.PieceDone(206, 1000000, 1000) == ChunkOk);
    CHECK(!p.Stalled());
    CHECK(p.NextRange(3000, a, b) && a == 2000000 && b == 2499999);   // last piece clipped to the size
    CHECK(p.PieceDone(206, 500000, 250) == ChunkDone);
    CHECK(p.Complete());
    CHECK(!p.NextRange(9999, a, b));
    CHECK(p.CanRead(2499999, 65536));              // complete: everything readable

    // unknown size: the short piece ends it
    p.Begin(0, 1000);
    CHECK(p.NextRange(0, a, b));
    CHECK(p.PieceDone(206, 1000, 10) == ChunkOk);
    CHECK(p.NextRange(0, a, b));
    CHECK(p.PieceDone(206, 10, 10) == ChunkDone && p.Total() == 1010);
    // unknown size, exact multiple: the 416 past the end ends it
    p.Begin(0, 1000);
    CHECK(p.NextRange(0, a, b) && p.PieceDone(206, 1000, 10) == ChunkOk);
    CHECK(p.NextRange(0, a, b) && p.PieceFailed(-5, 416, 0) == ChunkDone && p.Total() == 1000);

    // server ignores ranges: a small whole file is fine, a big one can't be streamed
    p.Begin(5000, 1000000);
    CHECK(p.NextRange(0, a, b) && p.PieceDone(200, 5000, 10) == ChunkDone);
    p.Begin(50000000, 1000000);
    CHECK(p.NextRange(0, a, b) && p.PieceDone(200, 1000000, 10) == ChunkNoRange);
    // 404 / 403 are final, 429 / 503 retry; too many failures in a row are final
    p.Begin(5000000, 1000000);
    CHECK(p.NextRange(0, a, b) && p.PieceFailed(-5, 404, 0) == ChunkFatal);
    p.Begin(5000000, 1000000);
    unsigned now = 0;
    int r = ChunkRetry, tries = 0;
    while (r == ChunkRetry && tries < 20) {
        now = p.RetryAtMs() + 1;
        CHECK(p.NextRange(now, a, b));
        r = p.PieceFailed(-12, tries % 2 ? 503 : 0, now);
        tries++;
    }
    CHECK(r == ChunkFatal && tries == kMaxFailsInRow + 1);

    // start / read gates
    p.Begin(10000000, 1000000);
    CHECK(p.NextRange(0, a, b) && p.PieceDone(206, 1000000, 1000) == ChunkOk);
    CHECK(p.CanStart(8000, 300000, 3000));          // 8 KB header + 3 s at 300 KB/s = 908 KB
    CHECK(!p.CanStart(8000, 300000, 4000));
    CHECK(p.CanRead(900000, 65536));
    CHECK(!p.CanRead(950000, 65536));
    CHECK(p.AheadMs(400000, 300000) == 2000);
    // speed check: one sample is not enough, two slow samples are
    CHECK(!p.TooSlowFor(800000));
    CHECK(p.NextRange(0, a, b) && p.PieceDone(206, 1000000, 2000) == ChunkOk);
    CHECK(p.TooSlowFor(800000));                    // ~667 KB/s < 800 KB/s * 1.15
    CHECK(!p.TooSlowFor(300000));
    CHECK(StreamPlan::BytePosForMs(30000, 60000, 1000, 101000) == 51000);
    CHECK(StreamPlan::BytePosForMs(90000, 60000, 1000, 101000) == 101000);
}

// decodes the whole file at once
static int DecodeAll(const unsigned char* d, size_t n, int*& out, unsigned& ch)
{
    yt::FlacMemoryInput in(d, n);
    yt::FlacDecoder dec;
    if (!dec.Open(&in)) return -1;
    ch = dec.Info().channels;
    size_t cap = (size_t)dec.Info().totalSamples * ch + 65536;
    out = new int[cap];
    int* buf = new int[(size_t)dec.Info().maxBlockSize * ch];
    size_t at = 0;
    int k;
    while ((k = dec.DecodeFrame(buf)) > 0) {
        for (int i = 0; i < k * (int)ch; i++) out[at++] = buf[i];
    }
    delete[] buf;
    return (int)(at / ch);
}

static void SimulatedStream()
{
    // 20 s of 24-bit / 96 kHz stereo noise: ~9 MB of FLAC, 10 pieces
    const char* path = "/tmp/yt_hrstream.flac";
    char cmd[512];
    snprintf(cmd, sizeof(cmd),
             "ffmpeg -y -v error -f lavfi -i \"anoisesrc=d=20:c=pink:r=96000:a=0.3\" -ac 2 -c:a flac "
             "-sample_fmt s32 -bits_per_raw_sample 24 \"%s\" 2>/dev/null", path);
    if (system(cmd) != 0) { printf("hrstream: ffmpeg missing, stream simulation skipped\n"); return; }
    size_t n = 0;
    unsigned char* d = ReadAll(path, n);
    CHECK(d && n > 4000000);
    if (!d) return;
    int* whole = 0;
    unsigned ch = 0;
    int frames = DecodeAll(d, n, whole, ch);
    CHECK(frames > 96000 * 19);

    StreamPlan plan;
    plan.Begin(n, kChunkBytes);
    GrowingInput in(d, n);
    yt::FlacDecoder dec;
    bool opened = false;
    ProbeInfo pi;
    int* buf = 0;
    int* got = new int[(size_t)frames * ch + 65536];
    size_t at = 0;
    unsigned now = 0;
    int pieces = 0, failedOnce = 0, starved = 0;
    bool started = false;
    unsigned bytesPerSec = 0;
    for (int step = 0; step < 100000 && !(plan.Complete() && opened && at >= (size_t)frames * ch); step++) {
        unsigned long long a, b;
        if ((step % 10) == 0 && plan.NextRange(now, a, b)) {   // a piece every 10 pump steps
            if (pieces == 3 && !failedOnce) {                   // a dropped connection mid-stream
                failedOnce = 1;
                CHECK(plan.PieceFailed(-12, 0, now) == ChunkRetry);
            } else {
                unsigned long long got8 = b - a + 1;
                CHECK(a == in.iHave);
                in.iHave += (size_t)got8;                        // "appended to the cache file"
                plan.PieceDone(206, got8, 400);
                pieces++;
            }
        }
        now += 100;
        if (!opened) {
            unsigned long long need = 0;
            int st = ProbeHeader(d, in.iHave, pi, &need);
            if (st == ProbeOk) {
                bytesPerSec = (unsigned)((unsigned long long)(n - pi.audioOffset) * 1000ULL / pi.durMs);
                if (plan.CanStart(pi.audioOffset, bytesPerSec, 3000)) {
                    CHECK(dec.Open(&in));
                    opened = true;
                    buf = new int[(size_t)dec.Info().maxBlockSize * ch];
                    started = true;
                }
            }
            continue;
        }
        // the pump: decode only where the plan allows (64 KB ahead or complete)
        for (int f = 0; f < 4; f++) {
            if (!plan.CanRead(in.Tell(), 65536)) { starved++; break; }
            int k = dec.DecodeFrame(buf);
            if (k <= 0) break;
            for (int i = 0; i < k * (int)ch; i++) got[at++] = buf[i];
        }
    }
    CHECK(started);
    CHECK(failedOnce == 1);
    CHECK(in.iOverread == 0);                 // never read past what had arrived
    CHECK(starved > 0);                       // the decoder really waited for pieces
    CHECK(at == (size_t)frames * ch);
    int bad = 0;
    for (size_t i = 0; i < at && i < (size_t)frames * ch; i++) if (got[i] != whole[i]) bad++;
    CHECK(bad == 0);                          // bit-exact: nothing transcoded on the way
    printf("hrstream: %d pieces, %d starved pump steps, %d frames bit-exact\n", pieces, starved, frames);
    delete[] got;
    delete[] buf;
    delete[] whole;
    delete[] d;
    remove(path);
}

int main()
{
    PlanBasics();
    SimulatedStream();
    TEST_DONE("hrstream");
}
