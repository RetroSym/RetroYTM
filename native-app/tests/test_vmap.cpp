// test_vmap: the song <-> music video pair from a /next answer, and the position mapping.
// The answers are hand-made in the shape YouTube Music sends (no live capture in this repo).
#include "check.h"
#include "../core/vmap.h"

static const char* KWrap =
    "{\"contents\":{\"singleColumnMusicWatchNextResultsRenderer\":{\"tabbedRenderer\":{\"watchNextTabbedResultsRenderer\":"
    "{\"tabs\":[{\"tabRenderer\":{\"content\":{\"musicQueueRenderer\":{\"content\":{\"playlistPanelRenderer\":{\"contents\":["
    "{\"playlistPanelVideoWrapperRenderer\":{\"primaryRenderer\":{\"playlistPanelVideoRenderer\":{\"videoId\":\"SONG1\","
    "\"navigationEndpoint\":{\"watchEndpoint\":{\"videoId\":\"SONG1\",\"watchEndpointMusicSupportedConfigs\":{\"watchEndpointMusicConfig\":"
    "{\"musicVideoType\":\"MUSIC_VIDEO_TYPE_ATV\"}}}}}},"
    "\"counterpart\":[{\"counterpartRenderer\":{\"playlistPanelVideoRenderer\":{\"videoId\":\"VIDEO1\","
    "\"navigationEndpoint\":{\"watchEndpoint\":{\"videoId\":\"VIDEO1\",\"watchEndpointMusicSupportedConfigs\":{\"watchEndpointMusicConfig\":"
    "{\"musicVideoType\":\"MUSIC_VIDEO_TYPE_OMV\"}}}}}},"
    "\"segmentMap\":{\"segment\":[{\"primaryVideoStartTimeMilliseconds\":\"0\",\"counterpartVideoStartTimeMilliseconds\":\"12000\","
    "\"durationMilliseconds\":\"60000\"},{\"primaryVideoStartTimeMilliseconds\":\"60000\",\"counterpartVideoStartTimeMilliseconds\":\"80000\","
    "\"durationMilliseconds\":\"120000\"}]}}]}},"
    "{\"playlistPanelVideoRenderer\":{\"videoId\":\"SONG2\",\"navigationEndpoint\":{\"watchEndpoint\":{\"videoId\":\"SONG2\","
    "\"watchEndpointMusicSupportedConfigs\":{\"watchEndpointMusicConfig\":{\"musicVideoType\":\"MUSIC_VIDEO_TYPE_ATV\"}}}}}},"
    "{\"playlistPanelVideoRenderer\":{\"videoId\":\"UGC3\",\"navigationEndpoint\":{\"watchEndpoint\":{\"videoId\":\"UGC3\","
    "\"watchEndpointMusicSupportedConfigs\":{\"watchEndpointMusicConfig\":{\"musicVideoType\":\"MUSIC_VIDEO_TYPE_UGC\"}}}}}}"
    "]}}}}}}]}}}}}";

int main()
{
    yt::AvPair p;
    CHECK(yt::ParseAvPair(KWrap, "SONG1", p));
    CHECK_EQ(p.videoId, "VIDEO1");
    CHECK(!p.same && p.segs.size() == 2);
    CHECK(yt::SongToVideoMs(p, 0) == 12000);
    CHECK(yt::SongToVideoMs(p, 30000) == 42000);
    CHECK(yt::SongToVideoMs(p, 70000) == 90000);
    CHECK(yt::VideoToSongMs(p, 42000) == 30000);
    CHECK(yt::VideoToSongMs(p, 5000) == 0);            // the video's intro: the song's start
    CHECK(yt::VideoToSongMs(p, 90000) == 70000);
    CHECK(yt::SongToVideoMs(p, 200000) == 220000);     // after the last segment: carries on
    // the song with no video
    CHECK(yt::ParseAvPair(KWrap, "SONG2", p));
    CHECK(p.videoId.empty());
    // a track that is a video itself
    CHECK(yt::ParseAvPair(KWrap, "UGC3", p));
    CHECK_EQ(p.videoId, "UGC3");
    CHECK(p.same && yt::SongToVideoMs(p, 1234) == 1234);
    // the queue listed the video first: playing the video id itself
    CHECK(yt::ParseAvPair(KWrap, "VIDEO1", p));
    CHECK_EQ(p.videoId, "VIDEO1");
    CHECK(p.same);
    // not in the answer
    CHECK(yt::ParseAvPair(KWrap, "NOPE", p));
    CHECK(p.videoId.empty());
    CHECK(!yt::ParseAvPair("not json", "SONG1", p));
    // no segment map: the same position
    yt::AvPair q;
    q.videoId = "X";
    CHECK(yt::SongToVideoMs(q, 5000) == 5000 && yt::VideoToSongMs(q, 5000) == 5000);
    TEST_DONE("vmap");
}
