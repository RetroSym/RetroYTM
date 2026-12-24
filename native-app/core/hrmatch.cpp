// hrmatch.cpp: see hrmatch.h.
#include "hrmatch.h"
#include <stdlib.h>

namespace yt {
namespace hr {

static bool IsAlnum(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c >= 0x80;
}

Str NormText(const Str& s)
{
    Str o;
    o.reserve(s.size());
    bool space = true;   // drop leading spaces
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\'' ) continue;                       // don't -> dont
        if (c == 0xE2 && i + 2 < s.size() && (unsigned char)s[i + 1] == 0x80 &&
            ((unsigned char)s[i + 2] == 0x99 || (unsigned char)s[i + 2] == 0x98)) { i += 2; continue; }   // curly '
        if (c == '&') {
            if (!space) o += ' ';
            o += "and ";
            space = true;
            continue;
        }
        if (IsAlnum(c)) {
            if (c >= 'A' && c <= 'Z') c = (unsigned char)(c - 'A' + 'a');
            o += (char)c;
            space = false;
        } else if (!space) {
            o += ' ';
            space = true;
        }
    }
    while (!o.empty() && o[o.size() - 1] == ' ') o.erase(o.size() - 1);
    return o;
}

// " word " search on normalised text padded with spaces.
static bool HasWord(const Str& aPadded, const char* aWord)
{
    Str w(" ");
    w += aWord;
    w += " ";
    return aPadded.find(w) != Str::npos;
}

static unsigned FlagsOfDeco(const Str& aDeco)
{
    Str d(" ");
    d += NormText(aDeco);
    d += " ";
    unsigned f = 0;
    if (HasWord(d, "live") || HasWord(d, "unplugged") || HasWord(d, "in concert") || HasWord(d, "concert"))
        f |= VLive;
    if (HasWord(d, "remix") || HasWord(d, "rmx") || HasWord(d, "bootleg") || HasWord(d, "vip mix") ||
        HasWord(d, "club mix") || HasWord(d, "dub mix") || (HasWord(d, "mix") && !HasWord(d, "original mix")))
        f |= VRemix;
    if (HasWord(d, "acoustic")) f |= VAcoustic;
    if (HasWord(d, "instrumental")) f |= VInstrumental;
    if (HasWord(d, "karaoke") || HasWord(d, "backing track")) f |= VKaraoke;
    if (HasWord(d, "cover") || HasWord(d, "tribute")) f |= VCover;
    if (HasWord(d, "sped up") || HasWord(d, "speed up") || HasWord(d, "slowed") || HasWord(d, "reverb") ||
        HasWord(d, "nightcore") || HasWord(d, "8d")) f |= VSpeed;
    if (HasWord(d, "demo")) f |= VDemo;
    if (HasWord(d, "edit") || HasWord(d, "extended") || HasWord(d, "radio version")) f |= VEdit;
    if (HasWord(d, "remaster") || HasWord(d, "remastered")) f |= VRemaster;
    if (HasWord(d, "orchestral") || HasWord(d, "symphonic")) f |= VOrchestral;
    if (HasWord(d, "acapella") || HasWord(d, "a cappella") || HasWord(d, "acappella")) f |= VAcapella;
    return f;
}

void SplitArtists(const Str& aArtist, Vec<Str>& aOut)
{
    aOut.clear();
    Str a = aArtist;
    size_t t = a.find(" - Topic");
    if (t != Str::npos) a = a.substr(0, t);
    Str sep;   // "A, B; C / D" -> "A & B & C & D"
    for (size_t i = 0; i < a.size(); i++) {
        if (a[i] == ',' || a[i] == ';' || a[i] == '/') sep += " & ";
        else sep += a[i];
    }
    Str n(" ");
    n += NormText(sep);
    n += " ";
    // separators: , & and x feat ft featuring with vs
    static const char* kSep[] = { " and ", " feat ", " ft ", " featuring ", " with ", " vs ", " x " };
    Vec<Str> parts;
    parts.push_back(n);
    for (size_t k = 0; k < sizeof(kSep) / sizeof(kSep[0]); k++) {
        Vec<Str> next;
        for (size_t i = 0; i < parts.size(); i++) {
            Str p = parts[i];
            size_t at;
            while ((at = p.find(kSep[k])) != Str::npos) {
                next.push_back(p.substr(0, at) + " ");
                p = Str(" ") + p.substr(at + strlen(kSep[k]));
            }
            next.push_back(p);
        }
        parts = next;
    }
    for (size_t i = 0; i < parts.size(); i++) {
        Str p = NormText(parts[i]);
        if (!p.empty()) aOut.push_back(p);
    }
    // "A, B" was turned into "a b" by NormText: keep the full name too, so "Simon & Garfunkel"
    // still matches "Simon and Garfunkel" as a whole.
    Str whole = NormText(a);
    if (!whole.empty()) aOut.push_back(whole);
}

