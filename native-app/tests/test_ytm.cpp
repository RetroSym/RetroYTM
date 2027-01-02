#include "../core/ytm.h"
#include "check.h"
#include <string.h>
#include <stdlib.h>
using namespace yt;

static bool Has(const Str& s, const char* p) { return s.find(p) != Str::npos; }
static Json J(const Str& s) { Json j; CHECK(Json::parse(s, j)); return j; }
#define SEP " \xE2\x80\xA2 "

int main() {
    // --- search parse (test_search_parse)
    Str doc =
        "{\"contents\":{\"tabbedSearchResultsRenderer\":{\"tabs\":[{\"tabRenderer\":{\"content\":{"
        "\"sectionListRenderer\":{\"contents\":[{\"musicShelfRenderer\":{\"contents\":[{"
        "\"musicResponsiveListItemRenderer\":{\"flexColumns\":["
        "{\"musicResponsiveListItemFlexColumnRenderer\":{\"text\":{\"runs\":[{\"text\":\"Song A\","
        "\"navigationEndpoint\":{\"watchEndpoint\":{\"videoId\":\"vid1\"}}}]}}},"
        "{\"musicResponsiveListItemFlexColumnRenderer\":{\"text\":{\"runs\":[{\"text\":\"Daft\","
        "\"navigationEndpoint\":{\"browseEndpoint\":{\"browseId\":\"UCx\","
        "\"browseEndpointContextSupportedConfigs\":{\"browseEndpointContextMusicConfig\":{"
        "\"pageType\":\"MUSIC_PAGE_TYPE_ARTIST\"}}}}},{\"text\":\"" SEP "\"},{\"text\":\"Album\"},"
        "{\"text\":\"" SEP "\"},{\"text\":\"3:45\"}]}}}],"
        "\"playlistItemData\":{\"videoId\":\"vid1\"},"
        "\"thumbnail\":{\"musicThumbnailRenderer\":{\"thumbnail\":{\"thumbnails\":["
        "{\"url\":\"https://lh3.googleusercontent.com/abc=w60-h60-l90-rj\",\"width\":60}]}}}}}],"
        "\"continuations\":[{\"nextContinuationData\":{\"continuation\":\"TOKEN\"}}]}}]}}}}]}}}";
    Vec<Item> items; Str cont;
    CHECK(ParseSearch(doc, items, cont));
    CHECK_EQ(cont, "TOKEN");
    CHECK(items.size() == 1);
    if (items.size() == 1) {
        const Item& it = items[0];
        CHECK(it.kind == KSong);
        CHECK_EQ(it.id, "vid1"); CHECK_EQ(it.title, "Song A"); CHECK_EQ(it.artist, "Daft"); CHECK_EQ(it.dur, "3:45");
        CHECK_EQ(it.sub, "Daft" SEP "Album");
        CHECK_EQ(it.album, "Album");
        CHECK_EQ(it.thumb, "https://lh3.googleusercontent.com/abc=w120-h120-l90-rj");
        CHECK(it.durSecs == 225);
    }
    CHECK(!ParseSearch("not json", items, cont));

    // --- playlist continuation pages (both answer forms) + multi-id playlist add
    {
        Str rli = "{\"musicResponsiveListItemRenderer\":{\"flexColumns\":["
            "{\"musicResponsiveListItemFlexColumnRenderer\":{\"text\":{\"runs\":[{\"text\":\"S2\","
            "\"navigationEndpoint\":{\"watchEndpoint\":{\"videoId\":\"v2\"}}}]}}}],"
            "\"playlistItemData\":{\"videoId\":\"v2\"}}}";
        Str ci = "{\"continuationItemRenderer\":{\"continuationEndpoint\":{\"continuationCommand\":{\"token\":\"NEWTOK\"}}}}";
        Vec<Item> mi; Str mc; bool nw = true;
        CHECK(ParseBrowseMore("{\"continuationContents\":{\"musicPlaylistShelfContinuation\":{\"contents\":[" + rli +
                              "],\"continuations\":[{\"nextContinuationData\":{\"continuation\":\"OLDTOK\"}}]}}}", mi, mc, nw));
        CHECK(mi.size() == 1); CHECK_EQ(mc, "OLDTOK"); CHECK(!nw);
        CHECK(ParseBrowseMore("{\"onResponseReceivedActions\":[{\"appendContinuationItemsAction\":{\"continuationItems\":[" +
                              rli + "," + ci + "]}}]}", mi, mc, nw));
        CHECK(mi.size() == 1); CHECK_EQ(mc, "NEWTOK"); CHECK(nw);
        CHECK(ParseBrowseMore("{\"onResponseReceivedActions\":[{\"appendContinuationItemsAction\":{\"continuationItems\":[" +
                              rli + "]}}]}", mi, mc, nw));
        CHECK(mi.size() == 1); CHECK_EQ(mc, ""); CHECK(!nw);
        Page pg;
        CHECK(ParseBrowse("{\"contents\":{\"twoColumnBrowseResultsRenderer\":{\"secondaryContents\":{\"sectionListRenderer\":"
                          "{\"contents\":[{\"musicPlaylistShelfRenderer\":{\"contents\":[" + rli + "," + ci + "]}}]}}}}}", pg));
        CHECK(pg.shelves.size() == 1);
        if (pg.shelves.size() == 1) { CHECK(pg.shelves[0].items.size() == 1); CHECK_EQ(pg.shelves[0].cont, "NEWTOK"); CHECK(pg.shelves[0].contNew); }
        Session ss;
        Request rq = BrowseMoreRequest(ss, "NEWTOK", true);
        CHECK(rq.body.find("\"continuation\":\"NEWTOK\"") != Str::npos);
        rq = BrowseMoreRequest(ss, "OLDTOK", false);
        CHECK(rq.url.find("ctoken=OLDTOK") != Str::npos);
        rq = PlaylistAddRequest(ss, "VLPL1", "a1,b2");
        CHECK(rq.body.find("\"addedVideoId\":\"a1\"},{\"action\":\"ACTION_ADD_VIDEO\",\"addedVideoId\":\"b2\"") != Str::npos);
        rq = PlaylistCreateRequest(ss, "T", "a1,b2");
        CHECK(rq.body.find("\"videoIds\":[\"a1\",\"b2\"]") != Str::npos);
    }

    // --- player parse
    PlayerInfo p;
    CHECK(ParsePlayer("{\"playabilityStatus\":{\"status\":\"OK\"},\"streamingData\":{\"adaptiveFormats\":["
                      "{\"itag\":251,\"url\":\"https://x/251\"},{\"itag\":140,\"url\":\"https://x/140\","
                      "\"contentLength\":\"3449447\",\"approxDurationMs\":\"213089\"}]}}", p));
    CHECK_EQ(p.url, "https://x/140"); CHECK(p.length == 3449447 && p.durationMs == 213089 && p.itag == 140);
    CHECK(ParsePlayer("{\"playabilityStatus\":{\"status\":\"LOGIN_REQUIRED\",\"reason\":\"no\"}}", p));
    CHECK_EQ(p.url, ""); CHECK_EQ(p.status, "LOGIN_REQUIRED"); CHECK_EQ(p.reason, "no");
    CHECK(ParsePlayer("{\"playabilityStatus\":{\"status\":\"OK\"},\"streamingData\":{\"expiresInSeconds\":\"21540\","
                      "\"hlsManifestUrl\":\"https://m/master\"},\"playerConfig\":{\"audioConfig\":{\"loudnessDb\":-3.5}},"
                      "\"videoDetails\":{\"title\":\"T\",\"author\":\"A\"}}", p));
    CHECK_EQ(p.hls, "https://m/master"); CHECK(p.expires == 21540 && p.hasLoudness && p.loudness == -3.5);
    CHECK_EQ(p.title, "T"); CHECK_EQ(p.reason, "");
    CHECK(ParsePlayer("{\"playabilityStatus\":{\"status\":\"OK\"},\"streamingData\":{}}", p));
    CHECK_EQ(p.reason, "no playable audio stream");
    // dubbed: original track picked via xtags (base64 of "\x05acont\x12\x08original"), else default track
    CHECK(ParsePlayer("{\"playabilityStatus\":{\"status\":\"OK\"},\"streamingData\":{\"adaptiveFormats\":["
                      "{\"itag\":140,\"url\":\"u-dub\",\"audioTrack\":{\"id\":\"ar.3\",\"audioIsDefault\":false}},"
                      "{\"itag\":140,\"url\":\"u-orig\",\"audioTrack\":{\"id\":\"en.4\"},\"xtags\":\"BWFjb250EghvcmlnaW5hbA\"}]}}", p));
    CHECK_EQ(p.url, "u-orig"); CHECK_EQ(p.track, "en.4");
    CHECK(ParsePlayer("{\"playabilityStatus\":{\"status\":\"OK\"},\"streamingData\":{\"adaptiveFormats\":["
                      "{\"itag\":140,\"url\":\"u-dub\",\"audioTrack\":{\"id\":\"ar.3\",\"audioIsDefault\":false}},"
                      "{\"itag\":140,\"url\":\"u-def\",\"audioTrack\":{\"id\":\"en.4\",\"audioIsDefault\":true}}]}}", p));
    CHECK_EQ(p.url, "u-def");

    // --- requests
    Session s;
    Request r = SearchRequest(s, "caf\xC3\xA9");
    CHECK(r.url.substr(0, 45) == "https://music.youtube.com/youtubei/v1/search?");
    CHECK(Has(r.headers, "X-Goog-FieldMask: "));
    Json b = J(r.body);
    CHECK_EQ(b.get("query").str(), "caf\xC3\xA9");
    CHECK_EQ(b.path("context.client.clientName").str(), "WEB_REMIX");
    CHECK_EQ(b.get("params").str(), "EgWKAQIIAWoMEA4QChADEAQQCRAF");
    CHECK(!Has(SearchRequest(s, "x", "").body, "\"params\""));
    CHECK(!Has(r.headers, "X-Goog-Visitor-Id"));
    r = PlayerRequest(s, DefaultClients().back(), "abc");
    CHECK(Has(r.headers, "X-YouTube-Client-Name: 28"));
    CHECK(Has(r.headers, "\r\nX-Goog-FieldMask: "));
    CHECK(J(r.body).path("context.client.androidSdkVersion").toInt() == 29);
    s.visitor = "VIS";
    r = PlayerRequest(s, DefaultClients()[0], "abc");
    CHECK(Has(r.headers, "X-YouTube-Client-Name: 101"));
    CHECK(Has(r.headers, "X-Goog-Visitor-Id: VIS"));
    b = J(r.body);
    CHECK_EQ(b.path("context.client.clientName").str(), "VISIONOS");
    CHECK_EQ(b.path("context.client.visitorData").str(), "VIS");
    CHECK_EQ(b.path("context.client.deviceModel").str(), "RealityDevice17,1");
    CHECK_EQ(b.get("videoId").str(), "abc");
    CHECK(b.get("contentCheckOk").b());
    r = SearchRequest(s, "x");
    CHECK(Has(r.headers, "X-Goog-Visitor-Id: VIS"));
    CHECK_EQ(J(r.body).path("context.client.visitorData").str(), "VIS");
    s.version = "9.9";
    CHECK_EQ(J(SearchRequest(s, "x").body).path("context.client.clientVersion").str(), "9.9");
    s = Session();
    CHECK_EQ(J(NextRequest(s, "", "VLPLxyz").body).get("playlistId").str(), "PLxyz");
    b = J(NextRequest(s, "vid", "").body);
    CHECK_EQ(b.get("playlistId").str(), "RDAMVMvid"); CHECK_EQ(b.get("params").str(), "wAEB"); CHECK_EQ(b.get("videoId").str(), "vid");
    r = BrowseRequest(s, "FEmusic_home");
    CHECK(Has(r.headers, "musicCarouselShelfRenderer"));
    r = BrowseRequest(s, "MPREb_x", "PP");
    CHECK_EQ(J(r.body).get("params").str(), "PP");
    r = HomeMoreRequest(s, "TOK");
    CHECK(Has(r.url, "&ctoken=TOK&continuation=TOK&type=next"));
    CHECK_EQ(J(r.body).path("context.client.hl").str(), "en");
    r = SessionRequest();
    CHECK_EQ(r.headers.substr(0, 16), "Cookie: SOCS=CAI"); CHECK(r.body.empty());
    CHECK_EQ(r.url, "https://music.youtube.com/");
    CHECK_EQ(SessionRequest("GB").url, "https://music.youtube.com/?gl=GB");
    // region: gl / hl from the session reach the browse and player requests
    {
        Session g = s; g.gl = "GB"; g.hl = "en-GB";
        Request q = BrowseRequest(g, "FEmusic_home", "");
        CHECK_EQ(J(q.body).path("context.client.gl").str(), "GB");
        CHECK_EQ(J(q.body).path("context.client.hl").str(), "en-GB");
        Client c; c.name = "IOS"; c.id = "5"; c.version = "1"; c.ua = "u";
        q = PlayerRequest(g, c, "abc");
        CHECK_EQ(J(q.body).path("context.client.gl").str(), "GB");
        q = BrowseRequest(s, "FEmusic_home", "");
        CHECK_EQ(J(q.body).path("context.client.gl").str(), "US");
        CHECK_EQ(RegionFromDial(91) >= 0 ? std::string(RegionAt(RegionFromDial(91)).gl) : std::string("-"), "IN");
        CHECK(RegionFromDial(99999) == -1);
        CHECK(RegionCount() > 10);
    }
    r = SuggestRequest(s, "ab");
    CHECK(Has(r.url, "music/get_search_suggestions"));
    CHECK_EQ(J(r.body).get("input").str(), "ab");

    CHECK(DurSeconds("3:45") == 225 && DurSeconds("1:02:03") == 3723 && DurSeconds("") == 0 && DurSeconds("x") == 0);

    // --- session / clients / hls
    Str v, ver;
    ParseSession("<script>ytcfg.set({\"INNERTUBE_CLIENT_VERSION\":\"1.2\",\"VISITOR_DATA\":\"Cgt%3D\"})", v, ver);
    CHECK_EQ(v, "Cgt="); CHECK_EQ(ver, "1.2");
    ParseSession("{\"responseContext\":{\"visitorData\":\"Cgs%3D%3D\",\"x\":1}}", v, ver);     // VisitorRequest's answer
    CHECK_EQ(v, "Cgs=="); CHECK_EQ(ver, "");
    {
        Session g = s; g.gl = "GB"; g.hl = "en-GB"; g.cookie = "SAPISID=a"; g.visitor = "old";
        Request q = VisitorRequest(g);
        CHECK_EQ(q.url, "https://music.youtube.com/youtubei/v1/visitor_id?prettyPrint=false");
        CHECK_EQ(J(q.body).path("context.client.gl").str(), "GB");
        CHECK(!Has(q.headers, "Cookie")); CHECK(!Has(q.body, "old"));
    }
    ParseSession("<html>", v, ver);
    CHECK_EQ(v, ""); CHECK_EQ(ver, "");
    Vec<Client> cs;
    CHECK(LoadClients(ClientsJson(), cs));
    CHECK(cs.size() == 3 && cs[0].name == "VISIONOS" && cs[1].name == "IOS_PRODUCER" && cs[2].name == "ANDROID_VR");
    CHECK_EQ(cs[0].mode, "hls"); CHECK_EQ(cs[1].mode, "direct"); CHECK(cs[2].sdk == 29);
    CHECK_EQ(cs[2].ua, DefaultClients()[2].ua);
    CHECK(!LoadClients("{\"clients\":[{\"name\":\"X\"}]}", cs));
    CHECK(!LoadClients("not json", cs));
    CHECK(LoadClients("{\"clients\":[{\"name\":\"X\",\"id\":28,\"version\":\"1\",\"ua\":\"u\"},"
                      "{\"name\":\"Y\",\"id\":\"1\",\"version\":\"1\",\"ua\":\"u\",\"enabled\":false}]}", cs));
    CHECK(cs.size() == 1 && cs[0].id == "28" && cs[0].mode == "hls");
    Str master =
        "#EXTM3U\n#EXT-X-MEDIA:URI=\"https://m/itag/233/x\",TYPE=AUDIO,GROUP-ID=\"233\",NAME=\"a\"\n"
        "#EXT-X-MEDIA:URI=\"https://m/itag/234/dub\",TYPE=AUDIO,GROUP-ID=\"234\",NAME=\"b\",YT-EXT-AUDIO-CONTENT-ID=\"ar.3\"\n"
        "#EXT-X-MEDIA:URI=\"https://m/itag/234/orig\",TYPE=AUDIO,GROUP-ID=\"234\",NAME=\"c\",YT-EXT-AUDIO-CONTENT-ID=\"en.4\"\n"
        "#EXT-X-STREAM-INF:BANDWIDTH=1,AUDIO=\"234\"\nhttps://m/video\n";
    Str uri;
    CHECK(HlsAudioPlaylist(master, "234", "", uri)); CHECK_EQ(uri, "https://m/itag/234/dub");
    CHECK(HlsAudioPlaylist(master, "234", "en.4", uri)); CHECK_EQ(uri, "https://m/itag/234/orig");
    CHECK(!HlsAudioPlaylist(master, "999", "", uri));
    CHECK_EQ(StreamHeaders(""), "User-Agent: " + DefaultClients().back().ua);

    // --- auth / sign
    CHECK_EQ(Sha1Hex("abc"), "a9993e364706816aba3e25717850c26c9cd0d89d");
    CHECK_EQ(Sha1Hex(""), "da39a3ee5e6b4b0d3255bfef95601890afd80709");
    CHECK_EQ(Sha1Hex("The quick brown fox jumps over the lazy dog"), "2fd4e1c67a2d28fced849ee1bb76e7391b93eb12");
    CHECK_EQ(Sha1Hex(Str(1000, 'a')), "291e9a6c66994949b57ba5e650361e98fc36b1ba");
    CHECK_EQ(SapisidOf("A=1; SAPISID=s; __Secure-3PAPISID=p"), "p");
    CHECK_EQ(SapisidOf("A=1; B=2"), "");
    CHECK(!Has(SearchRequest(s, "x").headers, "Authorization"));
    s.cookie = "SAPISID=abc; X=1"; s.now = 1700000000;
    r = SearchRequest(s, "x");
    CHECK(Has(r.headers, ("Authorization: SAPISIDHASH 1700000000_" +
                          Sha1Hex("1700000000 abc https://music.youtube.com")).c_str()));
    CHECK(Has(r.headers, "Cookie: SAPISID=abc; X=1; SOCS=CAI"));
    CHECK(Has(r.headers, "X-Origin: https://music.youtube.com"));
    r = RateRequest(s, "v1", "like");
    CHECK(Has(r.url, "/youtubei/v1/like/like?"));
    CHECK(Has(r.headers, "Authorization: SAPISIDHASH ")); CHECK(!Has(r.headers, "X-Goog-FieldMask"));
    CHECK_EQ(J(r.body).path("target.videoId").str(), "v1");
    CHECK(Has(RateRequest(s, "v1", "none").url, "like/removelike"));
    CHECK(Has(RateRequest(s, "v1", "dislike").url, "like/dislike"));
    b = J(PlaylistAddRequest(s, "VLPLx", "v1").body);
    CHECK_EQ(b.get("playlistId").str(), "PLx"); CHECK_EQ(b.path("actions.0.addedVideoId").str(), "v1");
    b = J(PlaylistCreateRequest(s, "Mix", "v1").body);
    CHECK_EQ(b.get("title").str(), "Mix"); CHECK_EQ(b.path("videoIds.0").str(), "v1"); CHECK_EQ(b.get("privacyStatus").str(), "PRIVATE");
    CHECK(SignedIn(s));

    // --- account / library / edits
    Account a;
    CHECK(ParseAccount("{\"actions\":[{\"openPopupAction\":{\"popup\":{\"multiPageMenuRenderer\":{\"header\":{"
                       "\"activeAccountHeaderRenderer\":{\"accountName\":{\"runs\":[{\"text\":\"Ann\"}]},"
                       "\"channelHandle\":{\"runs\":[{\"text\":\"@ann\"}]},"
                       "\"accountPhoto\":{\"thumbnails\":[{\"url\":\"https://p/a.jpg\",\"width\":88}]}}}}}}}]}", a));
    CHECK_EQ(a.name, "Ann"); CHECK_EQ(a.handle, "@ann"); CHECK_EQ(a.photo, "https://p/a.jpg");
    CHECK(!ParseAccount("{\"actions\":[]}", a));
    Vec<Shelf> sh;
    CHECK(ParseLibrary("{\"contents\":{\"singleColumnBrowseResultsRenderer\":{\"tabs\":[{\"tabRenderer\":{\"content\":{"
                       "\"sectionListRenderer\":{\"contents\":[{\"itemSectionRenderer\":{\"contents\":[{\"gridRenderer\":{\"items\":["
                       "{\"musicTwoRowItemRenderer\":{\"title\":{\"runs\":[{\"text\":\"My mix\"}]},"
                       "\"navigationEndpoint\":{\"browseEndpoint\":{\"browseId\":\"VLPL1\"}}}}]}}]}}]}}}}]}}}", sh, cont));
    CHECK(sh.size() == 1 && sh[0].items.size() == 1);
    if (sh.size() == 1 && sh[0].items.size() == 1) { CHECK_EQ(sh[0].items[0].id, "VLPL1"); CHECK(sh[0].items[0].kind == KPlaylist); }
    CHECK(ParsePlaylistEdit("{\"status\":\"STATUS_SUCCEEDED\"}"));
    CHECK(!ParsePlaylistEdit("{\"status\":\"STATUS_FAILED\"}"));
    Str pid;
    CHECK(ParsePlaylistCreate("{\"playlistId\":\"PL9\"}", pid)); CHECK_EQ(pid, "PL9");
    CHECK(!ParsePlaylistCreate("{}", pid));

    // --- lyrics
    Lyrics ly;
    CHECK(ParseLyrics("{\"syncedLyrics\":\"[ar: Foo]\\n[00:01.50] hi \\n[01:02.25]there\\r\\nbad\",\"plainLyrics\":\"x\"}", ly));
    CHECK(ly.synced && ly.lines.size() == 2);
    if (ly.lines.size() == 2) { CHECK(ly.lines[0].ms == 1500); CHECK_EQ(ly.lines[0].text, "hi"); CHECK(ly.lines[1].ms == 62250); CHECK_EQ(ly.lines[1].text, "there"); }
    CHECK(ParseLyrics("[{\"plainLyrics\":\"a\\nb\"},{\"syncedLyrics\":\"[00:02.00]s\"}]", ly));
    CHECK(ly.synced && ly.lines.size() == 1 && ly.lines[0].ms == 2000);
    CHECK(ParseLyrics("{\"plainLyrics\":\" a \\nb\"}", ly));
    CHECK(!ly.synced && ly.lines.size() == 2 && ly.lines[0].text == "a" && ly.lines[1].ms == 0);
    CHECK(!ParseLyrics("{}", ly)); CHECK(!ParseLyrics("[]", ly)); CHECK(!ParseLyrics("{\"code\":404}", ly));
    Request lr = LyricsRequest("T\xC3\xA9 x", "A, B", "Alb", 213);
    CHECK_EQ(lr.url, "https://lrclib.net/api/get?track_name=T%C3%A9%20x&artist_name=A&album_name=Alb&duration=213");
    CHECK(Has(lr.headers, "User-Agent: RetroYTM"));
    CHECK_EQ(LyricsSearchRequest("t", "a,b").url, "https://lrclib.net/api/search?q=t%20a");

    // --- next / related
    NextInfo ni;
    Str nx =
        "{\"contents\":{\"singleColumnMusicWatchNextResultsRenderer\":{\"tabbedRenderer\":{\"watchNextTabbedResultsRenderer\":{\"tabs\":["
        "{\"tabRenderer\":{\"content\":{\"musicQueueRenderer\":{\"content\":{\"playlistPanelRenderer\":{\"contents\":["
        "{\"playlistPanelVideoRenderer\":{\"videoId\":\"q1\",\"title\":{\"runs\":[{\"text\":\"One\"}]},"
        "\"longBylineText\":{\"runs\":[{\"text\":\"Art\"},{\"text\":\"" SEP "\"},{\"text\":\"Alb\"},{\"text\":\"" SEP "\"},{\"text\":\"1.2B views\"}]},"
        "\"lengthText\":{\"runs\":[{\"text\":\"3:05\"}]},\"thumbnail\":{\"thumbnails\":[{\"url\":\"https://i.ytimg.com/vi/q1/sddefault.jpg\",\"width\":300}]}}},"
        "{\"playlistPanelVideoWrapperRenderer\":{\"primaryRenderer\":{\"playlistPanelVideoRenderer\":{\"videoId\":\"q2\","
        "\"title\":{\"runs\":[{\"text\":\"Two\"}]},\"longBylineText\":{\"runs\":[{\"text\":\"B\"}]}}}}}]}}}}}},"
        "{\"tabRenderer\":{\"endpoint\":{\"browseEndpoint\":{\"browseId\":\"MPLYt_abc\"}}}},"
        "{\"tabRenderer\":{\"endpoint\":{\"browseEndpoint\":{\"browseId\":\"MPTRt_abc\"}}}}]}}}}}";
    CHECK(ParseNextFull(nx, ni));
    CHECK(ni.items.size() == 2);
    if (ni.items.size() == 2) {
        CHECK_EQ(ni.items[0].id, "q1"); CHECK_EQ(ni.items[0].artist, "Art"); CHECK_EQ(ni.items[0].sub, "Art" SEP "Alb");
        CHECK_EQ(ni.items[0].dur, "3:05"); CHECK(ni.items[0].durSecs == 185);
        CHECK_EQ(ni.items[0].thumb, "https://i.ytimg.com/vi/q1/mqdefault.jpg");
        CHECK_EQ(ni.items[1].id, "q2");
    }
    CHECK_EQ(ni.lyrics, "MPLYt_abc"); CHECK_EQ(ni.related, "MPTRt_abc");

    // --- home: carousel of tiles + list shelf + chips + mood grid + continuation
    Home h;
    Str home =
        "{\"contents\":{\"singleColumnBrowseResultsRenderer\":{\"tabs\":[{\"tabRenderer\":{\"content\":{\"sectionListRenderer\":{"
        "\"header\":{\"chipCloudRenderer\":{\"chips\":[{\"chipCloudChipRenderer\":{\"text\":{\"runs\":[{\"text\":\"Relax\"}]},"
        "\"navigationEndpoint\":{\"browseEndpoint\":{\"browseId\":\"FEmusic_home\",\"params\":\"PRM\"}}}}]}},"
        "\"contents\":[{\"musicCarouselShelfRenderer\":{\"header\":{\"musicCarouselShelfBasicHeaderRenderer\":{"
        "\"title\":{\"runs\":[{\"text\":\"Quick picks\"}]},\"strapline\":{\"runs\":[{\"text\":\"For you\"}]}}},"
        "\"contents\":[{\"musicTwoRowItemRenderer\":{\"title\":{\"runs\":[{\"text\":\"Album 1\"}]},"
        "\"subtitle\":{\"runs\":[{\"text\":\"Album\"},{\"text\":\"" SEP "\"},{\"text\":\"Band\"},{\"text\":\"" SEP "\"},{\"text\":\"2020\"}]},"
        "\"navigationEndpoint\":{\"browseEndpoint\":{\"browseId\":\"MPREb_1\"}},"
        "\"thumbnailOverlay\":{\"musicItemThumbnailOverlayRenderer\":{\"content\":{\"musicPlayButtonRenderer\":{\"playNavigationEndpoint\":{"
        "\"watchPlaylistEndpoint\":{\"playlistId\":\"OLAK1\"}}}}}},"
        "\"thumbnailRenderer\":{\"musicThumbnailRenderer\":{\"thumbnail\":{\"thumbnails\":[{\"url\":\"//lh3.googleusercontent.com/z=s226\",\"width\":226}]}}}}},"
        "{\"musicTwoRowItemRenderer\":{\"title\":{\"runs\":[{\"text\":\"Vid\",\"navigationEndpoint\":{\"watchEndpoint\":{\"videoId\":\"vv\"}}}]},"
        "\"subtitle\":{\"runs\":[{\"text\":\"Video\"},{\"text\":\"" SEP "\"},{\"text\":\"Chan\"}]}}},"
        "{\"musicTwoRowItemRenderer\":{\"title\":{\"runs\":[{\"text\":\"nothing\"}]}}}]}},"
        "{\"musicShelfRenderer\":{\"title\":{\"runs\":[{\"text\":\"Songs\"}]},\"contents\":[{\"musicResponsiveListItemRenderer\":{"
        "\"flexColumns\":[{\"musicResponsiveListItemFlexColumnRenderer\":{\"text\":{\"runs\":[{\"text\":\"S\"}]}}},"
        "{\"musicResponsiveListItemFlexColumnRenderer\":{\"text\":{\"runs\":[{\"text\":\"Song\"},{\"text\":\"" SEP "\"},{\"text\":\"Me\"}]}}}],"
        "\"playlistItemData\":{\"videoId\":\"sv\"},\"fixedColumns\":[{\"musicResponsiveListItemFixedColumnRenderer\":{\"text\":{\"runs\":[{\"text\":\"4:00\"}]}}}]}}]}},"
        "{\"gridRenderer\":{\"header\":{\"gridHeaderRenderer\":{\"title\":{\"runs\":[{\"text\":\"Moods\"}]}}},\"items\":[{\"musicNavigationButtonRenderer\":{"
        "\"buttonText\":{\"runs\":[{\"text\":\"Chill\"}]},\"solid\":{\"leftStripeColor\":4278190335},"
        "\"clickCommand\":{\"browseEndpoint\":{\"browseId\":\"FEmusic_moods\",\"params\":\"mp\"}}}}]}}],"
        "\"continuations\":[{\"nextContinuationData\":{\"continuation\":\"HC\"}}]}}}}]}}}";
    CHECK(ParseHome(home, h));
    CHECK(h.shelves.size() == 3 && h.cont == "HC" && h.chips.size() == 1);
    if (h.chips.size() == 1) { CHECK(h.chips[0].kind == KChip); CHECK_EQ(h.chips[0].title, "Relax"); CHECK_EQ(h.chips[0].params, "PRM"); }
    if (h.shelves.size() == 3) {
        const Shelf& c = h.shelves[0];
        CHECK_EQ(c.title, "Quick picks"); CHECK_EQ(c.strap, "For you"); CHECK(!c.list); CHECK(c.items.size() == 2);
        CHECK(c.items[0].kind == KAlbum); CHECK_EQ(c.items[0].id, "MPREb_1"); CHECK_EQ(c.items[0].plid, "OLAK1");
        CHECK_EQ(c.items[0].sub, "Band" SEP "2020");
        CHECK_EQ(c.items[0].thumb, "https://lh3.googleusercontent.com/z=w120-h120-l90-rj");
        CHECK(c.items[1].kind == KVideo); CHECK_EQ(c.items[1].id, "vv"); CHECK_EQ(c.items[1].artist, "Chan");
        CHECK(h.shelves[1].list); CHECK_EQ(h.shelves[1].items[0].dur, "4:00"); CHECK_EQ(h.shelves[1].items[0].artist, "Me");
        CHECK(h.shelves[1].items[0].kind == KSong);
        CHECK(h.shelves[2].items[0].kind == KMood && h.shelves[2].items[0].color == 0xFF && h.shelves[2].items[0].params == "mp");
    }

    // --- browse: album page with header + tracks inheriting thumb/plid
    Page pg;
    Str br =
        "{\"contents\":{\"twoColumnBrowseResultsRenderer\":{\"tabs\":[{\"tabRenderer\":{\"content\":{\"sectionListRenderer\":{\"contents\":["
        "{\"musicResponsiveHeaderRenderer\":{\"title\":{\"runs\":[{\"text\":\"The Album\"}]},\"straplineTextOne\":{\"runs\":[{\"text\":\"Band\"}]},"
        "\"subtitle\":{\"runs\":[{\"text\":\"Album\"},{\"text\":\"" SEP "\"},{\"text\":\"2021\"}]},"
        "\"thumbnail\":{\"musicThumbnailRenderer\":{\"thumbnail\":{\"thumbnails\":[{\"url\":\"https://lh3.googleusercontent.com/q=w60-h60\",\"width\":60}]}}},"
        "\"buttons\":[{\"musicPlayButtonRenderer\":{\"playNavigationEndpoint\":{\"watchEndpoint\":{\"videoId\":\"t1\",\"playlistId\":\"OLAKx\"}}}}]}}]}}}}],"
        "\"secondaryContents\":{\"sectionListRenderer\":{\"contents\":[{\"musicShelfRenderer\":{\"contents\":[{\"musicResponsiveListItemRenderer\":{"
        "\"flexColumns\":[{\"musicResponsiveListItemFlexColumnRenderer\":{\"text\":{\"runs\":[{\"text\":\"Track\"}]}}}],"
        "\"playlistItemData\":{\"videoId\":\"t1\"}}}]}}]}}}}}";
    CHECK(ParseBrowse(br, pg));
    CHECK_EQ(pg.title, "The Album"); CHECK_EQ(pg.sub, "Band" SEP "Album" SEP "2021"); CHECK_EQ(pg.plid, "OLAKx");
    CHECK_EQ(pg.thumb, "https://lh3.googleusercontent.com/q=w226-h226-l90-rj");
    CHECK(pg.shelves.size() == 1 && pg.shelves[0].items.size() == 1);
    if (pg.shelves.size() == 1 && pg.shelves[0].items.size() == 1) {
        CHECK_EQ(pg.shelves[0].items[0].thumb, "https://lh3.googleusercontent.com/q=w120-h120-l90-rj");
        CHECK_EQ(pg.shelves[0].items[0].plid, "OLAKx");
    }

    // --- suggest
    Vec<Str> sg;
    CHECK(ParseSuggest("{\"contents\":[{\"searchSuggestionsSectionRenderer\":{\"contents\":["
                       "{\"searchSuggestionRenderer\":{\"navigationEndpoint\":{\"searchEndpoint\":{\"query\":\"abba\"}}}},"
                       "{\"searchSuggestionRenderer\":{\"navigationEndpoint\":{\"searchEndpoint\":{\"query\":\"abba\"}}}},"
                       "{\"searchSuggestionRenderer\":{\"navigationEndpoint\":{\"searchEndpoint\":{\"query\":\"abc\"}}}}]}}]}", sg));
    CHECK(sg.size() == 2 && sg[1] == "abc");

    // --- search continuation page
    CHECK(ParseSearch("{\"continuationContents\":{\"musicShelfContinuation\":{\"contents\":[],\"continuations\":"
                      "[{\"nextContinuationData\":{\"continuation\":\"C2\"}}]}}}", items, cont));
    CHECK_EQ(cont, "C2");
    TEST_DONE("test_ytm");
}
