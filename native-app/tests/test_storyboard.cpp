#include "check.h"
#include "../core/ytv.h"
using namespace yt;

int main()
{
    Str spec("https://i.ytimg.com/sb/abc123/storyboard3_L$L/$N.jpg?sqp=QQQ|48#27#100#10#10#0#default#rs$AAA|"
             "80#45#95#10#10#2000#M$M#rs$BBB|160#90#95#5#5#2000#M$M#rs$CCC");
    Storyboard sb;
    CHECK(StoryboardPick(spec, 160, sb));
    CHECK(sb.level == 2 && sb.width == 160 && sb.height == 90 && sb.cols == 5 && sb.rows == 5 && sb.count == 95 && sb.intervalMs == 2000);
    CHECK_EQ(StoryboardUrl(sb, 3), "https://i.ytimg.com/sb/abc123/storyboard3_L2/M3.jpg?sqp=QQQ&sigh=rs$CCC");
    Storyboard small;
    CHECK(StoryboardPick(spec, 60, small) && small.level == 1);
    CHECK_EQ(StoryboardUrl(small, 0), "https://i.ytimg.com/sb/abc123/storyboard3_L1/M0.jpg?sqp=QQQ&sigh=rs$BBB");
    Storyboard big;
    CHECK(StoryboardPick(spec, 300, big) && big.level == 2);      // the widest there is
    Storyboard l0;
    CHECK(StoryboardPick(spec, 10, l0) && l0.level == 0);
    CHECK_EQ(StoryboardUrl(l0, 0), "https://i.ytimg.com/sb/abc123/storyboard3_L0/default.jpg?sqp=QQQ&sigh=rs$AAA");

    StoryboardCell c;
    CHECK(StoryboardFrame(sb, 0, 190000, c) && c.sheet == 0 && c.col == 0 && c.row == 0 && c.sheetRows == 5);
    CHECK(StoryboardFrame(sb, 13000, 190000, c) && c.sheet == 0 && c.col == 1 && c.row == 1);      // frame 6
    CHECK(StoryboardFrame(sb, 52000, 190000, c) && c.sheet == 1 && c.col == 1 && c.row == 0);      // frame 26
    CHECK(StoryboardFrame(sb, 188000, 190000, c) && c.sheet == 3 && c.sheetRows == 4 && c.sheetCols == 5);  // 94: last sheet, 20 frames
    CHECK(StoryboardFrame(sb, 999999, 190000, c) && c.sheet == 3);                                  // clamped
    CHECK(StoryboardFrame(l0, 95000, 190000, c) && c.sheet == 0 && c.col == 0 && c.row == 5);       // spread: 50 of 100

    Storyboard bad;
    CHECK(!StoryboardPick(Str(""), 160, bad));
    CHECK(!StoryboardPick(Str("nonsense|1#2"), 160, bad));

    VPlayer p;
    CHECK(ParseVPlayer(Str("{\"playabilityStatus\":{\"status\":\"OK\"},\"storyboards\":{\"playerStoryboardSpecRenderer\":{\"spec\":\"https://x|1#1#1#1#1#0#d#s\"}}}"), p));
    CHECK_EQ(p.storyboard, "https://x|1#1#1#1#1#0#d#s");
    TEST_DONE("storyboard");
}
