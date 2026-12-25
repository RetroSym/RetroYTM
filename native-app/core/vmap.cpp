// vmap: see vmap.h
#include "vmap.h"
#include <stdlib.h>
#include <string.h>

namespace yt {

bool IsVideoType(const Str& t)
{
    return t.find("OMV") != Str::npos || t.find("UGC") != Str::npos;
}

static const Str& VidOf(const Json& r) { return r.get("videoId").str(); }

static Str TypeOf(const Json& r)
{
    return r.path("navigationEndpoint.watchEndpoint.watchEndpointMusicSupportedConfigs.watchEndpointMusicConfig.musicVideoType").str();
}

// a number that YouTube sends as a string ("12345") or a number
static long MsOf(const Json& j)
{
    if (j.isStr()) return atol(j.str().c_str());
    return (long)j.num();
}

static void SegsOf(const Json& map, bool swap, Vec<VideoSeg>& out)
{
    const Json& seg = map.get("segment");
    for (size_t i = 0; i < seg.size(); i++) {
        const Json& s = seg.at(i);
        VideoSeg v;
        long p = MsOf(s.get("primaryVideoStartTimeMilliseconds"));
        long c = MsOf(s.get("counterpartVideoStartTimeMilliseconds"));
        v.dur = MsOf(s.get("durationMilliseconds"));
        v.song = swap ? c : p;
        v.video = swap ? p : c;
        if (v.dur > 0) out.push_back(v);
    }
}

// returns 1 when this node settled it (found or not), 0 to look further
static int Visit(const Json& n, const Str& cur, AvPair& out, int depth)
{
    if (depth > 40) return 0;
    if (n.type() == Json::Obj) {
        const Json& w = n.get("playlistPanelVideoWrapperRenderer");
        if (w.type() == Json::Obj) {
            const Json& prim = w.path("primaryRenderer.playlistPanelVideoRenderer");
            const Json& cp = w.get("counterpart").at(0);
            const Json& other = cp.path("counterpartRenderer.playlistPanelVideoRenderer");
            if (VidOf(prim) == cur) {
                if (IsVideoType(TypeOf(prim))) { out.videoId = cur; out.same = true; return 1; }
                if (!VidOf(other).empty() && !IsVideoType(TypeOf(prim))) {
                    out.videoId = VidOf(other);
                    SegsOf(cp.get("segmentMap"), false, out.segs);
                    return 1;
                }
                return 1;
            }
            if (!VidOf(other).empty() && VidOf(other) == cur) {
                // the queue listed the video first and the song as its counterpart
                if (IsVideoType(TypeOf(other))) { out.videoId = cur; out.same = true; return 1; }
                if (!VidOf(prim).empty()) {
                    out.videoId = VidOf(prim);
                    SegsOf(cp.get("segmentMap"), true, out.segs);
                }
                return 1;
            }
            return 0;
        }
        const Json& r = n.get("playlistPanelVideoRenderer");
        if (r.type() == Json::Obj && VidOf(r) == cur) {
            if (IsVideoType(TypeOf(r))) { out.videoId = cur; out.same = true; }
            return 1;
        }
    }
    if (n.type() == Json::Obj || n.type() == Json::Arr)
        for (size_t i = 0; i < n.size(); i++)
            if (Visit(n.at(i), cur, out, depth + 1)) return 1;
    return 0;
}

bool ParseAvPair(const Str& body, const Str& curId, AvPair& out)
{
    out = AvPair();
    Json d;
    if (!Json::parse(body, d)) return false;
    Visit(d, curId, out, 0);
    return true;
}

// " word word " in lower case, punctuation out; cut: without "(from ...)" / "[...]" at the end
static Str Words(const Str& t, bool cut)
{
    Str r = " ";
    for (size_t i = 0; i < t.size(); i++) {
        char c = t[i];
        if (cut && (c == '(' || c == '[') && r.size() > 1) break;
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        bool word = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c & 0x80);
        if (c == '\'') continue;                        // don't = dont
        if (word) r += c;
        else if (r[r.size() - 1] != ' ') r += ' ';
    }
    if (r[r.size() - 1] != ' ') r += ' ';
    return r;
}

// one of the names in artists ("A, B & C", maybe followed by a bullet and the album) is in the byline
static bool ArtistIn(const Str& artists, const Str& byline)
{
    Str names = artists.substr(0, artists.find("\xE2\x80\xA2")), by = Words(byline, false), one;
    for (size_t i = 0; i <= names.size(); i++) {
        if (i < names.size() && names[i] != ',' && names[i] != '&') { one += names[i]; continue; }
        Str w = Words(one, false);
        if (w.size() > 2 && by.find(w) != Str::npos) return true;
        one = "";
    }
    return false;
}

Str PickVideo(const Vec<Item>& found, const Str& title, const Str& artists)
{
    for (int pass = 0; pass < 2; pass++) {              // the exact title first
        Str want = Words(title, pass == 1);
        if (want.size() < 3) continue;
        for (size_t i = 0; i < found.size(); i++) {
            const Item& it = found[i];
            if (it.id.empty() || !ArtistIn(artists, it.sub)) continue;
            Str have = Words(it.title, false);
            if (pass == 0 ? have == want : have.find(want) != Str::npos) return it.id;
        }
    }
    return "";
}

static long Map(const AvPair& p, long t, bool toVideo)
{
    if (p.same || p.segs.empty()) return t < 0 ? 0 : t;
    const VideoSeg* best = &p.segs[0];
    long bestDist = -1;
    for (size_t i = 0; i < p.segs.size(); i++) {
        const VideoSeg& s = p.segs[i];
        long from = toVideo ? s.song : s.video;
        if (t >= from && t < from + s.dur) { best = &s; break; }
        long dist = t < from ? from - t : t - (from + s.dur);
        if (bestDist < 0 || dist < bestDist) { bestDist = dist; best = &s; }
    }
    long from = toVideo ? best->song : best->video, to = toVideo ? best->video : best->song;
    long r = to + (t - from);
    return r < 0 ? 0 : r;
}

long SongToVideoMs(const AvPair& p, long songMs) { return Map(p, songMs, true); }
long VideoToSongMs(const AvPair& p, long videoMs) { return Map(p, videoMs, false); }

} // namespace yt
