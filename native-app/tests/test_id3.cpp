// Host test for core/id3.cpp. Mirrors pys60/tests/test_local.py (ID3 parts) and
// the localmusic helpers. Expected bytes/values were taken from pys60/localmusic.py
// under python3. Writes one scratch file in the current directory and removes it.
// Build: g++ -std=gnu++98 -Wall -Wextra -I core tests/test_id3.cpp core/id3.cpp
#include <cstdio>

#include "../core/id3.h"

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

static const char kScratch[] = "test_id3_tmp.bin";

static yt::Str U(unsigned int cp) {
    yt::Str s;
    if (cp < 0x80) {
        s += static_cast<char>(cp);
    } else if (cp < 0x800) {
        s += static_cast<char>(0xC0 | (cp >> 6));
        s += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        s += static_cast<char>(0xE0 | (cp >> 12));
        s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        s += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        s += static_cast<char>(0xF0 | (cp >> 18));
        s += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        s += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        s += static_cast<char>(0x80 | (cp & 0x3F));
    }
    return s;
}

static yt::Str Hex(const yt::Str& bytes) {
    static const char* d = "0123456789abcdef";
    yt::Str out;
    for (size_t i = 0; i < bytes.size(); i++) {
        unsigned char c = static_cast<unsigned char>(bytes[i]);
        out += d[c >> 4];
        out += d[c & 15];
    }
    return out;
}

static yt::Str B(unsigned int v) { return yt::Str(1, static_cast<char>(v)); }

// ID3v2 tag of the given major version around the frames.
static yt::Str Tag(int ver, const yt::Str& frames) {
    size_t n = frames.size();
    yt::Str out = "ID3" + B(ver) + B(0) + B(0);
    out += B((n >> 21) & 0x7F) + B((n >> 14) & 0x7F) + B((n >> 7) & 0x7F) + B(n & 0x7F);
    return out + frames;
}

static yt::Str Frame23(const yt::Str& id, const yt::Str& body) {
    size_t n = body.size();
    return id + B(n >> 24) + B((n >> 16) & 255) + B((n >> 8) & 255) + B(n & 255) + B(0) + B(0) + body;
}

static yt::Str Frame24(const yt::Str& id, const yt::Str& body) {
    size_t n = body.size();
    return id + B((n >> 21) & 0x7F) + B((n >> 14) & 0x7F) + B((n >> 7) & 0x7F) + B(n & 0x7F) +
           B(0) + B(0) + body;
}

static yt::Str Frame22(const yt::Str& id, const yt::Str& body) {
    size_t n = body.size();
    return id + B(n >> 16) + B((n >> 8) & 255) + B(n & 255) + body;
}

static bool WriteFile(const yt::Str& data) {
    std::FILE* f = std::fopen(kScratch, "wb");
    if (!f) return false;
    std::fwrite(data.data(), 1, data.size(), f);
    std::fclose(f);
    return true;
}

// Reads tags of a file built from bytes (cleans up after itself).
static yt::Tags ReadBytes(const yt::Str& data, bool* ok) {
    yt::Tags t;
    *ok = WriteFile(data) && yt::ReadTagsFile(kScratch, t);
    std::remove(kScratch);
    return t;
}

static yt::Str Audio() { return yt::Str(40, '\xFF') + yt::Str(1, '\xFB'); }

// UTF-16 with BOM (LE) of an ASCII string.
static yt::Str Utf16LeBom(const yt::Str& ascii) {
    yt::Str s = yt::Str(1, '\xFF') + yt::Str(1, '\xFE');
    for (size_t i = 0; i < ascii.size(); i++) {
        s += ascii[i];
        s += B(0);
    }
    return s;
}

static yt::Str Repeat(const yt::Str& s, int n) {
    yt::Str out;
    for (int i = 0; i < n; i++) out += s;
    return out;
}

