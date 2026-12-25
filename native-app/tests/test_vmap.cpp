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

static void Add(yt::Vec<yt::Item>& v, const char* id, const char* title, const char* sub)
{
    yt::Item it;
    it.id = id; it.title = title; it.sub = sub;
    v.push_back(it);
}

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
    // the search instead (titles and bylines as YouTube Music sent them, 2026-12-25)
    yt::Vec<yt::Item> v;
    Add(v, "KARAOKE", "Gehra Hua - Karaoke With Lyrics - Dhurandhar - Arijit Singh", "Tarun Thakkar \xE2\x80\xA2 38K views");
    Add(v, "GX9x62kFsVU", "Gehra Hua", "Arijit Singh, Armaan Khan, Shashwat Sachdev & Irshad Kamil \xE2\x80\xA2 421M views");
    Add(v, "rOUuGvJkBrQ", "Tum Ho Toh (Movie: Saiyaara)", "Vishal Mishra, Hansika Pareek & Raj Shekhar \xE2\x80\xA2 173M views");
    Add(v, "Af_cwXEkoVQ", "sparks by coldplay", "Lauryn Kovacs \xE2\x80\xA2 1.5M views");
    CHECK_EQ(yt::PickVideo(v, "Gehra Hua", "Arijit Singh"), "GX9x62kFsVU");
    CHECK_EQ(yt::PickVideo(v, "Gehra Hua (From \"Dhurandhar\")", "Shashwat Sachdev & Arijit Singh"), "GX9x62kFsVU");
    CHECK_EQ(yt::PickVideo(v, "Tum Ho Toh (Movie: Saiyaara)", "Vishal Mishra \xE2\x80\xA2 Saiyaara"), "rOUuGvJkBrQ");
    CHECK_EQ(yt::PickVideo(v, "Sparks", "Coldplay"), "");       // somebody's cover: not the song's video
    CHECK_EQ(yt::PickVideo(v, "Gehra Hua", ""), "");
    CHECK_EQ(yt::PickVideo(v, "", "Arijit Singh"), "");
    TEST_DONE("vmap");
}
