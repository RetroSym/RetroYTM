# scrobble: ListenBrainz (listenbrainz.org) scrobbling with the user's token
# (Settings). 'playing_now' when a song starts; a listen once half of the
# song or 4 minutes (whichever is less) has played. Listens wait in a queue
# in the library file and are sent again later when the phone is offline.
# Python 2.5 compatible.
import time

import net
import rjson

API = 'https://api.listenbrainz.org/1/submit-listens'
MAX_QUEUE = 500
BATCH = 20
RETRY_SECS = 120


def _secs(dur):
    """u'3:05' -> 185 (0 when unknown)."""
    try:
        n = 0
        for part in (dur or u'').split(u':'):
            n = n * 60 + int(part)
        return n
    except Exception:
        return 0


def artist_of(item):
    a = item.get('artist') or u''
    if not a:
        a = (item.get('sub') or u'').split(u' \u2022 ')[0]
    return a.strip()


def track_metadata(item, version, secs=0):
    info = {'media_player': 'RetroYTM', 'submission_client': 'RetroYTM',
            'submission_client_version': version,
            'music_service': 'music.youtube.com',
            'origin_url': 'https://music.youtube.com/watch?v=' + item['id']}
    if secs:
        info['duration_ms'] = int(secs * 1000)
    return {'artist_name': artist_of(item), 'track_name': item.get('title') or u'',
            'additional_info': info}


def submit_request(token, kind, payload):
    hdr = '\r\n'.join(['Authorization: Token %s' % token,
                       'Content-Type: application/json',
                       'User-Agent: RetroYTM'])
    return (API, hdr, rjson.dumps({'listen_type': kind, 'payload': payload}))


def parse_submit(data):
    """-> 'ok', 'token' (rejected) or 'error'."""
    try:
        d = rjson.loads(data)
    except Exception:
        return 'error'
    if d.get('status') == 'ok':
        return 'ok'
    if d.get('code') == 401:
        return 'token'
    return 'error'


class Scrobbler(object):
    def __init__(self, net_, player, store, version, log=None, now=time.time):
        self.net = net_
        self.player = player
        self.store = store
        self.version = version
        self._log = log
        self.now = now
        self.vid = None          # song being timed
        self.item = None
        self.started = 0         # unix time it started
        self.played = 0.0        # seconds heard
        self.last_pos = None
        self.sent = 0            # listen queued for this play
        self.busy = 0
        self.wait_until = 0
        self.bad_token = None    # the token the server refused
        self.status = u''

    def log(self, s):
        if self._log:
            self._log(s)

    def token(self):
        t = self.store.setting('lb_token') or u''
        t = t.strip().encode('ascii', 'ignore')
        if not isinstance(t, str):
            t = t.decode('ascii')        # Python 3 (PC tests)
        return t

    def queue(self):
        q = self.store.data.get('lb_queue')
        if not isinstance(q, list):
            q = self.store.data['lb_queue'] = []
        return q

    def enabled(self):
        t = self.token()
        return t and t != self.bad_token

    def tick(self):
        pl = self.player
        cur = pl.current()
        playing = pl.state == 'playing'
        if cur is None or cur.get('id') != self.vid:
            self.vid = cur and cur.get('id') or None
            self.item = cur
            self.played = 0.0
            self.last_pos = None
            self.sent = 0
            self.started = 0
        if cur is not None and playing:
            pos = pl.position()
            if self.last_pos is None:
                if not self.started:
                    self.started = int(self.now())
                    self.now_playing(cur)
            else:
                d = pos - self.last_pos
                if 0 < d < 5:            # not a seek
                    self.played += d
                elif pos < 2 and self.last_pos > 10 and self.sent:
                    # repeat one: the same song again
                    self.played = 0.0
                    self.sent = 0
                    self.started = int(self.now())
                    self.now_playing(cur)
            self.last_pos = pos
            if not self.sent:
                total = pl.duration() or _secs(cur.get('dur'))
                need = 240.0
                if total:
                    need = min(240.0, total / 2.0)
                if total >= 30 or not total:
                    if self.played >= need:
                        self.sent = 1
                        self.add_listen(cur, self.started, total)
        self.pump()

    def now_playing(self, item):
        if not self.enabled():
            return
        req = submit_request(self.token(), 'playing_now',
                             [{'track_metadata': track_metadata(item, self.version)}])
        self.net.api(req, parse_submit, self._now_done, 'lb', net.PRI_PREFETCH)

    def _now_done(self, res, err):
        if res == 'token' or (err and '401' in err):
            self._token_bad()

    def add_listen(self, item, when, secs):
        if not self.token():
            return
        q = self.queue()
        q.append({'listened_at': int(when),
                  'track_metadata': track_metadata(item, self.version, secs)})
        del q[:-MAX_QUEUE]
        self.store.save()
        self.wait_until = 0

    def pump(self):
        q = self.queue()
        if self.busy or not q or not self.enabled() or self.now() < self.wait_until:
            return
        batch = q[:BATCH]
        kind = len(batch) == 1 and 'single' or 'import'
        self.busy = 1
        req = submit_request(self.token(), kind, batch)

        def done(res, err, n=len(batch)):
            self.busy = 0
            if res == 'ok':
                del self.queue()[:n]
                self.store.save()
                self.status = u'Sent %d listen(s)' % n
            elif res == 'token' or (err and '401' in err):
                self._token_bad()
            else:
                self.status = u'Not sent yet: %s' % (err or u'server error')
                self.wait_until = self.now() + RETRY_SECS
        self.net.api(req, parse_submit, done, 'lb', net.PRI_PREFETCH)

    def _token_bad(self):
        self.bad_token = self.token()
        self.status = u'ListenBrainz refused the token'
        self.log('listenbrainz: token refused')
