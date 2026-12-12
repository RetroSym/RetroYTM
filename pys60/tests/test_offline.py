# Offline tests (no network). Python 2.7 or 3:  python2 tests/test_offline.py
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

import adts
import net
import player
import rjson
import auth
import scrobble
import store
import ytm


def data(name):
    f = open(os.path.join(HERE, 'data', name), 'rb')
    try:
        return f.read()
    finally:
        f.close()


class TestJson(unittest.TestCase):
    def test_roundtrip(self):
        obj = {u'a': [1, -2, 3.5, True, False, None], u'b': {u'c': u'x\u00e9"\\\n/'},
               u'e': [], u'f': {}}
        self.assertEqual(rjson.loads(rjson.dumps(obj)), obj)

    def test_escapes(self):
        self.assertEqual(rjson.loads('"a\\u00e9\\/\\n\\t\\"\\\\"'), u'a\u00e9/\n\t"\\')
        self.assertEqual(rjson.loads('[1e3, -0.5, 10]'), [1000.0, -0.5, 10])
        s = rjson.loads('"\\ud83d\\ude00"')
        self.assertTrue(len(s) in (1, 2))

    def test_bytes_utf8(self):
        self.assertEqual(rjson.loads(u'{"t": "caf\u00e9"}'.encode('utf-8')), {u't': u'caf\u00e9'})

    def test_bad(self):
        for bad in ('{', '[1,', '"x', '{"a" 1}x', 'nul'):
            self.assertRaises(ValueError, rjson.loads, bad)

    def test_dumps_ascii(self):
        s = rjson.dumps({u'q': u'\u00e9\u2022'})
        self.assertEqual(s, '{"q":"\\u00e9\\u2022"}')


class TestAdts(unittest.TestCase):
    def test_matches_ffmpeg(self):
        src = data('sine_frag.m4a')
        ref = data('sine_ref.aac')
        for step in (7, 1000, 65536, len(src)):
            c = adts.Converter()
            out = []
            for i in range(0, len(src), step):
                out.append(c.feed(src[i:i + step]))
            self.assertEqual(adts.EMPTY.join(out), ref)
            self.assertEqual(c.rate, 44100)
            self.assertEqual(c.channels, 2)
            self.assertTrue(5.5 < c.seconds() < 6.5)

    def test_not_aac(self):
        c = adts.Converter()
        moov = adts.B('\x00\x00\x00\x10moov\x00\x00\x00\x08free')
        self.assertRaises(adts.AdtsError, c.feed, moov)


