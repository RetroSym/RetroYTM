// m3u: playlists (.m3u / .m3u8) on the memory card for RetroYTM: the songs they list, as full
// phone paths ("E:\Music\Album\01.flac"). Portable C++98 on the ytstr containers.
#ifndef YT_M3U_H
#define YT_M3U_H
#include "ytstr.h"

namespace yt {

struct M3uList {
    Str title;          // #PLAYLIST: line, or "" (then the file's name is used)
    Vec<Str> paths;     // UTF-8, backslashes, in the playlist's order; only local files (no URLs)
};

// aText: the file (UTF-8 with or without a BOM; text that is not valid UTF-8 is read as Latin-1,
// as Windows players write .m3u). aDir: the playlist's folder with its trailing backslash
// ("E:\Music\"): relative entries are joined to it ("..\x.mp3", "sub/x.mp3"); "C:/x", "E:\x",
// "\Music\x" (on the playlist's drive) and file:/// URLs are taken as they are. false: no entry.
bool ParseM3u(const Str& aText, const Str& aDir, M3uList& aOut);

// "E:\Music\a\..\b\.\x.mp3" -> "E:\Music\b\x.mp3"
Str CleanPath(const Str& aPath);

}
#endif