int main() {
    using namespace yt;

    // ---- writer: byte-exact against localmusic.id3_header (python3 oracle)
    CHECK_STR(Hex(Id3v23Header("Journey", "Pradeep Kumar", "Jaanu")),
              "494433030000000000595449543200000011000001fffe4a006f00750072006e0065007900545045310000001d000001fffe500072006100640065006500700020004b0075006d006100720054414c420000000d000001fffe4a00610061006e007500");
    CHECK_STR(Hex(Id3v23Header(U(0x0C24) + U(0x0C46), "A" + U(0xE9), "")),
              "494433030000000000225449543200000007000001fffe240c460c5450453100000007000001fffe4100e900");
    CHECK_STR(Hex(Id3v23Header("x" + U(0x1F600), "", "")),
              "494433030000000000205449543200000009000001fffe78003dd800de5450453100000003000001fffe");

    // ---- reader: round trip of the writer (title/artist/album, Unicode)
    bool ok = false;
    Tags t = ReadBytes(Id3v23Header("Journey", "Pradeep Kumar", "Jaanu") + Audio(), &ok);
    CHECK(ok);
    CHECK_STR(t.title, "Journey");
    CHECK_STR(t.artist, "Pradeep Kumar");
    CHECK_STR(t.album, "Jaanu");

    t = ReadBytes(Id3v23Header(U(0x0C24) + U(0x0C46) + U(0x0C32), U(0xE9) + "x", "") + Audio(), &ok);
    CHECK_STR(t.title, U(0x0C24) + U(0x0C46) + U(0x0C32));
    CHECK_STR(t.artist, U(0xE9) + "x");
    CHECK_STR(t.album, "");

    // ---- ID3v2.3, UTF-16 with BOM, and the frame order does not matter
    yt::Str v23 = Tag(3, Frame23("TALB", B(1) + Utf16LeBom("Al")) +
                             Frame23("TPE1", B(1) + Utf16LeBom("Art")) +
                             Frame23("TIT2", B(1) + Utf16LeBom("Tit")));
    t = ReadBytes(v23 + Audio(), &ok);
    CHECK_STR(t.title, "Tit");
    CHECK_STR(t.artist, "Art");
    CHECK_STR(t.album, "Al");

    // ---- ID3v2.4: synchsafe frame sizes, UTF-8 encoding (3), first occurrence wins
    yt::Str v24 = Tag(4, Frame24("TIT2", B(3) + yt::Str("Hi\0x", 4)) +
                             Frame24("TIT2", B(3) + yt::Str("Second")) +
                             Frame24("TPE1", B(3) + U(0xE9) + "t"));
    t = ReadBytes(v24 + Audio(), &ok);
    CHECK_STR(t.title, "Hi x");  // NUL becomes a space, like the Python
    CHECK_STR(t.artist, U(0xE9) + "t");

    // ---- ID3v2.4 with UTF-16BE (enc 2) and ISO-8859-1 (enc 0) with trailing NULs
    yt::Str be = B(2) + yt::Str("\0A\0B", 4);
    yt::Str l1 = B(0) + yt::Str("Caf\xE9\0\0", 6);
    t = ReadBytes(Tag(4, Frame24("TIT2", be) + Frame24("TPE1", l1)) + Audio(), &ok);
    CHECK_STR(t.title, "AB");
    CHECK_STR(t.artist, "Caf" + U(0xE9));

    // ---- ID3v2.2: 3-char ids, 3-byte sizes (TT2 / TP1 / TAL)
    yt::Str v22 = Tag(2, Frame22("TT2", B(1) + Utf16LeBom("Old")) +
                             Frame22("TP1", B(0) + yt::Str("Band")) +
                             Frame22("TAL", B(0) + yt::Str("Disc")));
    t = ReadBytes(v22 + Audio(), &ok);
    CHECK_STR(t.title, "Old");
    CHECK_STR(t.artist, "Band");
    CHECK_STR(t.album, "Disc");

    // ---- ID3v1 at the end of the file (no ID3v2)
    yt::Str v1(128, '\0');
    memcpy(&v1[0], "TAG", strlen("TAG"));
    memcpy(&v1[3], "Night", strlen("Night"));
    memcpy(&v1[33], "Band", strlen("Band"));
    memcpy(&v1[63], "Alb", strlen("Alb"));
    t = ReadBytes(Audio() + Audio() + v1, &ok);
    CHECK(ok);
    CHECK_STR(t.title, "Night");
    CHECK_STR(t.artist, "Band");
    CHECK_STR(t.album, "Alb");

    // ---- no tags at all, missing file, short file
    t = ReadBytes(Audio(), &ok);
    CHECK(!ok);
    CHECK_STR(t.title, "");
    CHECK(!ReadTagsFile("no_such_file_for_id3_test.mp3", t));

    // ---- name_parts (python3 oracle values)
    yt::Str a, ti;
    NameParts("Daft Punk - Get Lucky.m4a", a, ti);
    CHECK_STR(a, "Daft Punk");
    CHECK_STR(ti, "Get Lucky");
    NameParts("03 - Plain.mp3", a, ti);
    CHECK_STR(a, "");
    CHECK_STR(ti, "Plain");
    NameParts("03. Title.mp3", a, ti);
    CHECK_STR(ti, "Title");
    NameParts("Under_score.mp3", a, ti);
    CHECK_STR(ti, "Under score");
    NameParts("NoDash.mp3", a, ti);
    CHECK_STR(a, "");
    CHECK_STR(ti, "NoDash");
    NameParts(".hidden", a, ti);
    CHECK_STR(ti, ".hidden");
    NameParts("a - b - c.mp3", a, ti);
    CHECK_STR(a, "a");
    CHECK_STR(ti, "b - c");
    NameParts(" - x.mp3", a, ti);
    CHECK_STR(ti, "- x");
    NameParts("12-Name.mp3", a, ti);
    CHECK_STR(ti, "Name");
    NameParts("1234 - Four.mp3", a, ti);
    CHECK_STR(a, "1234");
    CHECK_STR(ti, "Four");
    NameParts("x - .mp3", a, ti);
    CHECK_STR(a, "");
    CHECK_STR(ti, "x -");

    // ---- safe_name
    CHECK_STR(SafeName("Song: One?"), "Song One");
    CHECK_STR(SafeName("  ..x.. "), "x");
    CHECK_STR(SafeName("a  \t b\\c/d"), "a b c d");
    CHECK_STR(SafeName(yt::Str(70, 'a')), yt::Str(60, 'a'));
    CHECK_STR(SafeName(U(0x0C24) + U(0x0C24)), U(0x0C24) + U(0x0C24));
    // 61 Telugu characters (3 bytes each) -> first 60 characters, not 60 bytes
    CHECK_STR(SafeName(Repeat(U(0x0C24), 61)), Repeat(U(0x0C24), 60));

    // ---- song_filename
    CHECK_STR(SongFilename("Song: One?", "Some Band", "loc:1"), "Some Band - Song One.aac");
    CHECK_STR(SongFilename("Only", "", "loc:1"), "Only.aac");
    CHECK_STR(SongFilename("", "X", "loc:1"), "loc:1.aac");
    CHECK_STR(SongFilename("", "X", ""), "song.aac");

    // ---- make_id (python3 oracle values), IsLocalId
    CHECK_STR(MakeId("/Music/a.mp3"), "loc:4c6cd5c5");
    CHECK_STR(MakeId("C:\\Music\\Ab.MP3"), "loc:349db69e");
    CHECK_STR(MakeId(""), "loc:00001505");
    CHECK(IsLocalId("loc:0000abcd"));
    CHECK(!IsLocalId("abc"));
    CHECK(!IsLocalId("loc"));

    std::printf("test_id3: %d checks, %d failed\n", g_run, g_fail);
    return g_fail ? 1 : 0;
}