class TestYtm(unittest.TestCase):
    def test_search_parse(self):
        doc = {'contents': {'tabbedSearchResultsRenderer': {'tabs': [{'tabRenderer': {
            'content': {'sectionListRenderer': {'contents': [{'musicShelfRenderer': {
                'contents': [{'musicResponsiveListItemRenderer': {
                    'flexColumns': [
                        {'musicResponsiveListItemFlexColumnRenderer': {'text': {'runs': [
                            {'text': u'Song A', 'navigationEndpoint': {'watchEndpoint': {'videoId': 'vid1'}}}]}}},
                        {'musicResponsiveListItemFlexColumnRenderer': {'text': {'runs': [
                            {'text': u'Daft', 'navigationEndpoint': {'browseEndpoint': {
                                'browseId': 'UCx', 'browseEndpointContextSupportedConfigs': {
                                    'browseEndpointContextMusicConfig': {'pageType': 'MUSIC_PAGE_TYPE_ARTIST'}}}}},
                            {'text': u' \u2022 '}, {'text': u'Album'}, {'text': u' \u2022 '},
                            {'text': u'3:45'}]}}}],
                    'playlistItemData': {'videoId': 'vid1'},
                    'thumbnail': {'musicThumbnailRenderer': {'thumbnail': {'thumbnails': [
                        {'url': 'https://lh3.googleusercontent.com/abc=w60-h60-l90-rj', 'width': 60}]}}}}}],
                'continuations': [{'nextContinuationData': {'continuation': 'TOKEN'}}]}}]}}}}]}}}
        items, cont = ytm.parse_search(rjson.dumps(doc))
        self.assertEqual(cont, 'TOKEN')
        self.assertEqual(len(items), 1)
        it = items[0]
        self.assertEqual((it['kind'], it['id'], it['title'], it['artist'], it['dur']),
                         ('song', 'vid1', u'Song A', u'Daft', u'3:45'))
        self.assertEqual(it['sub'], u'Daft \u2022 Album')
        self.assertEqual(it['thumb'], u'https://lh3.googleusercontent.com/abc=w120-h120-l90-rj')

    def test_player_parse(self):
        doc = {'playabilityStatus': {'status': 'OK'}, 'streamingData': {'adaptiveFormats': [
            {'itag': 251, 'url': 'https://x/251'},
            {'itag': 140, 'url': 'https://x/140', 'contentLength': '3449447', 'approxDurationMs': '213089'}]}}
        p = ytm.parse_player(rjson.dumps(doc))
        self.assertEqual((p['url'], p['length'], p['duration_ms']), ('https://x/140', 3449447, 213089))
        p = ytm.parse_player('{"playabilityStatus":{"status":"LOGIN_REQUIRED","reason":"no"}}')
        self.assertEqual((p['url'], p['status'], p['reason']), (u'', u'LOGIN_REQUIRED', u'no'))

    def test_requests(self):
        url, hdr, body = ytm.search_request(u'caf\u00e9')
        self.assertTrue(url.startswith('https://music.youtube.com/youtubei/v1/search'))
        self.assertTrue('X-Goog-FieldMask: ' in hdr)
        b = rjson.loads(body)
        self.assertEqual(b['query'], u'caf\u00e9')
        self.assertEqual(b['context']['client']['clientName'], 'WEB_REMIX')
        url, hdr, body = ytm.player_request('abc')
        self.assertTrue('X-YouTube-Client-Name: 28' in hdr)
        ytm.SESSION['visitor'] = 'VIS'
        try:
            url, hdr, body = ytm.player_request('abc', ytm.DEFAULT_CLIENTS[0])
            self.assertTrue('X-YouTube-Client-Name: 101' in hdr)
            self.assertTrue('X-Goog-Visitor-Id: VIS' in hdr)
            c = rjson.loads(body)['context']['client']
            self.assertEqual((c['clientName'], c['visitorData'], c['deviceModel']),
                             ('VISIONOS', 'VIS', 'RealityDevice17,1'))
            url, hdr, body = ytm.search_request(u'x')
            self.assertTrue('X-Goog-Visitor-Id: VIS' in hdr)
            self.assertEqual(rjson.loads(body)['context']['client']['visitorData'], 'VIS')
        finally:
            ytm.SESSION['visitor'] = ''
        url, hdr, body = ytm.next_request(None, 'VLPLxyz')
        self.assertEqual(rjson.loads(body)['playlistId'], 'PLxyz')

    def test_dur(self):
        self.assertEqual(ytm.dur_seconds(u'3:45'), 225)
        self.assertEqual(ytm.dur_seconds(u'1:02:03'), 3723)
        self.assertEqual(ytm.dur_seconds(u''), 0)


