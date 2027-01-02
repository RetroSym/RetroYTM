#include "check.h"
#include "../core/multipress.h"
using namespace yt;

int main()
{
    MultiPress m;
    // one press
    CHECK(m.Press(1000) == MultiPress::OutNone);
    CHECK(m.WaitMs(1000) == 450);
    CHECK(m.Due(1400) == MultiPress::OutNone);
    CHECK(m.Due(1450) == MultiPress::OutToggle);
    CHECK(m.Due(1500) == MultiPress::OutNone);          // once
    CHECK(m.WaitMs(1500) == -1);
    // two presses
    m.Press(2000); m.Press(2300);
    CHECK(m.Due(2700) == MultiPress::OutNone);          // the window moved with the second
    CHECK(m.Due(2750) == MultiPress::OutNext);
    // three (and four) presses
    m.Press(3000); m.Press(3250); m.Press(3500);
    CHECK(m.Due(3950) == MultiPress::OutPrev);
    m.Press(4000); m.Press(4200); m.Press(4400); m.Press(4600);
    CHECK(m.Due(5050) == MultiPress::OutPrev);
    // a double send (80 ms apart) is one press
    m.Press(6000); m.Press(6080);
    CHECK(m.Due(6450) == MultiPress::OutToggle);
    // presses far apart are separate singles
    m.Press(7000);
    CHECK(m.Due(7500) == MultiPress::OutToggle);
    m.Press(8000);
    CHECK(m.Due(8500) == MultiPress::OutToggle);
    // off: every press toggles at once
    m.SetOn(false);
    CHECK(m.Press(9000) == MultiPress::OutToggle);
    CHECK(m.Press(9100) == MultiPress::OutToggle);
    CHECK(!m.Armed());
    m.SetOn(true);
    CHECK(m.Press(10000) == MultiPress::OutNone && m.Armed());
    TEST_DONE("multipress");
}
