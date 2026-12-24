// ui_log: E:\retroytmn_log.txt (C:\data\ when there is no card) + a microsecond clock.
#ifndef UI_LOG_H
#define UI_LOG_H
#include <e32base.h>

void UiLogOpen();
void UiLogClose();
void UiLog(TRefByValue<const TDesC> aFmt, ...);
// monotonic microseconds from the fast counter (wraps handled)
TInt64 UiNowUs();

// "perf: <name> N ms (arg)" in the log when the scope lasted at least 2 ms (page builds, list opens, taps)
class TUiPerf
    {
public:
    TUiPerf(const char* aName, TInt aArg = -1) : iName(aName), iArg(aArg), iT0(UiNowUs()) {}
    ~TUiPerf()
        {
        TInt ms = (TInt)((UiNowUs() - iT0) / 1000);
        if (ms < 2) return;
        TBuf<40> n;
        n.Copy(TPtrC8((const TUint8*)iName).Left(40));
        UiLog(_L("perf: %S %d ms (%d)"), &n, ms, iArg);
        }
private:
    const char* iName;
    TInt iArg;
    TInt64 iT0;
    };

// heartbeat / watchdog state (written by the UI thread, read by the watchdog thread)
extern volatile TInt gHbFrames;      // frames drawn
extern volatile TInt gHbIdle;        // background (CIdle) steps
extern volatile TInt gHbBeat;        // heartbeat ticks (the watchdog checks it moves)
extern const char* volatile gHbStage;// what the UI thread is doing (static string)
#define HB_STAGE(s) (gHbStage = (s))
// watchdog thread: logs "wd: ..." when the heartbeat stops for 3 s (UI thread blocked or busy
// inside one call). Start once; Stop at exit.
void UiWatchdogStart();
void UiWatchdogStop();
#endif
