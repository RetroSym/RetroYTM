#include "check.h"
#include "../core/lrc.h"
using namespace yt;

int main()
{
    Lyrics l;
    Str t("\xEF\xBB\xBF[ar:Someone]\n[ti:Song]\n[00:12.34]First line\r\n[00:05.00]Earlier\n\n[01:02.5]Third\n[00:20][00:40]Chorus\n[bad]x\n");
    CHECK(ParseLrc(t, l));
    CHECK(l.synced);
    CHECK(l.lines.size() == 5);
    CHECK(l.lines[0].ms == 5000); CHECK_EQ(l.lines[0].text, "Earlier");
    CHECK(l.lines[1].ms == 12340); CHECK_EQ(l.lines[1].text, "First line");
    CHECK(l.lines[2].ms == 20000 && l.lines[3].ms == 40000); CHECK_EQ(l.lines[3].text, "Chorus");
    CHECK(l.lines[4].ms == 62500);

    Lyrics o;
    CHECK(ParseLrc(Str("[offset:+500]\n[00:10.00]a\n[00:00.20]b\n"), o));
    CHECK(o.lines[0].ms == 0 && o.lines[1].ms == 9500);

    Lyrics p;
    CHECK(ParseLrc(Str("Just words\nno times\n"), p));
    CHECK(!p.synced && p.lines.size() == 2);

    Lyrics e;
    CHECK(!ParseLrc(Str(""), e));
    CHECK(!ParseLrc(Str("[ar:x]\n[ti:y]\n"), e));

    Str f = FormatLrc(l);
    CHECK_EQ(f.substr(0, 19), "[00:05.00]Earlier\n[");
    Lyrics back;
    CHECK(ParseLrc(f, back));
    CHECK(back.lines.size() == l.lines.size());
    bool same = true;
    for (size_t i = 0; i < l.lines.size(); i++) if (back.lines[i].ms / 10 != l.lines[i].ms / 10 || back.lines[i].text != l.lines[i].text) same = false;
    CHECK(same);
    CHECK_EQ(FormatLrc(p), "Just words\nno times\n");

    TEST_DONE("lrc");
}