class TestNet(unittest.TestCase):
    def test_fallback_url(self):
        u = ('https://rr2---sn-aaa-bbb.googlevideo.com/videoplayback?x=1&mn=sn-aaa-bbb%2Csn-ccc-ddd'
             '&fvip=3&y=2')
        self.assertEqual(net.stream_fallback(u),
                         u.replace('rr2---sn-aaa-bbb', 'rr3---sn-ccc-ddd'))
        self.assertEqual(net.stream_fallback('https://example.com/x?mn=a,b&fvip=1'), None)
        u = 'https://rr2---sn-a.googlevideo.com/videoplayback/id/1/mn/sn-a,sn-b/fvip/5/file/seg.ts'
        self.assertEqual(net.stream_fallback(u), u.replace('rr2---sn-a', 'rr5---sn-b'))

    def test_priority(self):
        class Rt(object):
            started = []

            def request(self, url, path, h, b, iap, flags):
                self.started.append(url)
                return len(self.started)

            def start(self, url, path, iap):
                return self.request(url, path, '', '', iap, 0)

            def status(self, h):
                return (5, 1, 1, 0)

            def info(self, h):
                return (0, 0, 200, 0, 'ok', '')

            def close(self, h):
                return 1
        rt = Rt()
        n = net.Net(rt, tempfile.gettempdir())
        got = []
        n.fetch('first', '', '', 'p', lambda j: got.append(j.url), net.PRI_THUMB)
        n.fetch('thumb', '', '', 'p', lambda j: got.append(j.url), net.PRI_THUMB, 'thumb')
        n.fetch('song', '', '', 'p', lambda j: got.append(j.url), net.PRI_SONG)
        n.fetch('ui', '', '', 'p', lambda j: got.append(j.url), net.PRI_UI)
        while n.tick():
            pass
        self.assertEqual(got, ['first', 'ui', 'song', 'thumb'])


MASTER = """#EXTM3U
#EXT-X-MEDIA:URI="https://m/itag/233/x",TYPE=AUDIO,GROUP-ID="233",NAME="a"
#EXT-X-MEDIA:URI="https://m/itag/234/dub",TYPE=AUDIO,GROUP-ID="234",NAME="b",YT-EXT-AUDIO-CONTENT-ID="ar.3"
#EXT-X-MEDIA:URI="https://m/itag/234/orig",TYPE=AUDIO,GROUP-ID="234",NAME="c",YT-EXT-AUDIO-CONTENT-ID="en.4"
#EXT-X-STREAM-INF:BANDWIDTH=1,AUDIO="234"
https://m/video
"""
MEDIA = """#EXTM3U
#EXT-X-TARGETDURATION:7
#EXTINF:7.0,
https://rr1---sn-a.googlevideo.com/s/0/file/seg.ts
#EXTINF:3.5,
seg1.ts
#EXT-X-ENDLIST
"""


def id3_segment(payload):
    # ID3v2.3 with one 20-byte PRIV frame, then the ADTS payload
    body = adts.B('PRIV') + adts.B('\x00\x00\x00\x0a\x00\x00') + adts.B('\x00' * 10)
    n = len(body)
    size = adts.B(''.join([chr((n >> s) & 0x7f) for s in (21, 14, 7, 0)]))
    return adts.B('ID3\x03\x00\x00') + size + body + payload


