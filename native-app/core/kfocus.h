// kfocus.h: keypad focus, portable C++98 (no Symbian headers).
// Keypad phones (S60 3rd Edition, no touch screen) move a highlight over the same
// boxes a finger taps. This picks the box an arrow key goes to: in the arrow's
// direction, those in line with the current box first (the "beam"), then the nearest.
#ifndef YT_KFOCUS_H
#define YT_KFOCUS_H
namespace yt {

struct FRect
    {
    int x1, y1, x2, y2;             // x2 / y2 exclusive
    };

enum FocusDir { KFocusUp = 0, KFocusDown, KFocusLeft, KFocusRight };

// index of the box the arrow aDir moves to from aCur, -1 when none lies that way.
// Boxes equal to aCur are skipped.
int FocusPick(const FRect& aCur, const FRect* aBoxes, int aN, int aDir);
// the first box to show: the top-most, then left-most; -1 when aN == 0
int FocusFirst(const FRect* aBoxes, int aN);

}
#endif
