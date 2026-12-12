# ytm: the music service core of RetroYTM. No I/O here: each call builds a
# request (url, headers, body) and a parse_* function turns the JSON answer
# into plain dicts, so the same code runs on the phone (RetroTLS) and on the
# PC (tests). Python 2.5 compatible, also runs on Python 2.7 and 3.
#
# Item dict (every list the UI shows is made of these):
#   kind   'song' | 'video' | 'album' | 'playlist' | 'artist' | 'other'
#   id     videoId (song/video) or browseId (album/playlist/artist)
#   title  unicode
#   sub    unicode, second line (artist, album, year ...)
#   artist unicode (first artist name, may be u'')
#   dur    unicode '3:45' or u''
#   thumb  thumbnail URL (u'' when none)
#   plid   playlistId to play the item in (album/playlist), may be u''
import re

import auth
import rjson

try:
    unicode
except NameError:
    unicode = str

MUSIC = 'https://music.youtube.com/youtubei/v1/'
WWW = 'https://www.youtube.com/youtubei/v1/'

WEB_REMIX = {'clientName': 'WEB_REMIX', 'clientVersion': '1.20251201.01.00',
             'hl': 'en', 'gl': 'US'}
# Player clients, tried in order (the same chain and values as ytm-rs's
# config/clients.json). mode 'hls': an audio-only HLS playlist (whole songs);
# 'direct': a plain AAC URL, checked to serve before use. The phone keeps an
# editable copy in clients.json on the card (see load_clients).
SAFARI_UA = ('Mozilla/5.0 (Macintosh; Intel Mac OS X 15_7_3) AppleWebKit/605.1.15 '
             '(KHTML, like Gecko) Version/26.0 Safari/605.1.15')
DEFAULT_CLIENTS = [
    {'name': 'VISIONOS', 'id': '101', 'version': '1.02', 'mode': 'hls',
     'make': 'Apple', 'model': 'RealityDevice17,1', 'os': 'visionOS',
     'os_version': '26.5.23O471', 'ua': SAFARI_UA},
    {'name': 'IOS_PRODUCER', 'id': '92', 'version': '0.147.945', 'mode': 'direct',
     'make': 'Apple', 'model': 'iPhone16,2', 'os': 'iPhone',
     'os_version': '18.3.2.22D82',
     'ua': 'com.google.ios.youtubeproducer/0.147.945 (iPhone16,2; U; CPU iOS 18_3_2 like Mac OS X;)'},
    {'name': 'ANDROID_VR', 'id': '28', 'version': '1.73.21', 'mode': 'direct',
     'make': 'Pico', 'model': 'A8110', 'os': 'Android', 'os_version': '10',
     'sdk': 29,
     'ua': 'com.google.android.apps.youtube.vr.pico/1.73.21 (Linux; U; Android 10; A8110 Build/QKQ1) gzip'},
]
# The visitor id and WEB_REMIX version from music.youtube.com (see
# session_request); sent with every API call once known.
SESSION = {'visitor': '', 'version': '', 'cookie': ''}   # cookie: never log it
WEB_UA = ('Mozilla/5.0 (X11; Linux x86_64; rv:128.0) Gecko/20100101 '
          'Firefox/128.0')

# search filter params (the "Songs", "Videos", ... chips)
FILTERS = {
    'songs': 'EgWKAQIIAWoMEA4QChADEAQQCRAF',
    'videos': 'EgWKAQIQAWoMEA4QChADEAQQCRAF',
    'albums': 'EgWKAQIYAWoMEA4QChADEAQQCRAF',
    'artists': 'EgWKAQIgAWoMEA4QChADEAQQCRAF',
    'playlists': 'EgeKAQQoAEABagwQDhAKEAMQBBAJEAU%3D',
}

# Field masks: the server sends only these fields (a search answer drops
# from about 200 KB to under 30 KB), which keeps parsing fast on the phone.
_NAV = ('navigationEndpoint(browseEndpoint(browseId,browseEndpointContextSupportedConfigs'
        '.browseEndpointContextMusicConfig.pageType),watchEndpoint(videoId,playlistId),'
        'watchPlaylistEndpoint.playlistId)')
_RUNS = 'runs(text,%s)' % _NAV
_THUMB = 'thumbnail.musicThumbnailRenderer.thumbnail.thumbnails(url,width)'
_RLI = ('musicResponsiveListItemRenderer(flexColumns.musicResponsiveListItemFlexColumnRenderer'
        '.text.%s,fixedColumns.musicResponsiveListItemFixedColumnRenderer.text.runs.text,'
        'playlistItemData.videoId,%s,%s,overlay.musicItemThumbnailOverlayRenderer.content'
        '.musicPlayButtonRenderer.playNavigationEndpoint(watchEndpoint(videoId,playlistId),'
        'watchPlaylistEndpoint.playlistId))') % (_RUNS, _THUMB, _NAV)
_TRI = ('musicTwoRowItemRenderer(title.%s,subtitle.runs.text,thumbnailRenderer.'
        'musicThumbnailRenderer.thumbnail.thumbnails(url,width),%s,'
        'thumbnailOverlay.musicItemThumbnailOverlayRenderer.content.musicPlayButtonRenderer'
        '.playNavigationEndpoint(watchEndpoint(videoId,playlistId),'
        'watchPlaylistEndpoint.playlistId))') % (_RUNS, _NAV)
_SHELF = ('musicShelfRenderer(title.runs.text,contents.%s,'
          'continuations.nextContinuationData.continuation)') % _RLI