class TestHls(unittest.TestCase):
    def test_playlists(self):
        self.assertEqual(ytm.hls_audio_playlist(MASTER, '234'), 'https://m/itag/234/dub')
        self.assertEqual(ytm.hls_audio_playlist(MASTER, '234', 'en.4'), 'https://m/itag/234/orig')
        self.assertEqual(ytm.hls_audio_playlist(MASTER, '999'), None)
        segs, total = ytm.hls_segments(MEDIA, 'https://m/pl/index.m3u8')
        self.assertEqual(total, 10.5)
        self.assertEqual(segs[1], (7.0, 'https://m/pl/seg1.ts'))

    def test_segment(self):
        ref = data('sine_ref.aac')
        seg = id3_segment(ref)
        self.assertEqual(adts.strip_id3(seg), ref)
        frames, rate = adts.count_frames(ref)
        self.assertEqual(rate, 44100)
        self.assertTrue(frames > 10)
        self.assertRaises(adts.AdtsError, adts.count_frames, adts.B('ID3xxxxxxxxx'))

    def test_session_and_clients(self):
        html = '<script>ytcfg.set({"INNERTUBE_CLIENT_VERSION":"1.2","VISITOR_DATA":"Cgt%3D"})'
        self.assertEqual(ytm.parse_session(adts.B(html)), ('Cgt=', '1.2'))
        self.assertEqual(ytm.parse_session(adts.B('<html>')), ('', ''))
        c = ytm.load_clients(ytm.clients_json())
        self.assertEqual([x['name'] for x in c], ['VISIONOS', 'IOS_PRODUCER', 'ANDROID_VR'])
        self.assertEqual(c[0]['mode'], 'hls')
        self.assertEqual(ytm.load_clients('{"clients":[{"name":"X"}]}'), None)
        self.assertEqual(ytm.load_clients('not json'), None)
        off = rjson.loads(ytm.clients_json())
        off['clients'][0]['enabled'] = False
        self.assertEqual(ytm.load_clients(rjson.dumps(off))[0]['name'], 'IOS_PRODUCER')

    def test_download_chain(self):
        # VISIONOS refused, then a whole song over HLS from the next client
        ref = data('sine_ref.aac')
        tmp = tempfile.mkdtemp()
        hls_client = dict(ytm.DEFAULT_CLIENTS[0])
        hls_client['name'] = 'SECOND'
        f = open(os.path.join(tmp, 'clients.json'), 'w')
        f.write(rjson.dumps({'clients': [ytm.DEFAULT_CLIENTS[0], hls_client]}))
        f.close()
        page = '"VISITOR_DATA":"V1"'
        ok = rjson.dumps({'playabilityStatus': {'status': 'OK'},
                          'streamingData': {'hlsManifestUrl': 'https://m/master'}})
        bot = rjson.dumps({'playabilityStatus': {'status': 'LOGIN_REQUIRED', 'reason': 'bot'}})
        answers = {'https://music.youtube.com/': [page], 'player': [bot, ok, ok],
                   'https://m/master': [MASTER, MASTER],
                   'https://m/itag/234/dub': [MEDIA, MEDIA]}
        seen = []

        class Rt(object):
            def request(self, url, path, h, b, iap, flags):
                seen.append((url, h, b))
                key = url.startswith('https://www.youtube.com/youtubei/v1/player') and 'player' or url
                if key in answers:
                    body = adts.B(answers[key].pop(0))
                else:
                    body = id3_segment(ref)
                f = open(path, 'wb')
                f.write(body)
                f.close()
                return len(seen)

            def start(self, url, path, iap):
                return self.request(url, path, '', '', iap, 0)

            def status(self, h):
                return (5, 1, 1, 0)

            def info(self, h):
                return (0, 0, 200, 0, 'ok', '')

            def close(self, h):
                return 1
        n = net.Net(Rt(), tmp)
        st = store.Store(os.path.join(tmp, 'lib.json'))
        p = player.Player(n, tmp, player.FakeSound(), st, clients_path=os.path.join(tmp, 'clients.json'))
        p.play_queue([{'kind': 'song', 'id': 'v1', 'title': u't', 'dur': u'0:10'}])
        for i in range(50):
            n.tick()
            p.tick()
        d = p.dl
        self.assertEqual((d.state, d.mode, d.client['name'], d.partial), ('done', 'hls', 'SECOND', 0))
        f = open(p.song_path('v1'), 'rb')
        self.assertEqual(f.read(), ref + ref)
        f.close()
        self.assertEqual(st.setting('session')['visitor'], 'V1')
        self.assertTrue('X-Goog-Visitor-Id: V1' in seen[1][1])
        self.assertEqual(p.state, 'playing')
        # save another song for offline in the background
        v2 = {'kind': 'song', 'id': 'v2', 'title': u'two'}
        self.assertEqual(p.download(v2), 1)
        self.assertEqual(p.download(v2), 0)
        self.assertEqual(p.download_state('v2'), 'loading')
        for i in range(50):
            n.tick()
            p.tick()
        self.assertEqual(p.download_state('v2'), 'done')
        self.assertEqual(p.bg, None)
        self.assertEqual(p.clear_cache(), 0)          # v1 plays, v2 is offline
        self.assertTrue(p.saved('v2'))
        self.assertEqual(store.Store(os.path.join(tmp, 'lib.json')).data['downloads'][0]['id'], 'v2')
        p.remove_download('v2')
        self.assertEqual(p.download_state('v2'), None)
        self.assertFalse(os.path.exists(p.song_path('v2')))
        ytm.SESSION['visitor'] = ''
        ytm.SESSION['version'] = ''


