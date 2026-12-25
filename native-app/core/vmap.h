// vmap: the music video of a YouTube Music song, and where the same moment is in each.
// YouTube Music's /next answer gives a song with a video as playlistPanelVideoWrapperRenderer:
//   primaryRenderer.playlistPanelVideoRenderer        the track asked for (videoId, musicVideoType)
//   counterpart[0].counterpartRenderer.playlistPanelVideoRenderer   the other one (song <-> video)
//   counterpart[0].segmentMap.segment[]               {primaryVideoStartTimeMilliseconds,
//                                                      counterpartVideoStartTimeMilliseconds,
//                                                      durationMilliseconds}
// (a music video often starts with an intro, so the song's 0:30 can be the video's 0:42).
// musicVideoType: MUSIC_VIDEO_TYPE_ATV = the song (audio track), OMV = official video, UGC = an
// uploaded video. A track that is a video itself plays its own id from the same position.
// Portable C++98, no I/O.
#ifndef YT_VMAP_H
#define YT_VMAP_H
#include "ytstr.h"
#include "json.h"
#include "ytm.h"

namespace yt {

struct VideoSeg {
    long song, video, dur;      // start in the song, start in the video, length (ms)
    VideoSeg() : song(0), video(0), dur(0) {}
};

struct AvPair {
    Str videoId;                // "" = no video for this song
    bool same;                  // the track is the video itself (positions are the same)
    Vec<VideoSeg> segs;         // empty: the same position in both
    AvPair() : same(false) {}
};

// curId: the track playing. false only when the body is not JSON.
bool ParseAvPair(const Str& body, const Str& curId, AvPair& out);
// The song's video in a "videos" search (/next names no counterpart when signed out): the first
// result with the song's title and one of its artists in the byline. "" = none.
Str PickVideo(const Vec<Item>& found, const Str& title, const Str& artists);
bool IsVideoType(const Str& musicVideoType);       // OMV / UGC
long SongToVideoMs(const AvPair& p, long songMs);
long VideoToSongMs(const AvPair& p, long videoMs);

} // namespace yt
#endif
