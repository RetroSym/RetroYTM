#include "check.h"
#include "../core/m3u.h"
using namespace yt;

int main()
{
    M3uList l;
    Str t("\xEF\xBB\xBF#EXTM3U\r\n#PLAYLIST:Road trip\r\n#EXTINF:215,Artist - Song\r\n01 Song.flac\r\n"
          "sub/02 Other.mp3\n..\\Other\\03.m4a\n\\Music\\Root.mp3\nF:\\x\\y.ogg\n"
          "file:///E:/Music/With%20Space.mp3\nhttp://radio.example/stream\n\n# note\n./04.opus\n");
    CHECK(ParseM3u(t, Str("E:\\Music\\Trip\\"), l));
    CHECK_EQ(l.title, "Road trip");
    CHECK(l.paths.size() == 7);
    CHECK_EQ(l.paths[0], "E:\\Music\\Trip\\01 Song.flac");
    CHECK_EQ(l.paths[1], "E:\\Music\\Trip\\sub\\02 Other.mp3");
    CHECK_EQ(l.paths[2], "E:\\Music\\Other\\03.m4a");
    CHECK_EQ(l.paths[3], "E:\\Music\\Root.mp3");
    CHECK_EQ(l.paths[4], "F:\\x\\y.ogg");
    CHECK_EQ(l.paths[5], "E:\\Music\\With Space.mp3");
    CHECK_EQ(l.paths[6], "E:\\Music\\Trip\\04.opus");

    // Latin-1 (Windows) file: é as one byte
    M3uList w;
    CHECK(ParseM3u(Str("Caf\xE9.mp3\n"), Str("C:\\Data\\"), w));
    CHECK_EQ(w.paths[0], "C:\\Data\\Caf\xC3\xA9.mp3");
    CHECK(w.title.empty());

    // UTF-8 kept as it is
    M3uList u;
    CHECK(ParseM3u(Str("\xE0\xAE\xA4.flac\n"), Str("E:\\T\\"), u));
    CHECK_EQ(u.paths[0], "E:\\T\\\xE0\xAE\xA4.flac");

    M3uList e;
    CHECK(!ParseM3u(Str("#EXTM3U\n# nothing\nhttps://x/y\n"), Str("E:\\"), e));

    CHECK_EQ(CleanPath(Str("E:\\a\\..\\..\\..\\b\\.\\c")), "E:\\b\\c");
    CHECK_EQ(CleanPath(Str("E:\\a\\\\b")), "E:\\a\\b");

    TEST_DONE("m3u");
}