class TestScrobble(unittest.TestCase):
    def test_rules_and_queue(self):
        tmp = tempfile.mkdtemp()
        st = store.Store(os.path.join(tmp, 'lib.json'))
        st.set_setting('lb_token', u'tok')
        sent = []
        answer = ['{"status":"ok"}']

        class FakeNet(object):
            def api(self, req, parse, cb, tag=None, pri=0):
                sent.append(rjson.loads(req[2]))
                self.last_hdr = req[1]
                cb(parse(answer[0]), None)
        clock = [1000.0]

        class Pl(object):
            state = 'playing'
            pos = 0.0
            item = {'kind': 'song', 'id': 'v1', 'title': u'Song', 'sub': u'Band \u2022 Album'}

            def current(self):
                return self.item

            def position(self):
                return self.pos

            def duration(self):
                return 200.0
        pl = Pl()
        fn = FakeNet()
        sc = scrobble.Scrobbler(fn, pl, st, u'0.4.0', now=lambda: clock[0])
        sc.tick()
        self.assertEqual(sent[0]['listen_type'], 'playing_now')
        self.assertEqual(sent[0]['payload'][0]['track_metadata']['artist_name'], u'Band')
        self.assertTrue('Authorization: Token tok' in fn.last_hdr)
        answer[0] = 'not json'           # offline: keep it in the queue
        for i in range(99):
            pl.pos += 1.0
            sc.tick()
        self.assertEqual(len(sent), 1)   # 99 s < half of 200 s
        pl.pos += 1.0
        sc.tick()
        self.assertEqual(sent[-1]['listen_type'], 'single')
        self.assertEqual(sent[-1]['payload'][0]['listened_at'], 1000)
        self.assertEqual(len(sc.queue()), 1)
        n = len(sent)
        sc.tick()
        self.assertEqual(len(sent), n)   # waits before retrying
        clock[0] += 200
        answer[0] = '{"status":"ok"}'
        sc.tick()
        self.assertEqual(len(sc.queue()), 0)
        answer[0] = '{"code":401,"error":"Invalid authorization token."}'
        pl.item = {'kind': 'song', 'id': 'v2', 'title': u'Two', 'artist': u'X'}
        pl.pos = 0.0
        sc.tick()
        self.assertFalse(sc.enabled())
        self.assertEqual(scrobble._secs(u'3:05'), 185)