_CAR = ('musicCarouselShelfRenderer(header.musicCarouselShelfBasicHeaderRenderer(title.runs.text,'
        'strapline.runs.text),contents(%s,%s))') % (_TRI, _RLI)
_CHIPS = ('header.chipCloudRenderer.chips.chipCloudChipRenderer(text.runs.text,'
          'navigationEndpoint.browseEndpoint(browseId,params))')
_NAVBTN = ('musicNavigationButtonRenderer(buttonText.runs.text,solid.leftStripeColor,'
           'clickCommand.browseEndpoint(browseId,params))')
_GRID = ('gridRenderer(header.gridHeaderRenderer.title.runs.text,items(%s,%s))'
         % (_TRI, _NAVBTN))
MASK_SEARCH = ('contents.tabbedSearchResultsRenderer.tabs.tabRenderer.content.'
               'sectionListRenderer.contents(%s),continuationContents.musicShelfContinuation'
               '(contents.%s,continuations.nextContinuationData.continuation)') % (_SHELF, _RLI)
MASK_FEED = ('contents.singleColumnBrowseResultsRenderer.tabs.tabRenderer.content.'
             'sectionListRenderer(contents(%s,%s,%s),continuations.nextContinuationData.'
             'continuation,' + _CHIPS + '),continuationContents.sectionListContinuation(contents(%s,%s),'
             'continuations.nextContinuationData.continuation)') % (_CAR, _SHELF, _GRID, _CAR, _SHELF)
_HDR = ('musicResponsiveHeaderRenderer(title.runs.text,straplineTextOne.runs.text,'
        'subtitle.runs.text,secondSubtitle.runs.text,%s,'
        'buttons.musicPlayButtonRenderer.playNavigationEndpoint(watchEndpoint(videoId,'
        'playlistId),watchPlaylistEndpoint.playlistId))') % _THUMB
MASK_BROWSE = ('header(musicImmersiveHeaderRenderer(title.runs.text,%s),'
               'musicVisualHeaderRenderer(title.runs.text,foregroundThumbnail.'
               'musicThumbnailRenderer.thumbnail.thumbnails(url,width))),'
               'contents(singleColumnBrowseResultsRenderer.tabs.tabRenderer.content.'
               'sectionListRenderer.contents(%s,%s,%s,musicPlaylistShelfRenderer(contents.%s)),'
               'twoColumnBrowseResultsRenderer(tabs.tabRenderer.content.sectionListRenderer.'
               'contents.%s,secondaryContents.sectionListRenderer.contents(%s,'
               'musicPlaylistShelfRenderer(contents.%s,continuations.nextContinuationData.'
               'continuation))),sectionListRenderer.contents(%s))') % (
    _THUMB, _CAR, _SHELF, _GRID, _RLI, _HDR, _SHELF, _RLI, _CAR)
_PPV = ('playlistPanelVideoRenderer(title.runs.text,longBylineText.runs.text,'
        'lengthText.runs.text,videoId,thumbnail.thumbnails(url,width))')
MASK_NEXT = ('contents.singleColumnMusicWatchNextResultsRenderer.tabbedRenderer.'
             'watchNextTabbedResultsRenderer.tabs.tabRenderer(title,endpoint.browseEndpoint.'
             'browseId,content.musicQueueRenderer.'
             'content.playlistPanelRenderer.contents(%s,playlistPanelVideoWrapperRenderer.'
             'primaryRenderer.%s))') % (_PPV, _PPV)
MASK_SUGGEST = ('contents.searchSuggestionsSectionRenderer.contents.searchSuggestionRenderer.'
                'navigationEndpoint.searchEndpoint.query')
MASK_PLAYER = ('playabilityStatus(status,reason),streamingData(expiresInSeconds,'
               'hlsManifestUrl,adaptiveFormats(itag,url,contentLength,approxDurationMs,'
               'xtags,audioTrack(id,audioIsDefault),loudnessDb)),'
               'playerConfig.audioConfig.loudnessDb,'
               'videoDetails(videoId,title,author,lengthSeconds)')

# itags to try, best first: 140 = AAC-LC 128k in MP4 (what the player wants)
AUDIO_ITAGS = (140,)


class YtmError(Exception):
    pass


def _hdr_text(pairs):
    return '\r\n'.join(['%s: %s' % (k, v) for k, v in pairs])


def music_request(endpoint, body, mask):
    """(url, headers, body) for a music API call (WEB_REMIX client)."""
    b = dict(body)
    client = dict(WEB_REMIX)
    if SESSION['version']:
        client['clientVersion'] = SESSION['version']
    hdr = [('Content-Type', 'application/json'), ('User-Agent', WEB_UA),
           ('Origin', 'https://music.youtube.com')]
    if mask:
        hdr.append(('X-Goog-FieldMask', mask))
    if SESSION['visitor']:
        client['visitorData'] = SESSION['visitor']
        hdr.append(('X-Goog-Visitor-Id', SESSION['visitor']))
    if SESSION.get('cookie'):
        # signed in: the account's cookie and a SAPISIDHASH signature
        hdr.append(('Referer', 'https://music.youtube.com/'))
        hdr.extend(auth.headers(SESSION['cookie']))
    b['context'] = {'client': client}
    return (MUSIC + endpoint + '?prettyPrint=false', _hdr_text(hdr), rjson.dumps(b))


def search_request(query, filt='songs'):
    body = {'query': query}
    if filt and filt in FILTERS:
        body['params'] = FILTERS[filt]
    return music_request('search', body, MASK_SEARCH)


def continuation_request(endpoint, token, mask):
    """Next page of a search result list."""
    url, hdr, body = music_request(endpoint, {}, mask)
    return (url + '&ctoken=' + token + '&continuation=' + token + '&type=next', hdr, body)


