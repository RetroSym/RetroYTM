// Which language is a song in? Portable C++98, no Symbian headers.
// GuessLanguage: first match wins: (a) a language tag (ID3 TLAN, FLAC/Vorbis LANGUAGE: ISO 639
// codes or names), (b) a language word in the genre, album, artist or folder path (whole words,
// case ignored: Telugu, Tollywood, Hindi, Bollywood ...), (c) the script of the title / artist /
// album, (d) "Other" (Latin-script titles with no hint).
#ifndef YT_LANG_H
#define YT_LANG_H

#include "ytstr.h"

namespace yt {

// "tel" / "te" / "Telugu" -> "Telugu". "" when the text names no language we know.
Str LangFromCode(const Str& aCode);

Str GuessLanguage(const Str& aLangTag, const Str& aGenre, const Str& aAlbum, const Str& aArtist,
                  const Str& aPath, const Str& aTitle);

}  // namespace yt

#endif
