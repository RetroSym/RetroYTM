// lrc: see lrc.h
#include "lrc.h"
#include <stdio.h>
#include <stdlib.h>

namespace yt {

static bool IsDigit(char c) { return c >= '0' && c <= '9'; }

static Str TrimLine(const Str& s)
{
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r')) b++;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r')) e--;
    return s.substr(b, e - b);
}

// "mm:ss", "mm:ss.x", "mm:ss.xx", "mm:ss.xxx", "mm:ss:xx" -> ms; false when not a time
static bool TimeTag(const Str& t, long& aMs)
{
    size_t i = 0, n = t.size();
    long m = 0; int md = 0;
    while (i < n && IsDigit(t[i])) { m = m * 10 + (t[i] - '0'); i++; md++; if (md > 4) return false; }
    if (!md || i >= n || t[i] != ':') return false;
    i++;
    long s = 0; int sd = 0;
    while (i < n && IsDigit(t[i])) { s = s * 10 + (t[i] - '0'); i++; sd++; if (sd > 2) return false; }
    if (!sd) return false;
    long frac = 0; int fd = 0;
    if (i < n && (t[i] == '.' || t[i] == ':')) {
        i++;
        while (i < n && IsDigit(t[i])) { if (fd < 3) { frac = frac * 10 + (t[i] - '0'); fd++; } i++; }
    }
    if (i != n) return false;
    while (fd < 3) { frac *= 10; fd++; }
    aMs = (m * 60 + s) * 1000 + frac;
    return true;
}

bool ParseLrc(const Str& aText, Lyrics& aOut)
{
    aOut = Lyrics();
    size_t start = 0;
    if (aText.size() >= 3 && (unsigned char)aText[0] == 0xEF && (unsigned char)aText[1] == 0xBB && (unsigned char)aText[2] == 0xBF)
        start = 3;
    long offset = 0;
    Vec<LyricLine> synced;
    Vec<LyricLine> plain;
    size_t pos = start;
    while (pos <= aText.size()) {
        size_t nl = aText.find('\n', pos);
        if (nl == Str::npos) nl = aText.size();
        Str line = TrimLine(aText.substr(pos, nl - pos));
        pos = nl + 1;
        if (line.empty()) { if (nl >= aText.size()) break; continue; }
        Vec<long> times;
        size_t i = 0;
        bool tagOnly = false;
        while (i < line.size() && line[i] == '[') {
            size_t rb = line.find(']', i);
            if (rb == Str::npos) break;
            Str tag = line.substr(i + 1, rb - i - 1);
            long ms = 0;
            if (TimeTag(tag, ms)) times.push_back(ms);
            else {
                size_t colon = tag.find(':');
                if (colon != Str::npos && colon > 0) {
                    Str key = tag.substr(0, colon);
                    if (key == "offset") offset = atol(tag.substr(colon + 1).c_str());
                    tagOnly = true;
                } else break;
            }
            i = rb + 1;
        }
        Str text = TrimLine(line.substr(i));
        if (!times.empty()) {
            for (size_t k = 0; k < times.size(); k++) {
                LyricLine l; l.ms = times[k]; l.text = text;
                synced.push_back(l);
            }
        } else if (!tagOnly || i < line.size()) {
            if (!text.empty()) { LyricLine l; l.ms = 0; l.text = text; plain.push_back(l); }
        }
        if (nl >= aText.size()) break;
    }
    if (!synced.empty()) {
        // stable insertion sort by time (files with several tags per line are out of order)
        for (size_t a = 1; a < synced.size(); a++) {
            LyricLine v = synced[a];
            size_t b = a;
            while (b > 0 && synced[b - 1].ms > v.ms) { synced[b] = synced[b - 1]; b--; }
            synced[b] = v;
        }
        for (size_t a = 0; a < synced.size(); a++) {
            long ms = synced[a].ms - offset;          // LRC offset: positive = lyrics earlier
            synced[a].ms = ms < 0 ? 0 : ms;
        }
        aOut.synced = true;
        aOut.lines = synced;
        return true;
    }
    if (!plain.empty()) { aOut.lines = plain; return true; }
    return false;
}

Str FormatLrc(const Lyrics& aLy)
{
    Str out;
    char buf[24];
    for (size_t i = 0; i < aLy.lines.size(); i++) {
        if (aLy.synced) {
            long ms = aLy.lines[i].ms < 0 ? 0 : aLy.lines[i].ms;
            sprintf(buf, "[%02ld:%02ld.%02ld]", ms / 60000, (ms / 1000) % 60, (ms % 1000) / 10);
            out += buf;
        }
        out += aLy.lines[i].text;
        out += "\n";
    }
    return out;
}

}
