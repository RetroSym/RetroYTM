#include "alarm.h"
#include "log.h"

CWakeAlarm* CWakeAlarm::NewL(MWakeAlarmObserver& aObs)
    {
    CWakeAlarm* self = new (ELeave) CWakeAlarm(aObs);
    CleanupStack::PushL(self);
    self->ConstructL();
    CActiveScheduler::Add(self);
    CleanupStack::Pop(self);
    return self;
    }

TTime CWakeAlarm::NextAt(TInt aMinuteOfDay, const TTime& aNow)
    {
    TDateTime d = aNow.DateTime();
    d.SetHour(aMinuteOfDay / 60);
    d.SetMinute(aMinuteOfDay % 60);
    d.SetSecond(0);
    d.SetMicroSecond(0);
    TTime t(d);
    if (t <= aNow) t += TTimeIntervalDays(1);
    return t;
    }

void CWakeAlarm::Arm(TInt aMinuteOfDay)
    {
    Cancel();
    iMin = Max(0, Min(1439, aMinuteOfDay));
    iOn = ETrue;
    TTime now;
    now.HomeTime();
    TTime at = NextAt(iMin, now);
    TTimeIntervalMinutes m;
    at.MinutesFrom(now, m);
    LogF("alarm: in %d min", m.Int());
    At(at);
    }

void CWakeAlarm::RunL()
    {
    TInt st = iStatus.Int();
    if (st == KErrAbort || st == KErrUnderflow || st == KErrOverflow)
        {
        // the clock was changed (or the time had passed): count again
        LogF("alarm: clock changed (%d), armed again", st);
        Arm(iMin);
        return;
        }
    Arm(iMin);                          // tomorrow
    if (st == KErrNone) iObs.WakeAlarmFired();
    }