def browse_request(browse_id, params=None):
    body = {'browseId': browse_id}
    if params:
        body['params'] = params
    if browse_id in ('FEmusic_home', 'FEmusic_explore', 'FEmusic_charts',
                     'FEmusic_moods_and_genres', 'FEmusic_new_releases'):
        mask = MASK_FEED
    else:
        mask = MASK_BROWSE
    return music_request('browse', body, mask)


def home_request():
    return browse_request('FEmusic_home')


def explore_request():
    return browse_request('FEmusic_explore')


def next_request(video_id=None, playlist_id=None):
    """Up next: the radio queue for a song, or the songs of a playlist
    (playlist_id, optionally starting at video_id)."""
    body = {'isAudioOnly': True, 'enablePersistentPlaylistPanel': True,
            'tunerSettingValue': 'AUTOMIX_SETTING_NORMAL'}
    if video_id:
        body['videoId'] = video_id
    if playlist_id:
        if playlist_id.startswith('VL'):
            playlist_id = playlist_id[2:]
        body['playlistId'] = playlist_id
    else:
        body['playlistId'] = 'RDAMVM' + video_id
        body['params'] = 'wAEB'
    return music_request('next', body, MASK_NEXT)


def session_request():
    """(url, headers, body) of the music.youtube.com page that holds the
    visitor id (GET; consent cookie as ytm-rs sends it)."""
    return ('https://music.youtube.com/',
            _hdr_text([('Cookie', 'SOCS=CAI'), ('User-Agent', SAFARI_UA)]), '')


def _between(text, a, b):
    i = text.find(a)
    if i < 0:
        return ''
    i += len(a)
    j = text.find(b, i)
    if j < 0:
        return ''
    return text[i:j]


def parse_session(html):
    """-> (visitor, version); visitor is '' when the page has none."""
    if not isinstance(html, str):
        html = html.decode('latin-1')
    visitor = _between(html, '"VISITOR_DATA":"', '"').replace('%3D', '=')
    version = _between(html, '"INNERTUBE_CLIENT_VERSION":"', '"')
    if len(visitor) > 2000 or '\\' in visitor:
        visitor = ''
    if len(version) > 40:
        version = ''
    return visitor, version


def load_clients(text):
    """Client list from a clients.json text, or None when it is unusable."""
    try:
        d = rjson.loads(text)
        out = []
        for c in d.get('clients') or []:
            if c.get('enabled') is False:
                continue
            for k in ('name', 'id', 'version', 'ua'):
                if not c.get(k):
                    raise ValueError(k)
            c = dict([(str(k), v) for k, v in c.items()])
            for k in ('name', 'id', 'version', 'ua', 'make', 'model', 'os',
                      'os_version', 'mode'):
                if k in c:
                    c[k] = str(c[k])
            c.setdefault('mode', 'hls')
            out.append(c)
        return out or None
    except Exception:
        return None


def clients_json():
    """The default clients.json text (written to the card on first use)."""
    return rjson.dumps({'version': 1, 'clients': DEFAULT_CLIENTS})


def player_request(video_id, client=None, visitor=None):
    """Stream data for a video as one of the player clients."""
    c = client or DEFAULT_CLIENTS[-1]
    if visitor is None:
        visitor = SESSION['visitor']
    ctx = {'clientName': c['name'], 'clientVersion': c['version'],
           'userAgent': c['ua'], 'hl': 'en', 'gl': 'US',
           'deviceMake': c.get('make') or 'Apple', 'deviceModel': c.get('model', ''),
           'osName': c.get('os', ''), 'osVersion': c.get('os_version', '')}
    if visitor:
        ctx['visitorData'] = visitor
    if c.get('sdk'):
        ctx['androidSdkVersion'] = c['sdk']
    b = {'context': {'client': ctx}, 'videoId': video_id,
         'contentCheckOk': True, 'racyCheckOk': True}
    hdr = [('Content-Type', 'application/json'), ('User-Agent', c['ua']),
           ('X-YouTube-Client-Name', c['id']), ('X-YouTube-Client-Version', c['version']),
           ('Origin', 'https://www.youtube.com'), ('X-Goog-FieldMask', MASK_PLAYER)]
    if visitor:
        hdr.append(('X-Goog-Visitor-Id', visitor))
    return (WWW + 'player?prettyPrint=false', _hdr_text(hdr), rjson.dumps(b))


def stream_headers(ua=None):
    """Headers for the GETs of a stream URL, playlist or segment."""
    return 'User-Agent: ' + (ua or DEFAULT_CLIENTS[-1]['ua'])


def hls_audio_playlist(master, group='234', track=None):
    """URI of the audio rendition in GROUP-ID group of an HLS master
    playlist: the one of audio track id track when there are dubs."""
    g = 'GROUP-ID="%s"' % group
    found = []
    for line in master.splitlines():
        if (line.startswith('#EXT-X-MEDIA:') and 'TYPE=AUDIO' in line and g in line
                and 'URI="' in line):
            found.append(line)
    if not found:
        return None
    line = found[0]
    if track:
        w = 'YT-EXT-AUDIO-CONTENT-ID="%s"' % track
        for l in found:
            if w in l:
                line = l
                break
    uri = line[line.index('URI="') + 5:]
    return uri[:uri.index('"')]


