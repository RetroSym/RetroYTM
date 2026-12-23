// host tests for core/kfocus (keypad focus picker)
#include "check.h"
#include "../core/kfocus.h"
using namespace yt;

static FRect R(int x1, int y1, int x2, int y2) { FRect r; r.x1 = x1; r.y1 = y1; r.x2 = x2; r.y2 = y2; return r; }

int main()
    {
    // a plain list of full-width rows with a menu box on the right of each
    FRect list[6];
    for (int i = 0; i < 3; i++)
        {
        list[i * 2] = R(0, 56 + i * 64, 316, 120 + i * 64);        // open
        list[i * 2 + 1] = R(316, 56 + i * 64, 360, 120 + i * 64);  // menu
        }
    CHECK(FocusFirst(list, 6) == 0);
    CHECK(FocusPick(list[0], list, 6, KFocusDown) == 2);
    CHECK(FocusPick(list[2], list, 6, KFocusDown) == 4);
    CHECK(FocusPick(list[4], list, 6, KFocusDown) == -1);
    CHECK(FocusPick(list[4], list, 6, KFocusUp) == 2);
    CHECK(FocusPick(list[0], list, 6, KFocusUp) == -1);
    CHECK(FocusPick(list[0], list, 6, KFocusRight) == 1);     // the row's menu
    CHECK(FocusPick(list[1], list, 6, KFocusLeft) == 0);
    CHECK(FocusPick(list[1], list, 6, KFocusRight) == -1);
    CHECK(FocusPick(list[1], list, 6, KFocusDown) == 3);      // menu to the next menu

    // a card row (strip) between two full-width rows
    FRect mix[6];
    mix[0] = R(0, 0, 360, 40);                 // title row
    mix[1] = R(16, 40, 156, 240);              // cards
    mix[2] = R(168, 40, 308, 240);
    mix[3] = R(320, 40, 460, 240);             // partly off the screen
    mix[4] = R(0, 240, 360, 300);              // a row under the cards
    mix[5] = R(180, 300, 320, 500);            // a card under that, to the right
    CHECK(FocusPick(mix[0], mix, 6, KFocusDown) == 1);        // leading edges lined up: first card
    CHECK(FocusPick(mix[1], mix, 6, KFocusRight) == 2);
    CHECK(FocusPick(mix[2], mix, 6, KFocusRight) == 3);
    CHECK(FocusPick(mix[3], mix, 6, KFocusRight) == -1);
    CHECK(FocusPick(mix[2], mix, 6, KFocusLeft) == 1);
    CHECK(FocusPick(mix[2], mix, 6, KFocusDown) == 4);
    CHECK(FocusPick(mix[2], mix, 6, KFocusUp) == 0);
    CHECK(FocusPick(mix[4], mix, 6, KFocusDown) == 5);

    // player controls: prev / play / next in a row, shuffle and repeat at the ends,
    // tabs at the bottom; the nearer box wins over a far one in line
    FRect pl[7];
    pl[0] = R(14, 450, 76, 510);       // shuffle
    pl[1] = R(78, 446, 138, 514);      // prev
    pl[2] = R(140, 440, 220, 520);     // play
    pl[3] = R(222, 446, 282, 514);     // next
    pl[4] = R(284, 450, 346, 510);     // repeat
    pl[5] = R(0, 560, 76, 600);        // volume down
    pl[6] = R(0, 588, 120, 640);       // tab Up next
    CHECK(FocusPick(pl[2], pl, 7, KFocusLeft) == 1);
    CHECK(FocusPick(pl[1], pl, 7, KFocusLeft) == 0);
    CHECK(FocusPick(pl[2], pl, 7, KFocusRight) == 3);
    CHECK(FocusPick(pl[0], pl, 7, KFocusDown) == 5);
    CHECK(FocusPick(pl[2], pl, 7, KFocusDown) == 5 || FocusPick(pl[2], pl, 7, KFocusDown) == 6);
    CHECK(FocusPick(pl[5], pl, 7, KFocusUp) == 0);

    // a box holding the current one is not "down" from it; empty boxes are skipped
    FRect hold[3];
    hold[0] = R(0, 0, 360, 640);
    hold[1] = R(10, 700, 10, 760);     // empty
    hold[2] = R(0, 300, 360, 360);
    CHECK(FocusPick(R(0, 100, 360, 160), hold, 3, KFocusDown) == 2);
    CHECK(FocusPick(R(0, 100, 360, 160), hold, 2, KFocusDown) == -1);
    CHECK(FocusFirst(hold + 1, 1) == -1);
    CHECK(FocusFirst(hold, 0) == -1);
    TEST_DONE("kfocus");
    }