// Splits a title into its core and its decorations (bracket contents, dash suffix, feat. part).
static void SplitTitle(const Str& aTitle, const Str& aArtist, Str& aCore, Str& aDeco)
{
    Str t = aTitle;
    aDeco.clear();
    // "Artist - Title" (video titles)
    size_t dash = t.find(" - ");
    if (dash != Str::npos && !aArtist.empty()) {
        Str left = NormText(t.substr(0, dash));
        Vec<Str> arts;
        SplitArtists(aArtist, arts);
        for (size_t i = 0; i < arts.size(); i++)
            if (left == arts[i]) { t = t.substr(dash + 3); break; }
    }
    // brackets
    Str out;
    int depth = 0;
    for (size_t i = 0; i < t.size(); i++) {
        char c = t[i];
        if (c == '(' || c == '[' || c == '{') { depth++; aDeco += ' '; continue; }
        if ((c == ')' || c == ']' || c == '}') && depth > 0) { depth--; aDeco += ' '; continue; }
        if (depth > 0) aDeco += c; else out += c;
    }
    // " - Remastered 2011", " - Live at ..."
    dash = out.find(" - ");
    if (dash != Str::npos) {
        Str suffix = out.substr(dash + 3);
        Str ns(" ");
        ns += NormText(suffix);
        ns += " ";
        static const char* kDecoWords[] = { "remaster", "remastered", "live", "version", "edit", "mix", "remix",
            "mono", "stereo", "from", "official", "acoustic", "instrumental", "demo", "single", "radio",
            "extended", "bonus", "deluxe", "lyrics", "audio", "video", "sped", "slowed", "unplugged", "karaoke" };
        bool deco = false;
        for (size_t k = 0; k < sizeof(kDecoWords) / sizeof(kDecoWords[0]); k++)
            if (HasWord(ns, kDecoWords[k])) { deco = true; break; }
        if (deco) { aDeco += ' '; aDeco += suffix; out = out.substr(0, dash); }
    }
    // feat. outside brackets
    Str padded(" ");
    padded += NormText(out);
    padded += " ";
    static const char* kFeat[] = { " feat ", " ft ", " featuring " };
    for (size_t k = 0; k < sizeof(kFeat) / sizeof(kFeat[0]); k++) {
        size_t at = padded.find(kFeat[k]);
        if (at != Str::npos) padded = padded.substr(0, at);
    }
    aCore = NormText(padded);
}

Str NormTitle(const Str& aTitle, const Str& aArtist)
{
    Str core, deco;
    SplitTitle(aTitle, aArtist, core, deco);
    if (core.empty()) core = NormText(aTitle);
    return core;
}

unsigned VersionFlags(const Str& aTitle)
{
    Str core, deco;
    SplitTitle(aTitle, Str(), core, deco);
    unsigned f = FlagsOfDeco(deco);
    Str c(" ");
    c += core;
    c += " ";
    if (HasWord(c, "nightcore") || HasWord(c, "sped up") || HasWord(c, "slowed and reverb")) f |= VSpeed;
    if (HasWord(c, "karaoke")) f |= VKaraoke;
    return f;
}