def hls_segments(media, base=''):
    """-> ([(start_seconds, url)], total_seconds) of a media playlist."""
    out = []
    at = 0.0
    dur = 0.0
    for line in media.splitlines():
        line = line.strip()
        if line.startswith('#EXTINF:'):
            try:
                dur = float(line[8:].split(',')[0])
            except ValueError:
                dur = 0.0
        elif line and not line.startswith('#'):
            if '://' not in line and base:
                line = base[:base.rindex('/') + 1] + line
            out.append((at, line))
            at += dur
            dur = 0.0
    return out, at


# ------------------------------------------------------------------ parsing

def _get(d, *path):
    for p in path:
        if d is None:
            return None
        if isinstance(p, int):
            if isinstance(d, list) and -len(d) <= p < len(d):
                d = d[p]
            else:
                return None
        else:
            if isinstance(d, dict):
                d = d.get(p)
            else:
                return None
    return d


def runs_text(t):
    if not t:
        return u''
    if 'simpleText' in t:
        return t['simpleText']
    out = []
    for r in t.get('runs') or []:
        out.append(r.get('text') or u'')
    return u''.join(out)


_DUR = re.compile(u'^[0-9]{1,2}(:[0-9]{2}){1,2}$')
_SEP = u' \u2022 '


def thumb_url(thumbs, size=120):
    """Best URL for a square thumbnail of about size pixels."""
    if not thumbs:
        return u''
    best = None
    for t in thumbs:
        if best is None or (t.get('width') or 0) < (best.get('width') or 0):
            best = t
    url = best.get('url') or u''
    if url.startswith(u'//'):
        url = u'https:' + url
    if u'googleusercontent.com' in url:
        i = url.find(u'=w')
        if i < 0:
            i = url.find(u'=s')
        if i > 0:
            url = url[:i]
        return url + u'=w%d-h%d-l90-rj' % (size, size)
    m = re.search(u'i\\.ytimg\\.com/vi/([^/]+)/', url)
    if m:
        name = size > 160 and u'hqdefault.jpg' or u'mqdefault.jpg'
        return u'https://i.ytimg.com/vi/%s/%s' % (m.group(1), name)
    return url


def _endpoint(nav):
    """(kind, id, playlist id) from a navigationEndpoint dict."""
    if not nav:
        return None, None, None
    w = nav.get('watchEndpoint')
    if w and w.get('videoId'):
        return 'song', w.get('videoId'), w.get('playlistId')
    wp = nav.get('watchPlaylistEndpoint')
    if wp and wp.get('playlistId'):
        return 'playlist', None, wp.get('playlistId')
    b = nav.get('browseEndpoint')
    if b and b.get('browseId'):
        pt = _get(b, 'browseEndpointContextSupportedConfigs',
                  'browseEndpointContextMusicConfig', 'pageType') or u''
        bid = b['browseId']
        kind = 'other'
        if u'ALBUM' in pt or bid.startswith(u'MPRE'):
            kind = 'album'
        elif u'ARTIST' in pt or u'USER_CHANNEL' in pt or bid.startswith(u'UC'):
            kind = 'artist'
        elif u'PLAYLIST' in pt or bid.startswith(u'VL'):
            kind = 'playlist'
        return kind, bid, None
    return None, None, None


def _new_item():
    return {'kind': 'other', 'id': u'', 'title': u'', 'sub': u'', 'artist': u'',
            'dur': u'', 'thumb': u'', 'plid': u''}


_TYPE_WORDS = (u'Song', u'Video', u'Album', u'Single', u'EP', u'Playlist',
               u'Artist', u'Episode', u'Podcast')


def _clean_sub(parts):
    """Drops a leading type word ('Song', 'Video') from the subtitle parts."""
    if len(parts) > 1 and parts[0] in _TYPE_WORDS:
        return parts[1:], parts[0]
    return parts, None


def parse_rli(r):
    """musicResponsiveListItemRenderer -> item (or None)."""
    it = _new_item()
    cols = r.get('flexColumns') or []
    texts = []
    for c in cols:
        texts.append(_get(c, 'musicResponsiveListItemFlexColumnRenderer', 'text') or {})
    if not texts:
        return None
    it['title'] = runs_text(texts[0])
    first = _get(texts[0], 'runs', 0) or {}
    kind, ident, plid = _endpoint(first.get('navigationEndpoint'))
    vid = _get(r, 'playlistItemData', 'videoId')
    if vid:
        kind, ident = 'song', vid
    if not ident:
        k2, i2, p2 = _endpoint(r.get('navigationEndpoint'))
        if i2 or p2:
            kind, ident, plid = k2, i2, p2
    play = _get(r, 'overlay', 'musicItemThumbnailOverlayRenderer', 'content',
                'musicPlayButtonRenderer', 'playNavigationEndpoint')
    pk, pi, pp = _endpoint(play)
    if not ident and pi:
        kind, ident = 'song', pi
    if pp and not plid:
        plid = pp
    # second column: artist(s) . album . duration (search: "Song . artist ...")
    parts = []
    artist = u''
    if len(texts) > 1:
        runs = texts[1].get('runs') or []
        cur = u''
        for run in runs:
            t = run.get('text') or u''
            if t == _SEP:
                parts.append(cur)
                cur = u''
                continue
            cur = cur + t
            if not artist:
                k3, i3, p3 = _endpoint(run.get('navigationEndpoint'))
                if k3 == 'artist':
                    artist = t
        if cur:
            parts.append(cur)
    parts, typeword = _clean_sub(parts)
    if typeword == u'Video' and kind == 'song':
        kind = 'video'
    if parts and _DUR.match(parts[-1]):
        it['dur'] = parts[-1]
        parts = parts[:-1]
    fixed = _get(r, 'fixedColumns', 0, 'musicResponsiveListItemFixedColumnRenderer', 'text')
    if fixed and not it['dur']:
        ft = runs_text(fixed)
        if _DUR.match(ft):
            it['dur'] = ft
    if not artist and parts and kind in ('song', 'video'):
        artist = parts[0]
    it['sub'] = _SEP.join([p for p in parts if p])
    it['artist'] = artist
    it['kind'] = kind or 'other'
    it['id'] = ident or u''
    it['plid'] = plid or u''
    it['thumb'] = thumb_url(_get(r, 'thumbnail', 'musicThumbnailRenderer', 'thumbnail', 'thumbnails'))
    if not it['title'] or not (it['id'] or it['plid']):
        return None
    return it