class TestAuth(unittest.TestCase):
    NETSCAPE = ('# Netscape HTTP Cookie File\n'
                '.youtube.com\tTRUE\t/\tTRUE\t0\tSID\tsid1\n'
                '#HttpOnly_.youtube.com\tTRUE\t/\tTRUE\t0\tHSID\thsid\n'
                '.youtube.com\tTRUE\t/\tTRUE\t0\tSAPISID\tsap/123\n'
                '.google.com\tTRUE\t/\tTRUE\t0\tNID\tother\n')

    def test_parse(self):
        self.assertEqual(auth.parse_cookie(self.NETSCAPE), 'SID=sid1; HSID=hsid; SAPISID=sap/123')
        self.assertEqual(auth.parse_cookie('Cookie: A=1; __Secure-3PAPISID=x; B=2\r\n'),
                         'A=1; __Secure-3PAPISID=x; B=2')
        self.assertEqual(auth.parse_cookie('A=1; B=2'), '')          # no SAPISID
        self.assertEqual(auth.sapisid('A=1; SAPISID=s; __Secure-3PAPISID=p'), 'p')

    def test_sign(self):
        import hashlib
        h = dict(auth.headers('SAPISID=abc; X=1', now=1700000000))
        want = hashlib.sha1(b'1700000000 abc https://music.youtube.com').hexdigest()
        self.assertEqual(h['Authorization'], 'SAPISIDHASH 1700000000_' + want)
        self.assertEqual(auth.sha1_hex_pure(b'1700000000 abc https://music.youtube.com'), want)
        self.assertEqual(h['Cookie'], 'SAPISID=abc; X=1; SOCS=CAI')
        self.assertEqual(auth.headers(''), [])

    def test_requests(self):
        self.assertFalse('Authorization' in ytm.search_request(u'x')[1])
        ytm.SESSION['cookie'] = 'SAPISID=abc'
        try:
            url, hdr, body = ytm.rate_request('v1', 'like')
            self.assertTrue(url.startswith(ytm.MUSIC + 'like/like?'))
            self.assertTrue('Authorization: SAPISIDHASH ' in hdr)
            self.assertFalse('X-Goog-FieldMask' in hdr)
            self.assertEqual(rjson.loads(body)['target'], {'videoId': 'v1'})
            b = rjson.loads(ytm.playlist_add_request('VLPLx', 'v1')[2])
            self.assertEqual((b['playlistId'], b['actions'][0]['addedVideoId']), ('PLx', 'v1'))
            b = rjson.loads(ytm.playlist_create_request(u'Mix', 'v1')[2])
            self.assertEqual((b['title'], b['videoIds'], b['privacyStatus']), (u'Mix', ['v1'], 'PRIVATE'))
        finally:
            ytm.SESSION['cookie'] = ''

    def test_parse_account_library(self):
        acc = {'actions': [{'openPopupAction': {'popup': {'multiPageMenuRenderer': {'header': {
            'activeAccountHeaderRenderer': {'accountName': {'runs': [{'text': u'Ann'}]},
                                            'channelHandle': {'runs': [{'text': u'@ann'}]},
                                            'accountPhoto': {'thumbnails': [{'url': 'https://p/a.jpg', 'width': 88}]}}}}}}}]}
        a = ytm.parse_account(rjson.dumps(acc))
        self.assertEqual((a['name'], a['handle']), (u'Ann', u'@ann'))
        self.assertEqual(ytm.parse_account('{"actions":[]}'), None)
        two = {'musicTwoRowItemRenderer': {
            'title': {'runs': [{'text': u'My mix'}]},
            'navigationEndpoint': {'browseEndpoint': {'browseId': 'VLPL1'}}}}
        lib = {'contents': {'singleColumnBrowseResultsRenderer': {'tabs': [{'tabRenderer': {'content': {
            'sectionListRenderer': {'contents': [{'itemSectionRenderer': {'contents': [
                {'gridRenderer': {'items': [two]}}]}}]}}}}]}}}
        shelves, cont = ytm.parse_library(rjson.dumps(lib))
        self.assertEqual(shelves[0]['items'][0]['id'], 'VLPL1')
        self.assertEqual(shelves[0]['items'][0]['kind'], 'playlist')
        self.assertEqual(ytm.parse_playlist_edit('{"status":"STATUS_SUCCEEDED"}'), 1)
        self.assertRaises(ValueError, ytm.parse_playlist_edit, '{"status":"STATUS_FAILED"}')
        self.assertEqual(ytm.parse_playlist_create('{"playlistId":"PL9"}'), 'PL9')


class TestStore(unittest.TestCase):
    def test_library(self):
        path = os.path.join(tempfile.mkdtemp(), 'lib.json')
        s = store.Store(path)
        it = {'kind': 'song', 'id': 'v1', 'title': u'T\u00e9', 'junk': 1}
        self.assertEqual(s.toggle_like(it), 1)
        s.add_history(it)
        s.add_history(it)
        s.add_to_playlist(u'Mix', it)
        s2 = store.Store(path)
        self.assertTrue(s2.liked('v1'))
        self.assertEqual(len(s2.data['history']), 1)
        self.assertEqual(s2.playlist(u'Mix')['items'][0]['title'], u'T\u00e9')
        self.assertFalse('junk' in s2.data['likes'][0])


if __name__ == '__main__':
    unittest.main()
