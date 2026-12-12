// Host test for core/translit.cpp. Same cases as pys60/tests/test_local.py TestTranslit.
// Build: g++ -std=gnu++98 -Wall -Wextra -I core tests/test_translit.cpp core/translit.cpp
#include <cstdio>

#include "../core/translit.h"

static int g_run = 0;
static int g_fail = 0;

#define CHECK_STR(got, want)                                                              \
    do {                                                                                  \
        ++g_run;                                                                          \
        yt::Str g_ = (got);                                                           \
        yt::Str w_ = (want);                                                          \
        if (g_ != w_) {                                                                   \
            ++g_fail;                                                                     \
            std::fprintf(stderr, "FAIL %s:%d %s\n  got  [%s]\n  want [%s]\n", __FILE__,   \
                         __LINE__, #got, g_.c_str(), w_.c_str());                         \
        }                                                                                 \
    } while (0)

#define CHECK(c)                                                                          \
    do {                                                                                  \
        ++g_run;                                                                          \
        if (!(c)) {                                                                       \
            ++g_fail;                                                                     \
            std::fprintf(stderr, "FAIL %s:%d %s\n", __FILE__, __LINE__, #c);              \
        }                                                                                 \
    } while (0)

// One code point as UTF-8.
static yt::Str U(unsigned int cp) {
    yt::Str s;
    if (cp < 0x80) {
        s += static_cast<char>(cp);
    } else if (cp < 0x800) {
        s += static_cast<char>(0xC0 | (cp >> 6));
        s += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        s += static_cast<char>(0xE0 | (cp >> 12));
        s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        s += static_cast<char>(0x80 | (cp & 0x3F));
    }
    return s;
}

int main() {
    using yt::Romanize;

    // pys60 TestTranslit.test_scripts
    CHECK_STR(Romanize(U(0x0C24) + U(0x0C46) + U(0x0C32) + U(0x0C41) + U(0x0C17) + U(0x0C41)),
              "telugu");
    CHECK_STR(Romanize(U(0x0BA4) + U(0x0BAE) + U(0x0BBF) + U(0x0BB4) + U(0x0BCD)), "tamizh");
    CHECK_STR(Romanize("Song " + U(0x0C28) + U(0x0C3E) + " (feat.)"), "Song naa (feat.)");
    yt::Str hindi = U(0x0939) + U(0x093F) + U(0x0928) + U(0x094D) + U(0x0926) + U(0x0940);
    CHECK_STR(Romanize(hindi), hindi);  // the phone draws Hindi itself
    CHECK_STR(Romanize("plain text"), "plain text");
    CHECK_STR(Romanize(""), "");

    // more scripts (block bases): Kannada, Malayalam, Bengali, Gujarati, Gurmukhi, Oriya
    CHECK_STR(Romanize(U(0x0C95) + U(0x0CA8) + U(0x0CA1)), "kanada");        // ಕನಡ
    // expected values from pys60/translit.py run under python3 (the oracle)
    CHECK_STR(Romanize(U(0x0D2E) + U(0x0D32) + U(0x0D2F) + U(0x0D3E) + U(0x0D33) + U(0x0D02)),
              "malayaalam");
    CHECK_STR(Romanize(U(0x0996) + U(0x09BE) + U(0x0982) + U(0x09B2) + U(0x09BE)), "khaamlaa");
    CHECK_STR(Romanize(U(0x0AB8) + U(0x0ACD) + U(0x0AB0) + U(0x0AC0)), "sree");
    CHECK_STR(Romanize(U(0x0A17) + U(0x0A41) + U(0x0A30)), "gura");
    CHECK_STR(Romanize(U(0x0B15) + U(0x0B4D) + U(0x0B37) + U(0x0B3E)), "kshaa");
    CHECK_STR(Romanize("x" + U(0x0C15) + "y"), "xkay");

    // digits in an Indic block become ASCII digits; virama drops the vowel
    CHECK_STR(Romanize(U(0x0C66) + U(0x0C67) + U(0x0C68)), "012");           // ౦౧౨
    CHECK_STR(Romanize(U(0x0C15) + U(0x0C4D)), "k");                         // consonant + virama
    CHECK_STR(Romanize(U(0x0C15)), "ka");                                    // implicit a at end

    // Sinhala (0x0D80..0x0DFF) has no block here: passed through, but it still
    // triggers the scan, so the surrounding Latin is written unchanged.
    CHECK_STR(Romanize("a" + U(0x0D85) + "b"), "a" + U(0x0D85) + "b");

    // no Indic code point: returned exactly as given (even invalid UTF-8)
    yt::Str bad = "x\xff y";
    CHECK_STR(Romanize(bad), bad);

    std::printf("test_translit: %d checks, %d failed\n", g_run, g_fail);
    return g_fail ? 1 : 0;
}
