#include "check.h"
#include "../core/holdkey.h"
using namespace yt;

int main()
{
    // on (default): a click is one step
    HoldKey k;
    CHECK(k.On());
    CHECK(k.Key(1, HoldKey::ActClick) == HoldKey::OutStep);
    CHECK(!k.Holding());

    // press + quick release: timer started, then one step at the release
    CHECK(k.Key(-1, HoldKey::ActPress) == HoldKey::OutStartTimer);
    CHECK(k.Holding());
    CHECK(k.Key(-1, HoldKey::ActRelease) == (HoldKey::OutCancelTimer | HoldKey::OutStep));
    CHECK(!k.Holding());
    CHECK(k.Timer() == 0);                        // a late timer does nothing

    // press, held past the timer: skip next, the release does nothing
    CHECK(k.Key(1, HoldKey::ActPress) == HoldKey::OutStartTimer);
    CHECK(k.Timer() == 1);
    CHECK(k.Timer() == 0);                        // only once per hold
    CHECK(k.Key(1, HoldKey::ActPress) == HoldKey::OutNone);   // repeats while held: ignored
    CHECK(k.Key(1, HoldKey::ActRelease) == HoldKey::OutCancelTimer);
    CHECK(!k.Holding());

    // volume down held: previous
    k.Key(-1, HoldKey::ActPress);
    CHECK(k.Timer() == -1);
    CHECK(k.Key(-1, HoldKey::ActRelease) == HoldKey::OutCancelTimer);

    // a repeated press before the timer does not restart it
    CHECK(k.Key(1, HoldKey::ActPress) == HoldKey::OutStartTimer);
    CHECK(k.Key(1, HoldKey::ActPress) == HoldKey::OutNone);
    CHECK(k.Key(1, HoldKey::ActRelease) == (HoldKey::OutCancelTimer | HoldKey::OutStep));

    // stray release (no press seen): nothing
    CHECK(k.Key(1, HoldKey::ActRelease) == HoldKey::OutNone);

    // the other button pressed while one is held: start over with it
    k.Key(1, HoldKey::ActPress);
    CHECK(k.Key(-1, HoldKey::ActPress) == (HoldKey::OutCancelTimer | HoldKey::OutStartTimer));
    CHECK(k.Key(1, HoldKey::ActRelease) == HoldKey::OutNone);     // the first one's release: ignored
    CHECK(k.Timer() == -1);
    CHECK(k.Key(-1, HoldKey::ActRelease) == HoldKey::OutCancelTimer);

    // a click while a press is pending: cancel the hold, one step
    k.Key(1, HoldKey::ActPress);
    CHECK(k.Key(1, HoldKey::ActClick) == (HoldKey::OutCancelTimer | HoldKey::OutStep));
    CHECK(k.Timer() == 0);

    // Reset (key target re-registered mid hold): the timer and release do nothing
    k.Key(1, HoldKey::ActPress);
    k.Reset();
    CHECK(k.Timer() == 0);
    CHECK(k.Key(1, HoldKey::ActRelease) == HoldKey::OutNone);

    // off: the old behaviour, a step on every press or click, never a timer
    HoldKey o;
    o.SetOn(false);
    CHECK(o.Key(1, HoldKey::ActPress) == HoldKey::OutStep);
    CHECK(o.Key(1, HoldKey::ActRelease) == HoldKey::OutNone);
    CHECK(o.Key(-1, HoldKey::ActClick) == HoldKey::OutStep);
    CHECK(o.Timer() == 0);

    // switching off mid hold forgets it
    HoldKey s;
    s.Key(1, HoldKey::ActPress);
    s.SetOn(false);
    CHECK(s.Timer() == 0);
    CHECK(!s.Holding());

    TEST_DONE("holdkey");
}