def parse_tri(r):
    """musicTwoRowItemRenderer -> item (or None)."""
    it = _new_item()
    it['title'] = runs_text(r.get('title'))
    kind, ident, plid = _endpoint(r.get('navigationEndpoint'))
    if not ident:
        kind, ident, plid = _endpoint(_get(r, 'title', 'runs', 0, 'navigationEndpoint'))
    pk, pi, pp = _endpoint(_get(r, 'thumbnailOverlay', 'musicItemThumbnailOverlayRenderer',
                                'content', 'musicPlayButtonRenderer', 'playNavigationEndpoint'))
    if pp and not plid:
        plid = pp
    sub = runs_text(r.get('subtitle'))
    parts, typeword = _clean_sub(sub.split(_SEP))
    if typeword == u'Video' and kind == 'song':
        kind = 'video'
    it['sub'] = _SEP.join(parts)
    if kind in ('song', 'video') and parts:
        it['artist'] = parts[0]
    it['kind'] = kind or 'other'
    it['id'] = ident or u''
    it['plid'] = plid or u''
    it['thumb'] = thumb_url(_get(r, 'thumbnailRenderer', 'musicThumbnailRenderer',
                                 'thumbnail', 'thumbnails'))
    if not it['title'] or not (it['id'] or it['plid']):
        return None
    return it


def parse_ppv(r):
    """playlistPanelVideoRenderer (queue entry) -> song item."""
    it = _new_item()
    it['kind'] = 'song'
    it['id'] = r.get('videoId') or u''
    it['title'] = runs_text(r.get('title'))
    by = runs_text(r.get('longBylineText'))
    parts = by.split(_SEP)
    it['artist'] = parts[0]
    # drop "1.2B views" / "19M likes" noise
    keep = []
    for p in parts:
        if p.endswith(u' views') or p.endswith(u' likes') or p.endswith(u' plays'):
            continue
        keep.append(p)
    it['sub'] = _SEP.join(keep)
    it['dur'] = runs_text(r.get('lengthText'))
    it['thumb'] = thumb_url(_get(r, 'thumbnail', 'thumbnails'))
    if not it['id']:
        return None
    return it


def _items_of(contents):
    out = []
    for c in contents or []:
        it = None
        if 'musicResponsiveListItemRenderer' in c:
            it = parse_rli(c['musicResponsiveListItemRenderer'])
        elif 'musicTwoRowItemRenderer' in c:
            it = parse_tri(c['musicTwoRowItemRenderer'])
        elif 'playlistPanelVideoRenderer' in c:
            it = parse_ppv(c['playlistPanelVideoRenderer'])
        elif 'playlistPanelVideoWrapperRenderer' in c:
            p = _get(c, 'playlistPanelVideoWrapperRenderer', 'primaryRenderer',
                     'playlistPanelVideoRenderer')
            if p:
                it = parse_ppv(p)
        elif 'musicNavigationButtonRenderer' in c:
            r = c['musicNavigationButtonRenderer']
            b = _get(r, 'clickCommand', 'browseEndpoint') or {}
            if b.get('browseId'):
                it = _new_item()
                it['kind'] = 'mood'
                it['id'] = b['browseId']
                it['params'] = b.get('params') or u''
                it['title'] = runs_text(r.get('buttonText'))
                it['color'] = (_get(r, 'solid', 'leftStripeColor') or 0) & 0xFFFFFF
        if it:
            out.append(it)
    return out


def _shelves_of(sections):
    """List of {'title', 'items', 'style', 'cont'} from sectionList contents."""
    out = []
    for s in sections or []:
        if 'musicCarouselShelfRenderer' in s:
            r = s['musicCarouselShelfRenderer']
            title = runs_text(_get(r, 'header', 'musicCarouselShelfBasicHeaderRenderer', 'title'))
            strap = runs_text(_get(r, 'header', 'musicCarouselShelfBasicHeaderRenderer',
                                   'strapline'))
            items = _items_of(r.get('contents'))
            style = 'row'
            if items and 'musicResponsiveListItemRenderer' in (r.get('contents') or [{}])[0]:
                style = 'list'
            if items:
                out.append({'title': title, 'items': items, 'style': style, 'cont': None,
                            'strap': strap})
        elif 'musicShelfRenderer' in s:
            r = s['musicShelfRenderer']
            items = _items_of(r.get('contents'))
            if items:
                out.append({'title': runs_text(r.get('title')), 'items': items, 'style': 'list',
                            'cont': _get(r, 'continuations', 0, 'nextContinuationData',
                                         'continuation')})
        elif 'musicPlaylistShelfRenderer' in s:
            r = s['musicPlaylistShelfRenderer']
            items = _items_of(r.get('contents'))
            if items:
                out.append({'title': u'', 'items': items, 'style': 'list',
                            'cont': _get(r, 'continuations', 0, 'nextContinuationData',
                                         'continuation')})
        elif 'gridRenderer' in s:
            r = s['gridRenderer']
            items = _items_of(r.get('items'))
            if items:
                out.append({'title': runs_text(_get(r, 'header', 'gridHeaderRenderer', 'title')),
                            'items': items, 'style': 'row', 'cont': None})
    return out


