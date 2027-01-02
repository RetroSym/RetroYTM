// The wake-up alarm: a daily time at which RetroYTM starts a song, quietly at first and louder over
// half a minute. It lives in the app, so RetroYTM has to be running (in the background is fine);
// a phone restart or closing the app turns it off until the app runs again.
#ifndef ALARM_H
#define ALARM_H
#include <e32base.h>

class MWakeAlarmObserver
    {
public:
    virtual void WakeAlarmFired() = 0;
    };

class CWakeAlarm : public CTimer
    {
public:
    static CWakeAlarm* NewL(MWakeAlarmObserver& aObs);
    void Arm(TInt aMinuteOfDay);        // the next time it is aMinuteOfDay (0..1439) on the phone's clock
    void Disarm() { Cancel(); iOn = EFalse; }
    TBool On() const { return iOn; }
    static TTime NextAt(TInt aMinuteOfDay, const TTime& aNow);   // local (home) time
private:
    CWakeAlarm(MWakeAlarmObserver& aObs) : CTimer(EPriorityStandard), iObs(aObs), iOn(EFalse), iMin(0) {}
    void RunL();
    MWakeAlarmObserver& iObs;
    TBool iOn;
    TInt iMin;
    };
#endif
