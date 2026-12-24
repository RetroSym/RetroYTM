#include "check.h"
#include "../core/lang.h"
#include "../core/id3.h"
using namespace yt;

// an ID3v2.3 tag with the given text frames (ISO-8859-1 text)
static Str Frame(const char* id, const char* text) {
    Str body = Str("\0", 1) + text;
    unsigned n = (unsigned)body.size();
    Str f(id);
    f += (char)(n >> 24); f += (char)(n >> 16); f += (char)(n >> 8); f += (char)n;
    f += Str("\0\0", 2);
    return f + body;
}

static Str Tag(const Str& frames) {
    unsigned n = (unsigned)frames.size();
    Str t("ID3");
    t += (char)3; t += (char)0; t += (char)0;
    t += (char)((n >> 21) & 0x7F); t += (char)((n >> 14) & 0x7F); t += (char)((n >> 7) & 0x7F); t += (char)(n & 0x7F);
    return t + frames;
}

int main()
{
    // (a) tags win over everything
    CHECK_EQ(GuessLanguage("tel", "Hindi", "", "", "E:\\Music\\Hindi\\", ""), "Telugu");
    CHECK_EQ(GuessLanguage("ta", "", "", "", "", ""), "Tamil");
    CHECK_EQ(GuessLanguage("xxx;hin", "", "", "", "", ""), "Hindi");   // first known code in a list
    CHECK_EQ(GuessLanguage("Malayalam", "", "", "", "", ""), "Malayalam");
    CHECK_EQ(LangFromCode(" ENG "), "English");
    CHECK_EQ(LangFromCode("zzz"), "");
    // (b) words, whole words, any case; genre before album before artist before path
    CHECK_EQ(GuessLanguage("", "Tollywood", "", "", "", ""), "Telugu");
    CHECK_EQ(GuessLanguage("", "", "Kollywood Hits", "", "", ""), "Tamil");
    CHECK_EQ(GuessLanguage("", "", "", "", "F:\\Music\\PUNJABI\\a\\", "Song"), "Punjabi");
    CHECK_EQ(GuessLanguage("", "Bollywood", "Tamil", "", "", ""), "Hindi");
    CHECK_EQ(GuessLanguage("", "", "", "", "E:\\Music\\Hindustani\\", ""), "Other");   // not a whole word
    CHECK_EQ(GuessLanguage("", "Pop", "", "", "E:\\Music\\English Pop\\", ""), "English");
    // (c) script of the title / artist / album
    CHECK_EQ(GuessLanguage("", "", "", "", "", "\xE0\xB0\xA4\xE0\xB1\x86\xE0\xB0\xB2\xE0\xB1\x81\xE0\xB0\x97\xE0\xB1\x81"), "Telugu");
    CHECK_EQ(GuessLanguage("", "", "", "\xE0\xA4\xB9\xE0\xA4\xBF\xE0\xA4\xA8\xE0\xA5\x8D\xE0\xA4\xA6\xE0\xA5\x80", "", "x"), "Hindi");
    CHECK_EQ(GuessLanguage("", "", "", "", "", "\xE0\xAE\xA4\xE0\xAE\xAE\xE0\xAE\xBF\xE0\xAE\xB4\xE0\xAF\x8D"), "Tamil");
    CHECK_EQ(GuessLanguage("", "", "", "", "", "\xE0\xB2\x95\xE0\xB2\xA8\xE0\xB3\x8D\xE0\xB2\xA8\xE0\xB2\xA1"), "Kannada");
    CHECK_EQ(GuessLanguage("", "", "", "", "", "\xE0\xB4\xAE\xE0\xB4\xB2\xE0\xB4\xAF\xE0\xB4\xBE\xE0\xB4\xB3\xE0\xB4\x82"), "Malayalam");
    CHECK_EQ(GuessLanguage("", "", "", "", "", "\xE0\xA8\xAA\xE0\xA9\xB0\xE0\xA8\x9C\xE0\xA8\xBE\xE0\xA8\xAC\xE0\xA9\x80"), "Punjabi");
    CHECK_EQ(GuessLanguage("", "", "", "", "", "\xD9\x85\xD8\xB1\xD8\xAD\xD8\xA8\xD8\xA7"), "Arabic");
    CHECK_EQ(GuessLanguage("", "", "", "", "", "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82"), "Russian");
    CHECK_EQ(GuessLanguage("", "", "", "", "", "\xE5\xA4\x9C\xE3\x81\xAB\xE9\xA7\x86\xE3\x81\x91\xE3\x82\x8B"), "Japanese");
    CHECK_EQ(GuessLanguage("", "", "", "", "", "\xE5\x8D\x83\xE4\xB8\x87\xE9\x87\x8C"), "Chinese");
    CHECK_EQ(GuessLanguage("", "", "", "", "", "\xEC\x82\xAC\xEB\x9E\x91\xED\x95\xB4"), "Korean");
    // word beats script
    CHECK_EQ(GuessLanguage("", "Telugu", "", "", "", "\xE0\xA4\xB9\xE0\xA4\xBF"), "Telugu");
    // (d) Latin letters and no hint
    CHECK_EQ(GuessLanguage("", "Pop", "Album", "Artist", "E:\\Music\\", "Butta Bomma"), "Other");
    CHECK_EQ(GuessLanguage("", "", "", "", "", ""), "Other");

    // ID3 frames: genre (TCON) and language (TLAN) are read next to title / artist / album
    {
        Str d = Tag(Frame("TIT2", "Butta Bomma") + Frame("TCON", "Tollywood") + Frame("TLAN", "tel") + Frame("TALB", "Ala"));
        Tags t;
        bool ok = ReadTagsV2((const unsigned char*)d.data(), d.size(), t);
        CHECK(ok);
        CHECK_EQ(t.title, "Butta Bomma");
        CHECK_EQ(t.genre, "Tollywood");
        CHECK_EQ(t.lang, "tel");
        CHECK_EQ(t.album, "Ala");
        CHECK_EQ(GuessLanguage(t.lang, t.genre, t.album, "", "", t.title), "Telugu");
    }
    TEST_DONE("lang");
}