unsigned ParseIsoDurationMs(const Str& s)
{
    // PnDTnHnMn.nS (days rarely used)
    if (s.size() < 3 || s[0] != 'P') return 0;
    unsigned long ms = 0;
    bool inTime = false;
    size_t i = 1;
    while (i < s.size()) {
        if (s[i] == 'T') { inTime = true; i++; continue; }
        size_t j = i;
        double v = 0;
        double scale = 0;
        while (j < s.size() && ((s[j] >= '0' && s[j] <= '9') || s[j] == '.')) {
            if (s[j] == '.') scale = 0.1;
            else if (scale > 0) { v += (s[j] - '0') * scale; scale /= 10; }
            else v = v * 10 + (s[j] - '0');
            j++;
        }
        if (j == i || j >= s.size()) return 0;
        char u = s[j];
        if (u == 'D') ms += (unsigned long)(v * 86400000.0);
        else if (u == 'H' && inTime) ms += (unsigned long)(v * 3600000.0);
        else if (u == 'M' && inTime) ms += (unsigned long)(v * 60000.0);
        else if (u == 'S' && inTime) ms += (unsigned long)(v * 1000.0 + 0.5);
        else return 0;
        i = j + 1;
    }
    return (unsigned)ms;
}

unsigned ParseSecondsMs(const Str& s)
{
    // "245.6" or "4:05" or "1:02:03"
    double total = 0, cur = 0, scale = 0;
    bool any = false;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (c >= '0' && c <= '9') {
            any = true;
            if (scale > 0) { cur += (c - '0') * scale; scale /= 10; }
            else cur = cur * 10 + (c - '0');
        } else if (c == '.') {
            if (scale > 0) return 0;
            scale = 0.1;
        } else if (c == ':') {
            total = (total + cur) * 60;
            cur = 0;
            scale = 0;
        } else if (c == ' ') {
            continue;
        } else return 0;
    }
    if (!any) return 0;
    return (unsigned)((total + cur) * 1000.0 + 0.5);
}

Str NormIsrc(const Str& s)
{
    Str o;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) o += c;
        else if (c != '-' && c != ' ') return Str();
    }
    if (o.size() != 12) return Str();
    // CC (letters) + registrant (alnum) + year (digits) + designation (digits)
    for (int i = 0; i < 2; i++) if (!(o[i] >= 'A' && o[i] <= 'Z')) return Str();
    for (int i = 5; i < 12; i++) if (!(o[i] >= '0' && o[i] <= '9')) return Str();
    return o;
}

static bool ArtistsMatch(const Str& aA, const Str& aB)
{
    Vec<Str> a, b;
    SplitArtists(aA, a);
    SplitArtists(aB, b);
    for (size_t i = 0; i < a.size(); i++)
        for (size_t j = 0; j < b.size(); j++) {
            if (a[i] == b[j]) return true;
            const Str& s = a[i].size() < b[j].size() ? a[i] : b[j];
            const Str& l = a[i].size() < b[j].size() ? b[j] : a[i];
            if (s.size() >= 4) {
                Str ps(" "), pl(" ");
                ps += s; ps += " ";
                pl += l; pl += " ";
                if (pl.find(ps) != Str::npos) return true;   // "beatles" in "the beatles"
            }
        }
    return false;
}

static void Words(const Str& aNorm, Vec<Str>& aOut)
{
    aOut.clear();
    size_t i = 0;
    while (i < aNorm.size()) {
        size_t j = aNorm.find(' ', i);
        if (j == Str::npos) j = aNorm.size();
        if (j > i) aOut.push_back(aNorm.substr(i, j - i));
        i = j + 1;
    }
}

static int TitlePoints(const Str& a, const Str& b)
{
    if (a.empty() || b.empty()) return -1;
    if (a == b) return 40;
    const Str& s = a.size() < b.size() ? a : b;
    const Str& l = a.size() < b.size() ? b : a;
    if (s.size() >= 4) {
        Str ps(" "), pl(" ");
        ps += s; ps += " ";
        pl += l; pl += " ";
        if (pl.find(ps) != Str::npos) return 25;
    }
    Vec<Str> wa, wb;
    Words(a, wa);
    Words(b, wb);
    size_t common = 0;
    for (size_t i = 0; i < wa.size(); i++)
        for (size_t j = 0; j < wb.size(); j++)
            if (wa[i] == wb[j]) { common++; break; }
    size_t most = wa.size() > wb.size() ? wa.size() : wb.size();
    if (most && common * 4 >= most * 3) return 15;
    return -1;
}