def _load(data):
    if isinstance(data, dict):
        return data
    try:
        return rjson.loads(data)
    except ValueError:
        raise YtmError('bad answer from the server')


def parse_search(data):
    """-> (items, continuation token or None)."""
    d = _load(data)
    cc = _get(d, 'continuationContents', 'musicShelfContinuation')
    if cc:
        return _items_of(cc.get('contents')), _get(cc, 'continuations', 0,
                                                   'nextContinuationData', 'continuation')
    tabs = _get(d, 'contents', 'tabbedSearchResultsRenderer', 'tabs') or []
    items = []
    cont = None
    for t in tabs:
        secs = _get(t, 'tabRenderer', 'content', 'sectionListRenderer', 'contents')
        for sh in _shelves_of(secs):
            items.extend(sh['items'])
            if sh['cont'] and not cont:
                cont = sh['cont']
        if items:
            break
    return items, cont


def parse_feed(data):
    """Home / Explore -> (shelves, continuation token or None)."""
    d = _load(data)
    cc = _get(d, 'continuationContents', 'sectionListContinuation')
    if cc:
        return _shelves_of(cc.get('contents')), _get(cc, 'continuations', 0,
                                                     'nextContinuationData', 'continuation')
    tabs = _get(d, 'contents', 'singleColumnBrowseResultsRenderer', 'tabs') or []
    shelves = []
    cont = None
    for t in tabs:
        sl = _get(t, 'tabRenderer', 'content', 'sectionListRenderer')
        if sl:
            shelves.extend(_shelves_of(sl.get('contents')))
            cont = cont or _get(sl, 'continuations', 0, 'nextContinuationData', 'continuation')
    return shelves, cont


def parse_home(data):
    """Home (or its next page) -> {'shelves', 'cont', 'chips'}; chips are
    mood items (title, id FEmusic_home, params)."""
    d = _load(data)
    shelves, cont = parse_feed(d)
    chips = []
    for t in _get(d, 'contents', 'singleColumnBrowseResultsRenderer', 'tabs') or []:
        for c in _get(t, 'tabRenderer', 'content', 'sectionListRenderer', 'header',
                      'chipCloudRenderer', 'chips') or []:
            r = c.get('chipCloudChipRenderer') or {}
            b = _get(r, 'navigationEndpoint', 'browseEndpoint') or {}
            if b.get('browseId'):
                it = _new_item()
                it['kind'] = 'chip'
                it['id'] = b['browseId']
                it['params'] = b.get('params') or u''
                it['title'] = runs_text(r.get('text'))
                chips.append(it)
    return {'shelves': shelves, 'cont': cont, 'chips': chips}


def home_more_request(token):
    return continuation_request('browse', token, MASK_FEED)


def suggest_request(text):
    return music_request('music/get_search_suggestions', {'input': text}, MASK_SUGGEST)


def parse_suggest(data):
    """-> list of suggested queries."""
    d = _load(data)
    out = []
    for sec in _get(d, 'contents') or []:
        for c in _get(sec, 'searchSuggestionsSectionRenderer', 'contents') or []:
            q = _get(c, 'searchSuggestionRenderer', 'navigationEndpoint', 'searchEndpoint',
                     'query')
            if q and q not in out:
                out.append(q)
    return out


def lyrics_request(title, artist, album=u'', secs=0):
    """LRCLIB lookup (lrclib.net, free, no key)."""
    q = [('track_name', title), ('artist_name', (artist or u'').split(u',')[0].strip())]
    if album:
        q.append(('album_name', album))
    if secs:
        q.append(('duration', u'%d' % secs))
    return ('https://lrclib.net/api/get?' + _qs(q), _hdr_text([('User-Agent', LRCLIB_UA)]), '')


def lyrics_search_request(title, artist):
    q = [('q', u'%s %s' % (title, (artist or u'').split(u',')[0].strip()))]
    return ('https://lrclib.net/api/search?' + _qs(q), _hdr_text([('User-Agent', LRCLIB_UA)]), '')


LRCLIB_UA = 'RetroYTM (github.com/manojanasuri16/RetroYTM)'


def _qs(pairs):
    out = []
    for k, v in pairs:
        if isinstance(v, unicode):
            v = v.encode('utf-8')
        e = []
        for ch in v:
            o = isinstance(ch, int) and ch or ord(ch)
            c = chr(o)
            if o < 128 and (c.isalnum() or c in '-_.~'):
                e.append(c)
            else:
                e.append('%%%02X' % o)
        out.append('%s=%s' % (k, ''.join(e)))
    return '&'.join(out)


def parse_lyrics(data):
    """LRCLIB answer (one object, or a search list) -> {'synced', 'lines':
    [(ms, text)]} or None when there are none."""
    d = _load(data)
    if isinstance(d, list):
        pick = None
        for x in d:
            if x.get('syncedLyrics'):
                pick = x
                break
        if pick is None and d:
            pick = d[0]
        d = pick
    if not d:
        return None
    synced = d.get('syncedLyrics') or u''
    lines = []
    if synced:
        for l in synced.split(u'\n'):
            if not l.startswith(u'[') or u']' not in l:
                continue
            ts, txt = l[1:].split(u']', 1)
            if u':' not in ts:
                continue
            m, sec = ts.split(u':', 1)
            try:
                lines.append((int((int(m) * 60 + float(sec)) * 1000), txt.strip()))
            except ValueError:
                continue
        if lines:
            return {'synced': 1, 'lines': lines}
    plain = d.get('plainLyrics') or u''
    if plain:
        return {'synced': 0, 'lines': [(0, l.strip()) for l in plain.split(u'\n')]}
    return None


