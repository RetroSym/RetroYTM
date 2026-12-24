// hires_io.h: the thin interface CPlayer uses for Hi-Res Streaming Mode (the player never includes
// net.h or core/hr*). symbian/hires.cpp (CHiResEngine) implements it. All callbacks arrive on the
// UI thread's active scheduler.
#ifndef YT_HIRES_IO_H
#define YT_HIRES_IO_H
#include <e32base.h>
#include "queue.h"
#include "pcm_audio.h"

enum THiResStage
{
    EHrIdle = 0,
    EHrFinding,       // identifying the song and asking the sources
    EHrChecking,      // a match: reading the stream's header
    EHrBuffering,     // header fine, filling the start buffer
    EHrStreaming,     // playable; pieces keep coming
    EHrStalled,       // the network dropped; retrying with back-off
    EHrComplete,      // the whole file is in the temporary buffer
    EHrFailed         // nothing playable: iWhy says why
};

enum THiResEvent { EHrEvChanged = 0, EHrEvReady, EHrEvData, EHrEvFailed };

// What the Now Playing screen shows (UTF-16, ready to draw).
struct THiResStatus
{
    TInt iStage;
    TBuf<48> iFormat;      // "FLAC · 24-bit / 96 kHz" (verified from the stream header when iVerified)
    TBuf<40> iSource;      // "Internet Archive"
    TBuf<48> iOutput;      // "Plays as 16-bit / 48 kHz on this phone"
    TBuf<96> iNote;        // "likely upsampled from 44.1 kHz", "listed as 24-bit, the file is 16-bit"
    TBuf<200> iWhy;        // why there is no Hi-Res for this song
    TBuf<24> iWanted;      // the preference: "24-bit / 192 kHz"
    TInt iBits, iRate, iKbps, iChannels;
    TBool iLossless, iHiRes, iVerified, iAnalysed;
    THiResStatus() : iStage(EHrIdle), iBits(0), iRate(0), iKbps(0), iChannels(0), iLossless(EFalse),
                     iHiRes(EFalse), iVerified(EFalse), iAnalysed(EFalse) {}
};

class MHiResObserver
{
public:
    virtual void HiResEvent(TInt aTag, TInt aEvent) = 0;
};

class IHiResSource
{
public:
    // Find and stream aItem into the temporary file aPath. aTier: 0 Highest, 1 Medium, 2 Low.
    virtual TInt Start(const TQItem& aItem, const TDesC& aPath, TInt aTier, TInt aTag, MHiResObserver& aObs) = 0;
    virtual void Stop() = 0;                        // cancels, deletes the temporary file
    virtual TInt Tag() const = 0;                   // 0 = nothing running
    virtual const THiResStatus& Status() const = 0;
    virtual TBool CanStart() const = 0;             // header + start buffer are in the file
    virtual MPcmStreamGate* Gate() = 0;             // for CPcmAudio::SetStreamGate
    virtual TInt AvailableMs(TInt aDurMs) const = 0;
    virtual TInt BufferPercent() const = 0;         // -1 when complete / unknown
    virtual TInt DurationMs() const = 0;            // from STREAMINFO, 0 before the header
};
#endif