static const unsigned kStrictFlags = VLive | VRemix | VAcoustic | VInstrumental | VKaraoke | VCover | VSpeed |
                                     VDemo | VEdit | VOrchestral | VAcapella;

int Score(const TrackRef& aRef, const Candidate& aCand, Str* aWhy)
{
    Str why;
    int score = 0;
    unsigned fr = VersionFlags(aRef.title), fc = VersionFlags(aCand.title);
    if ((fr & kStrictFlags) != (fc & kStrictFlags)) {
        if (aWhy) *aWhy = "different version";
        return -1;
    }
    Str ir = NormIsrc(aRef.isrc), ic = NormIsrc(aCand.isrc);
    bool durKnown = aRef.durMs > 0 && aCand.durMs > 0;
    unsigned dd = 0;
    if (durKnown) dd = aRef.durMs > aCand.durMs ? aRef.durMs - aCand.durMs : aCand.durMs - aRef.durMs;
    bool isrcEqual = !ir.empty() && ir == ic;
    for (size_t i = 0; !isrcEqual && !ic.empty() && i < aRef.altIsrcs.size(); i++)
        if (NormIsrc(aRef.altIsrcs[i]) == ic) isrcEqual = true;
    if (isrcEqual) {
        if (durKnown && dd > 10000) {
            if (aWhy) *aWhy = "same ISRC but the length differs";
            return -1;
        }
        if (aWhy) *aWhy = "ISRC";
        return 100;
    }
    if (durKnown && dd > 10000) {
        if (aWhy) *aWhy = "length differs";
        return -1;
    }
    int tp = TitlePoints(NormTitle(aRef.title, aRef.artist), NormTitle(aCand.title, aCand.artist));
    if (tp < 0) {
        if (aWhy) *aWhy = "title differs";
        return -1;
    }
    if (aRef.artist.empty() || aCand.artist.empty() || !ArtistsMatch(aRef.artist, aCand.artist)) {
        if (aWhy) *aWhy = "artist differs";
        return -1;
    }
    score += tp + 20;
    why = tp == 40 ? "title" : "title (close)";
    why += " + artist";
    if (durKnown) {
        if (dd <= 2000) { score += 30; why += " + length"; }
        else if (dd <= 5000) { score += 20; why += " + length (5 s)"; }
        else { score += 5; why += " + length (10 s)"; }
    } else {
        score += 10;
        why += " (length unknown)";
    }
    if (!aRef.album.empty() && !aCand.album.empty() &&
        NormTitle(aRef.album, aRef.artist) == NormTitle(aCand.album, aCand.artist)) {
        score += 10;
        why += " + album";
    }
    if ((fr & VRemaster) != (fc & VRemaster)) { score -= 5; why += " - remaster"; }
    if (!ir.empty() && !ic.empty()) { score -= 20; why += " - other ISRC"; }
    if (score > 99) score = 99;   // only an ISRC match is 100
    if (aWhy) *aWhy = why;
    return score;
}

static long BestFormatRank(const Candidate& c, int aTier)
{
    long best = -1;
    for (size_t i = 0; i < c.formats.size(); i++) {
        long r = FormatRank(c.formats[i], aTier);
        if (r > best) best = r;
    }
    return best;
}

size_t Rank(const TrackRef& aRef, Vec<Candidate>& aCands, int aTier)
{
    Vec<Candidate> keep;
    for (size_t i = 0; i < aCands.size(); i++) {
        Candidate c = aCands[i];
        c.score = Score(aRef, c, &c.why);
        if (c.score >= kMatchAccept) keep.push_back(c);
    }
    // insertion sort: score, then format rank, then streamable first
    for (size_t i = 1; i < keep.size(); i++) {
        Candidate x = keep[i];
        long xr = BestFormatRank(x, aTier);
        size_t j = i;
        while (j > 0) {
            const Candidate& p = keep[j - 1];
            long pr = BestFormatRank(p, aTier);
            bool better = x.score > p.score || (x.score == p.score && (x.canStream && !p.canStream)) ||
                          (x.score == p.score && x.canStream == p.canStream && xr > pr);
            if (!better) break;
            keep[j] = keep[j - 1];
            j--;
        }
        keep[j] = x;
    }
    aCands = keep;
    return aCands.size();
}

}  // namespace hr
}  // namespace yt