def parse_browse(data):
    """Album / playlist / artist page -> dict with title, sub, thumb, plid,
    shelves (the first 'list' shelf holds the tracks)."""
    d = _load(data)
    page = {'title': u'', 'sub': u'', 'thumb': u'', 'plid': u'', 'shelves': []}
    h = _get(d, 'header', 'musicImmersiveHeaderRenderer')
    if h:
        page['title'] = runs_text(h.get('title'))
        page['thumb'] = thumb_url(_get(h, 'thumbnail', 'musicThumbnailRenderer',
                                       'thumbnail', 'thumbnails'), 226)
    h = _get(d, 'header', 'musicVisualHeaderRenderer')
    if h:
        page['title'] = runs_text(h.get('title'))
        page['thumb'] = thumb_url(_get(h, 'foregroundThumbnail', 'musicThumbnailRenderer',
                                       'thumbnail', 'thumbnails'), 226)
    two = _get(d, 'contents', 'twoColumnBrowseResultsRenderer')
    if two:
        for t in two.get('tabs') or []:
            for c in _get(t, 'tabRenderer', 'content', 'sectionListRenderer', 'contents') or []:
                r = c.get('musicResponsiveHeaderRenderer')
                if not r:
                    continue
                page['title'] = runs_text(r.get('title'))
                subs = [runs_text(r.get('straplineTextOne')), runs_text(r.get('subtitle'))]
                page['sub'] = _SEP.join([s for s in subs if s])
                page['thumb'] = thumb_url(_get(r, 'thumbnail', 'musicThumbnailRenderer',
                                               'thumbnail', 'thumbnails'), 226)
                for b in r.get('buttons') or []:
                    k, i, p = _endpoint(_get(b, 'musicPlayButtonRenderer', 'playNavigationEndpoint'))
                    if p:
                        page['plid'] = p
        page['shelves'] = _shelves_of(_get(two, 'secondaryContents', 'sectionListRenderer',
                                           'contents'))
    sl = _get(d, 'contents', 'sectionListRenderer', 'contents')
    if sl:
        page['shelves'].extend(_shelves_of(sl))      # a song's Related page
    one = _get(d, 'contents', 'singleColumnBrowseResultsRenderer', 'tabs')
    if one:
        for t in one:
            page['shelves'].extend(_shelves_of(_get(t, 'tabRenderer', 'content',
                                                    'sectionListRenderer', 'contents')))
    # album tracks carry no artwork of their own: use the album's
    for sh in page['shelves']:
        for it in sh['items']:
            if not it['thumb']:
                it['thumb'] = page['thumb'] and re.sub(u'=w226-h226', u'=w120-h120',
                                                       page['thumb']) or u''
            if not it['plid'] and page['plid'] and it['kind'] in ('song', 'video'):
                it['plid'] = page['plid']
    if not page['plid']:
        for sh in page['shelves']:
            for it in sh['items']:
                if it['plid'] and it['kind'] in ('song', 'video'):
                    page['plid'] = it['plid']
                    break
            if page['plid']:
                break
    return page


def parse_next_full(data):
    """-> {'items', 'related', 'lyrics'}: the queue and the browse ids of
    the song's Related and Lyrics tabs (u'' when missing)."""
    d = _load(data)
    out = {'items': parse_next(d), 'related': u'', 'lyrics': u''}
    tabs = _get(d, 'contents', 'singleColumnMusicWatchNextResultsRenderer', 'tabbedRenderer',
                'watchNextTabbedResultsRenderer', 'tabs') or []
    for t in tabs:
        bid = _get(t, 'tabRenderer', 'endpoint', 'browseEndpoint', 'browseId') or u''
        if bid.startswith(u'MPTR'):
            out['related'] = bid
        elif bid.startswith(u'MPLY'):
            out['lyrics'] = bid
    return out


def parse_next(data):
    """-> list of song items (the queue, the current song first)."""
    d = _load(data)
    tabs = _get(d, 'contents', 'singleColumnMusicWatchNextResultsRenderer', 'tabbedRenderer',
                'watchNextTabbedResultsRenderer', 'tabs') or []
    for t in tabs:
        c = _get(t, 'tabRenderer', 'content', 'musicQueueRenderer', 'content',
                 'playlistPanelRenderer', 'contents')
        if c:
            return _items_of(c)
    return []


def _is_original(xtags):
    """xtags (URL-safe base64 of a protobuf) holds acont=original for the
    original audio track of a video that also has dubs."""
    import base64
    try:
        t = str(xtags).rstrip('=')
        raw = base64.urlsafe_b64decode(t + '=' * (-len(t) % 4))
    except Exception:
        return 0
    if not isinstance(raw, str):
        raw = raw.decode('latin-1')
    return '\x05acont\x12\x08original' in raw


def audio_format(fmts, itag):
    """The format with itag in the video's own language (a dubbed video
    lists each itag once per language)."""
    same = [f for f in fmts if f.get('itag') == itag]
    for f in same:
        if f.get('xtags') and _is_original(f['xtags']):
            return f
    for f in same:
        if (f.get('audioTrack') or {}).get('audioIsDefault') is True:
            return f
    if same:
        return same[0]
    return None


