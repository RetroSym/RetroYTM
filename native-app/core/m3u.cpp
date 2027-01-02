#include "m3u.h"

namespace yt {

static bool ValidUtf8(const Str& s)
{
    size_t i = 0, n = s.size();
    while (i < n) {
        unsigned char c = (unsigned char)s[i];
        int more = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        if (more < 0 || (more > 0 && c < 0xC2 && more == 1)) return false;
        if (i + more >= n + (more ? 0 : 1) && more) return false;
        for (int k = 1; k <= more; k++) if (i + k >= n || ((unsigned char)s[i + k] & 0xC0) != 0x80) return false;
        i += 1 + more;
    }
    return true;
}

static Str Latin1ToUtf8(const Str& s)
{
    Str r;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char)s[i];
        if (c < 0x80) r += (char)c;
        else { r += (char)(0xC0 | (c >> 6)); r += (char)(0x80 | (c & 0x3F)); }
    }
    return r;
}

static int Hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static Str Unescape(const Str& s)      // %20 in file:// URLs
{
    Str r;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size() && Hex(s[i + 1]) >= 0 && Hex(s[i + 2]) >= 0) {
            r += (char)(Hex(s[i + 1]) * 16 + Hex(s[i + 2]));
            i += 2;
        } else r += s[i];
    }
    return r;
}

static Str Trim(const Str& s)
{
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) b--;
    return s.substr(a, b - a);
}

static bool StartsNoCase(const Str& s, const char* p)
{
    for (size_t i = 0; p[i]; i++) {
        if (i >= s.size()) return false;
        char a = s[i], b = p[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
        if (a != b) return false;
    }
    return true;
}

Str CleanPath(const Str& aPath)
{
    // split on backslashes, drop "." and empty parts, ".." takes one back (never past the drive)
    Vec<Str> parts;
    Str cur;
    for (size_t i = 0; i <= aPath.size(); i++) {
        if (i == aPath.size() || aPath[i] == '\\') {
            if (cur == "..") { if (parts.size() > 1) parts.pop_back(); }
            else if (cur != "." && !(cur.empty() && !parts.empty())) parts.push_back(cur);
            cur = "";
        } else cur += aPath[i];
    }
    Str r;
    for (size_t i = 0; i < parts.size(); i++) {
        if (i) r += "\\";
        r += parts[i];
    }
    return r;
}

bool ParseM3u(const Str& aText, const Str& aDir, M3uList& aOut)
{
    aOut.title = "";
    aOut.paths.clear();
    Str t = aText;
    if (t.size() >= 3 && (unsigned char)t[0] == 0xEF && (unsigned char)t[1] == 0xBB && (unsigned char)t[2] == 0xBF) t = t.substr(3);
    if (!ValidUtf8(t)) t = Latin1ToUtf8(t);
    Str drive = aDir.size() >= 2 && aDir[1] == ':' ? aDir.substr(0, 2) : Str("E:");
    size_t pos = 0;
    while (pos < t.size()) {
        size_t nl = t.find('\n', pos);
        Str line = Trim(t.substr(pos, nl == Str::npos ? Str::npos : nl - pos));
        pos = nl == Str::npos ? t.size() : nl + 1;
        if (line.empty()) continue;
        if (line[0] == '#') {
            if (StartsNoCase(line, "#PLAYLIST:")) aOut.title = Trim(line.substr(10));
            continue;
        }
        Str p = line;
        if (StartsNoCase(p, "file:///")) p = Unescape(p.substr(8));
        else if (StartsNoCase(p, "file://")) p = Unescape(p.substr(7));
        else if (p.find("://") != Str::npos) continue;               // a stream: not a file here
        for (size_t i = 0; i < p.size(); i++) if (p[i] == '/') p[i] = '\\';
        if (p.size() >= 2 && p[1] == ':') { /* with its drive */ }
        else if (p[0] == '\\') p = drive + p;
        else p = aDir + p;
        p = CleanPath(p);
        if (p.size() > 3) aOut.paths.push_back(p);
    }
    return !aOut.paths.empty();
}

}
