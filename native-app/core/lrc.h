// lrc: lyrics files (.lrc) for RetroYTM: read an .lrc next to a song on the phone, and keep the
// lyrics that were found online as an .lrc, so they show again without a connection.
// Portable C++98 on the ytstr containers.
#ifndef YT_LRC_H
#define YT_LRC_H
#include "ytm.h"

namespace yt {

// "[mm:ss.xx]text" lines (several time tags on one line allowed, [ar:] style tags and an
// offset tag [offset:+/-ms] understood) -> synced lyrics, sorted by time. A file without time
// tags gives plain (unsynced) lines. A UTF-8 BOM is skipped. false: nothing in it.
bool ParseLrc(const Str& aText, Lyrics& aOut);

// lyrics -> .lrc text ("[mm:ss.cc]text" per line when synced, plain lines otherwise)
Str FormatLrc(const Lyrics& aLy);

}
#endif