def parse_player(data):
    """-> {'status', 'reason', 'url', 'length', 'duration_ms', 'expires',
    'title', 'author', 'hls', 'track'}; url is u'' when there is no direct
    AAC stream, hls the HLS master playlist URL (or u'')."""
    d = _load(data)
    st = d.get('playabilityStatus') or {}
    out = {'status': st.get('status') or u'?', 'reason': st.get('reason') or u'',
           'url': u'', 'length': 0, 'duration_ms': 0, 'expires': 0,
           'title': _get(d, 'videoDetails', 'title') or u'',
           'author': _get(d, 'videoDetails', 'author') or u'', 'itag': 0,
           'hls': u'', 'track': None, 'loudness': None}
    sd = d.get('streamingData') or {}
    ld = _get(d, 'playerConfig', 'audioConfig', 'loudnessDb')
    if isinstance(ld, (int, float)):
        out['loudness'] = float(ld)
    try:
        out['expires'] = int(sd.get('expiresInSeconds') or 0)
    except ValueError:
        pass
    if out['status'] == u'OK':
        out['hls'] = sd.get('hlsManifestUrl') or u''
    fmts = sd.get('adaptiveFormats') or []
    for want in AUDIO_ITAGS:
        f = audio_format(fmts, want)
        if f is None:
            continue
        out['track'] = (f.get('audioTrack') or {}).get('id')
        try:
            out['duration_ms'] = int(f.get('approxDurationMs') or 0)
            out['length'] = int(f.get('contentLength') or 0)
        except ValueError:
            pass
        if f.get('url'):
            out['url'] = f['url']
            out['itag'] = want
        break
    if out['status'] == u'OK' and not out['url'] and not out['hls']:
        out['reason'] = u'no playable audio stream'
    return out


def dur_seconds(text):
    """'3:45' -> 225, '' -> 0."""
    n = 0
    for p in (text or u'').split(u':'):
        try:
            n = n * 60 + int(p)
        except ValueError:
            return 0
    return n


# ------------------------------------------------------------ account
# (only with a cookie: see auth.py)
LIBRARY = (('playlists', u'Playlists', 'FEmusic_liked_playlists'),
           ('albums', u'Albums', 'FEmusic_liked_albums'),
           ('artists', u'Artists', 'FEmusic_library_corpus_artists'),
           ('songs', u'Songs', 'FEmusic_liked_videos'))
LIKED_MUSIC = u'VLLM'


def signed_in():
    return bool(SESSION.get('cookie'))


def _find(d, key, depth=0):
    """First value of key anywhere in d."""
    if depth > 30:
        return None
    if isinstance(d, dict):
        if key in d:
            return d[key]
        vals = d.values()
    elif isinstance(d, list):
        vals = d
    else:
        return None
    for v in vals:
        r = _find(v, key, depth + 1)
        if r is not None:
            return r
    return None


def _sections(d, out, depth=0):
    """Every grid / shelf in the answer, in order (library pages nest them
    differently from page to page)."""
    if depth > 30:
        return out
    if isinstance(d, dict):
        for k in ('gridRenderer', 'musicShelfRenderer', 'musicPlaylistShelfRenderer',
                  'musicCarouselShelfRenderer'):
            if k in d:
                out.append({k: d[k]})
                return out
        for k in d.keys():
            _sections(d[k], out, depth + 1)
    elif isinstance(d, list):
        for v in d:
            _sections(v, out, depth + 1)
    return out


def account_request():
    return music_request('account/account_menu',
                         {'deviceTheme': 'DEVICE_THEME_SELECTED',
                          'userInterfaceTheme': 'USER_INTERFACE_THEME_DARK'}, '')


def parse_account(data):
    """-> {'name', 'handle', 'photo'} or None when the cookie is not
    signed in (expired, signed out in the browser)."""
    d = _load(data)
    h = _find(d, 'activeAccountHeaderRenderer')
    if not h:
        return None
    return {'name': runs_text(h.get('accountName')),
            'handle': runs_text(h.get('channelHandle')),
            'photo': thumb_url(_get(h, 'accountPhoto', 'thumbnails'), 96)}


def library_request(browse_id):
    return music_request('browse', {'browseId': browse_id}, '')


def parse_library(data):
    """Library page -> (shelves, continuation or None)."""
    d = _load(data)
    shelves = _shelves_of(_sections(d.get('contents'), []))
    cont = _find(d.get('contents'), 'nextContinuationData')
    return shelves, cont and cont.get('continuation') or None


def rate_request(vid, rating):
    """rating 'like', 'dislike' or 'none'."""
    ep = {'like': 'like/like', 'dislike': 'like/dislike'}.get(rating, 'like/removelike')
    return music_request(ep, {'target': {'videoId': vid}}, '')


def parse_ok(data):
    _load(data)
    return 1


def playlist_add_request(plid, vid):
    if plid.startswith('VL'):
        plid = plid[2:]
    return music_request('browse/edit_playlist',
                         {'playlistId': plid,
                          'actions': [{'action': 'ACTION_ADD_VIDEO', 'addedVideoId': vid}]}, '')


def parse_playlist_edit(data):
    d = _load(data)
    st = d.get('status') or u''
    if u'SUCCEEDED' not in st:
        raise ValueError('playlist edit refused: %s' % st)
    return 1


def playlist_create_request(title, vid=None):
    body = {'title': title, 'description': u'', 'privacyStatus': 'PRIVATE'}
    if vid:
        body['videoIds'] = [vid]
    return music_request('playlist/create', body, '')


def parse_playlist_create(data):
    d = _load(data)
    pid = d.get('playlistId')
    if not pid:
        raise ValueError('no playlist id')
    return pid
