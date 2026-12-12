# player: queue, song download (ranged chunks -> ADTS file on the card),
# playback through an audio backend (audio.Sound on the phone, a fake clock
# in the PC tests), next/prev/seek, a song cache and a prefetch of the next
# song. Everything runs on the UI thread from tick(). Python 2.5 compatible.
import os
import random
import time

import adts
import net
import localmusic
import store as store_mod
import ytm

CHUNK = 262144          # bytes per ranged GET (about 16 s of 128k AAC)
START_SECS = 20.0       # start playing once this much audio is converted
MAX_CACHE = 40          # songs kept on the card
MAX_RETRY = 2
SESSION_AGE = 6 * 3600  # the visitor id is fetched again after this
FRESH_SESSION = 600     # a session this new is not refetched after a failure


def _now():
    return time.time()


def _read(job):
    """The body of a finished job (and its temp file removed), or None."""
    try:
        f = open(job.path, 'rb')
        data = f.read()
        f.close()
        os.remove(job.path)
        return data
    except Exception:
        return None


def _text(data):
    if not isinstance(data, str):
        data = data.decode('latin-1')
    return data


class Streams(object):
    """The visitor session and the player client chain (as in ytm-rs): the
    visitor id comes from music.youtube.com and is kept for SESSION_AGE; the
    clients come from clients.json on the card (written with the defaults on
    first use, so they can be changed without a new release)."""

    def __init__(self, net_, store=None, clients_path=None, log=None):
        self.net = net_
        self.store = store
        self.path = clients_path
        self._log = log
        self.waiting = []
        self.fetching = 0
        self.at = 0
        s = store is not None and store.setting('session') or None
        if s and s.get('visitor') and _now() - s.get('at', 0) < SESSION_AGE:
            ytm.SESSION['visitor'] = str(s['visitor'])
            ytm.SESSION['version'] = str(s.get('version') or '')
            self.at = s.get('at', 0)

    def log(self, t):
        if self._log:
            self._log(t)

    def clients(self):
        if self.path:
            try:
                f = open(self.path, 'rb')
                text = f.read()
                f.close()
                c = ytm.load_clients(_text(text))
                if c:
                    return c
                self.log('clients.json is not usable, using the built-in clients')
            except IOError:
                try:
                    f = open(self.path, 'w')
                    f.write(ytm.clients_json())
                    f.close()
                except Exception:
                    pass
        return [dict(c) for c in ytm.DEFAULT_CLIENTS]

    def fresh(self):
        return ytm.SESSION['visitor'] and _now() - self.at < SESSION_AGE

    def young(self):
        return self.fresh() and _now() - self.at < FRESH_SESSION

    def reset(self):
        self.at = 0

    def warm(self):
        """Fetches the session in the background (at start)."""
        self.session(None, net.PRI_SONG)

    def session(self, cb, pri=net.PRI_UI):
        """Calls cb() once there is a session (or fetching it failed)."""
        if self.fresh():
            if cb:
                cb()
            return
        if cb:
            self.waiting.append(cb)
        if self.fetching:
            return
        self.fetching = 1
        self.net.api(ytm.session_request(), ytm.parse_session, self._got, 'session', pri)

    def _got(self, res, err):
        self.fetching = 0
        if res and res[0]:
            ytm.SESSION['visitor'] = res[0]
            if res[1]:
                ytm.SESSION['version'] = res[1]
            self.at = _now()
            if self.store is not None:
                self.store.set_setting('session', {'visitor': res[0], 'version': res[1],
                                                   'at': int(self.at)})
        else:
            self.log('no visitor session: %s' % (err or 'not in the page'))
        w = self.waiting
        self.waiting = []
        for cb in w:
            try:
                cb()
            except Exception:
                self.log('session callback failed: %s' % net._exc())


class Download(object):
    """Fetches one song into path as ADTS: the player clients are tried in
    order; an HLS client gives the whole song as packed-audio segments, a
    direct client a plain URL read in ranged chunks (converted from MP4)."""

    def __init__(self, owner, item, path, pri):
        self.owner = owner
        self.net = owner.net
        self.streams = owner.streams
        self.item = item
        self.vid = item['id']
        self.path = path
        self.pri = pri
        self.api_pri = pri == net.PRI_PREFETCH and pri or net.PRI_UI
        self.tag = 'dl:' + self.vid
        self.conv = adts.Converter()
        self.url = None
        self.mode = None             # 'hls' or 'direct' once resolved
        self.client = None
        self.ua = None
        self.length = 0
        self.pos = 0
        self.segs = []
        self.si = 0                  # next segment
        self.on_alt = 0              # segments come from the fallback server
        self.frames = 0
        self.rate = 0
        self.total = 0.0
        self.state = 'resolving'     # resolving, loading, done, error
        self.partial = 0             # the server refused the rest of the file
        self.error = ''
        self.retries = 0
        self.dur_ms = 0
        self.loudness = None
        self.errs = []
        self.ci = -1
        self.second_try = 0
        f = open(path, 'wb')
        f.close()
        self.streams.session(self._chain, self.api_pri)

    def seconds(self):
        if self.mode == 'hls':
            if self.rate:
                return self.frames * 1024.0 / self.rate
            return 0.0
        return self.conv.seconds()

    def total_seconds(self):
        if self.dur_ms:
            return self.dur_ms / 1000.0
        if self.total:
            return self.total
        return ytm.dur_seconds(self.item.get('dur'))

    def progress(self):
        """0..1 of the download, None when unknown."""
        if self.mode == 'hls' and self.segs:
            return self.si / float(len(self.segs))
        if self.length:
            return self.pos / float(self.length)
        return None

    def cancel(self):
        if self.state not in ('done', 'error'):
            self.state = 'error'
            self.error = 'cancelled'
        self.net.cancel(self.tag)

    def _fail(self, text):
        self.state = 'error'
        self.error = text
        self.owner.log('download %s failed: %s' % (self.vid, text))
        self.owner.changed()

    # ---------------------------------------------------------- client chain
    def _chain(self):
        if self.state == 'error':
            return
        self.clients = self.streams.clients()
        self.ci = -1
        self.errs = []
        self._try_next()

    def _try_next(self, why=None):
        if self.state == 'error':
            return
        if why is not None:
            self.errs.append(u'%s: %s' % (self.client['name'], why))
            self.owner.log('%s %s' % (self.vid, self.errs[-1]))
        self.ci += 1
        if self.ci >= len(self.clients):
            if not self.second_try and not self.streams.young():
                # a stale visitor id is the usual cause: once with a new one
                self.second_try = 1
                self.streams.reset()
                self.streams.session(self._chain, self.api_pri)
                return
            first = self.errs and self.errs[0].split(u': ', 1)[-1] or u'no player client'
            return self._fail(first)
        self.client = self.clients[self.ci]
        self.ua = self.client['ua']
        self.net.api(ytm.player_request(self.vid, self.client), ytm.parse_player,
                     self._resolved, self.tag, self.api_pri)

    def _resolved(self, res, err):
        if self.state == 'error':
            return
        if err:
            return self._try_next(err)
        if res['status'] != u'OK':
            return self._try_next(u'%s %s' % (res['status'], res['reason']))
        if res['duration_ms']:
            self.dur_ms = res['duration_ms']
        if res.get('loudness') is not None:
            self.loudness = res['loudness']
        if self.client.get('mode') == 'hls':
            if not res['hls']:
                return self._try_next(u'no HLS manifest')
            self.track = res['track']
            self.net.fetch(res['hls'], ytm.stream_headers(self.ua), '', self.net.tmp('m3u'),
                           self._master, self.api_pri, self.tag)
            return
        if not res['url']:
            return self._try_next(u'no usable direct audio URL')
        self.url = res['url']
        self.length = res['length']
        # a URL that really serves bytes (PO-token-gated ones answer 403)
        hdr = ytm.stream_headers(self.ua) + '\r\nRange: bytes=0-1023'
        self.net.fetch(self.url, hdr, '', self.net.tmp('chk'), self._served,
                       self.api_pri, self.tag, 0, net.stream_fallback(self.url))

    def _served(self, job):
        if self.state == 'error':
            return
        _read(job)
        if not job.ok:
            return self._try_next(job.msg or u'stream URL does not serve')
        if job.used_alt:
            self.url = job.url
        self.mode = 'direct'
        self.state = 'loading'
        self.owner.log('%s: direct stream from %s' % (self.vid, self.client['name']))
        self._next_chunk()

    def _master(self, job):
        if self.state == 'error':
            return
        data = _read(job)
        if not job.ok or data is None:
            return self._try_next(job.msg or u'no HLS master playlist')
        uri = ytm.hls_audio_playlist(_text(data), '234', self.track)
        if not uri:
            return self._try_next(u'no AAC rendition')
        self.net.fetch(uri, ytm.stream_headers(self.ua), '', self.net.tmp('m3u'),
                       lambda j, u=uri: self._media(j, u), self.api_pri, self.tag)

    def _media(self, job, uri):
        if self.state == 'error':
            return
        data = _read(job)
        if not job.ok or data is None:
            return self._try_next(job.msg or u'no HLS media playlist')
        self.segs, self.total = ytm.hls_segments(_text(data), uri)
        if not self.segs:
            return self._try_next(u'empty HLS playlist')
        self.mode = 'hls'
        self.state = 'loading'
        self.owner.log('%s: HLS from %s, %d segments, %.0f s' % (
            self.vid, self.client['name'], len(self.segs), self.total))
        self._next_seg()

    # ---------------------------------------------------------- HLS segments
    def _next_seg(self):
        url = self.segs[self.si][1]
        alt = net.stream_fallback(url)
        if self.on_alt and alt:
            # the main server did not answer before: stay on the fallback
            url, alt = alt, None
        self.net.fetch(url, ytm.stream_headers(self.ua), '', self.net.tmp('seg'),
                       self._seg, self.pri, self.tag, 0, alt)

    def _seg(self, job):
        if self.state == 'error':
            return
        data = _read(job)
        if not job.ok or data is None:
            if self.si == 0 and job.err == net.E_HTTP:
                # the first segment checks that the playlist really serves
                self.mode = None
                self.state = 'resolving'
                return self._try_next(u'segment refused (%s)' % job.detail)
            self.retries += 1
            if self.retries <= MAX_RETRY:
                self.owner.log('segment %d failed (%s), retry' % (self.si, job.msg))
                return self._next_seg()
            return self._fail(job.msg or 'download failed')
        self.retries = 0
        if job.used_alt:
            self.on_alt = 1
        data = adts.strip_id3(data)
        try:
            frames, rate = adts.count_frames(data)
        except adts.AdtsError:
            return self._fail('unsupported audio format')
        try:
            f = open(self.path, 'ab')
            f.write(data)
            f.close()
        except Exception:
            return self._fail('cannot write the song file')
        self.frames += frames
        if rate:
            self.rate = rate
        self.si += 1
        self.owner.changed()
        if self.si >= len(self.segs):
            return self._done()
        self._next_seg()

    # ---------------------------------------------------------- direct
    def _next_chunk(self):
        end = self.pos + CHUNK - 1
        if self.length and end >= self.length:
            end = self.length - 1
        hdr = ytm.stream_headers(self.ua) + '\r\nRange: bytes=%d-%d' % (self.pos, end)
        self.net.fetch(self.url, hdr, '', self.net.tmp('chunk'), self._chunk, self.pri,
                       self.tag, 0, net.stream_fallback(self.url))

    def _chunk(self, job):
        if self.state == 'error':
            return
        if not job.ok:
            if job.err == net.E_HTTP and job.detail == 403 and self.pos > 0:
                # the server sends only the start of this stream
                self.partial = 1
                return self._done()
            self.retries += 1
            if self.retries <= MAX_RETRY:
                self.owner.log('chunk at %d failed (%s), retry' % (self.pos, job.msg))
                return self._next_chunk()
            return self._fail(job.msg or 'download failed')
        self.retries = 0
        if job.used_alt:
            self.url = job.url      # the main server is down: stay on the fallback
        data = _read(job)
        if data is None:
            return self._fail('cannot read the chunk')
        try:
            out = self.conv.feed(data)
        except adts.AdtsError:
            return self._fail('unsupported audio format')
        if out:
            f = open(self.path, 'ab')
            f.write(out)
            f.close()
        self.pos += len(data)
        self.owner.changed()
        if not data or (self.length and self.pos >= self.length):
            return self._done()
        self._next_chunk()

    def _done(self):
        self.state = 'done'
        self.owner.download_done(self)
        self.owner.changed()


class FakeSound(object):
    """Audio backend for the PC: a clock instead of a speaker."""

    def __init__(self):
        self.path = None
        self.playing = 0
        self.t0 = 0
        self.pos0 = 0.0
        self.len = 0.0

    def open(self, path, seconds):
        self.path = path
        self.len = seconds
        self.pos0 = 0.0
        self.playing = 0

    def play(self):
        self.playing = 1
        self.t0 = _now()

    def stop(self):
        self.pos0 = self.position()
        self.playing = 0

    def close(self):
        self.playing = 0
        self.path = None

    def position(self):
        if self.playing:
            p = self.pos0 + (_now() - self.t0)
            if p >= self.len:
                self.playing = 0
                self.pos0 = self.len
                return self.len
            return p
        return self.pos0

    def seek(self, secs):
        self.pos0 = secs
        self.t0 = _now()

    def is_playing(self):
        self.position()
        return self.playing

    def set_volume(self, v):
        pass


class Player(object):
    def __init__(self, net_, cache_dir, sound, store=None, log=None, clients_path=None):
        self.net = net_
        self.streams = Streams(net_, store, clients_path, log)
        self.cache_dir = cache_dir
        self.sound = sound
        self.store = store
        self._log = log
        self.queue = []
        self.index = -1
        self.dl = None           # Download of the current song
        self.pre = None          # Download of the next song
        self.state = 'idle'      # idle, loading, playing, paused, error
        self.message = u''
        self.opened = None       # (path, seconds converted when opened)
        self.pos = 0.0           # last known position, seconds
        self.want_play = 0
        self.fails = 0
        self.listeners = []
        self.cache = {}          # vid -> {'secs', 'partial', 't'}
        self.local = {}          # id of a file on the phone -> its path
        self.local_secs = {}     # id -> length read from the player
        self.export_dir = None   # folder for saved (offline) songs, or None
        self.queue_tag = None
        self.shuffle = 0
        self.orig = None         # queue order before shuffle
        self.repeat = 'off'      # off, all, one
        self.autoplay = 1
        self.need_more = None    # callback(last item): fill the queue (radio)
        self.more_for = None
        self.end_hook = None     # called at the natural end of a song
        self.bg = None           # Download of a song saved for offline
        self.dlq = []            # songs waiting to be saved
        self.dl_err = {}         # vid -> why saving failed
        self._dls = []
        if store is not None:
            self.cache = store.data.get('cache') or {}
            self.dlq = [it for it in self.downloads() if not self.saved(it['id'])]

    # ------------------------------------------------------------ helpers
    def log(self, s):
        if self._log:
            self._log(s)

    def changed(self):
        for f in self.listeners:
            try:
                f()
            except Exception:
                pass

    def current(self):
        if 0 <= self.index < len(self.queue):
            return self.queue[self.index]
        return None

    def song_path(self, vid):
        if vid in self.local:
            return self.local[vid]
        e = self.cache.get(vid)
        if e and e.get('file'):
            return e['file']          # saved in the download folder
        return os.path.join(self.cache_dir, '%s.aac' % vid)

    def cached(self, vid):
        if vid in self.local:
            return os.path.exists(self.local[vid])
        e = self.cache.get(vid)
        return e and os.path.exists(self.song_path(vid))

    def saved(self, vid):
        """The whole song is on the card."""
        return self.cached(vid) and not self.cache[vid].get('partial')

    # ------------------------------------------------------------ downloads
    def downloads(self):
        """Songs saved for offline (newest first), kept out of the cache
        clean-up."""
        if self.store is None:
            return self._dls
        d = self.store.data.get('downloads')
        if not isinstance(d, list):
            d = self.store.data['downloads'] = []
        return d

    def is_download(self, vid):
        for it in self.downloads():
            if it.get('id') == vid:
                return 1
        return 0

    def download_state(self, vid):
        """None (not saved for offline), 'queued', 'loading', 'done',
        'partial' or 'error'."""
        if not self.is_download(vid):
            return None
        for d in (self.bg, self.dl, self.pre):
            if d is not None and d.vid == vid and d.state in ('resolving', 'loading'):
                return 'loading'
        for it in self.dlq:
            if it['id'] == vid:
                return 'queued'
        if self.cached(vid):
            return self.cache[vid].get('partial') and 'partial' or 'done'
        return 'error'

    def download(self, item):
        """Saves a song for offline listening. 0 = it already was."""
        if self.is_download(item['id']) or localmusic.is_local(item['id']):
            return 0
        self.downloads().insert(0, store_mod.slim(item))
        self.dl_err.pop(item['id'], None)
        if not self.saved(item['id']):
            self.dlq.append(item)
        self._save_cache()
        self._pump()
        self.changed()
        return 1

    def remove_download(self, vid):
        """Forgets an offline song and deletes its file (unless playing)."""
        dls = self.downloads()
        dls[:] = [it for it in dls if it.get('id') != vid]
        self.dlq = [it for it in self.dlq if it['id'] != vid]
        if self.bg is not None and self.bg.vid == vid:
            self.bg.cancel()
            try:
                os.remove(self.bg.path)
            except Exception:
                pass
            self.bg = None
        cur = self.current()
        if not (cur and cur['id'] == vid) and vid in self.cache:
            try:
                os.remove(self.song_path(vid))
            except Exception:
                pass
            del self.cache[vid]
        self._save_cache()
        self._pump()
        self.changed()

    def retry_downloads(self):
        """Queues the offline songs that failed or came only in part."""
        n = 0
        for it in self.downloads():
            if self.download_state(it['id']) in ('error', 'partial'):
                self.dl_err.pop(it['id'], None)
                self.dlq.append(it)
                n += 1
        self._pump()
        self.changed()
        return n

    def _pump(self):
        if self.bg is not None:
            return
        while self.dlq:
            it = self.dlq.pop(0)
            vid = it['id']
            if self.saved(vid):
                continue
            busy = 0
            for d in (self.dl, self.pre):
                if d is not None and d.vid == vid and d.state != 'error':
                    busy = 1      # already coming for playback
            if busy:
                continue
            self.bg = Download(self, it, self.song_path(vid), net.PRI_PREFETCH)
            return

    def _save_cache(self):
        # keep the newest MAX_CACHE songs (offline songs do not count)
        keep = {}
        for it in self.downloads():
            keep[it.get('id')] = 1
        keys = [k for k in self.cache.keys() if k not in keep]
        if len(keys) > MAX_CACHE:
            keys.sort(key=lambda k: self.cache[k].get('t', 0))
            for k in keys[:len(keys) - MAX_CACHE]:
                cur = self.current()
                if cur and cur['id'] == k:
                    continue
                try:
                    os.remove(self.song_path(k))
                except Exception:
                    pass
                del self.cache[k]
        if self.store is not None:
            self.store.data['cache'] = self.cache
            self.store.save()

    def clear_cache(self):
        """Deletes the cached songs (not the one playing, not offline
        songs). -> count."""
        cur = self.current()
        n = 0
        for k in list(self.cache.keys()):
            if (cur and cur['id'] == k) or self.is_download(k):
                continue
            try:
                os.remove(self.song_path(k))
            except Exception:
                pass
            del self.cache[k]
            n += 1
        self._save_cache()
        return n

    # ------------------------------------------------------------ control
    def play_queue(self, items, index=0):
        items = [it for it in items if it.get('kind') in ('song', 'video') and it.get('id')]
        if not items:
            return
        self.queue = list(items)
        self.fails = 0
        self.more_for = None
        index = min(max(index, 0), len(self.queue) - 1)
        if self.shuffle:
            self.orig = list(self.queue)
            rest = self.queue[:index] + self.queue[index + 1:]
            random.shuffle(rest)
            self.queue = [self.queue[index]] + rest
            index = 0
        self._start(index)

    def add_next(self, item):
        if not self.queue:
            return self.play_queue([item])
        self.queue.insert(self.index + 1, item)
        self._drop_prefetch()
        self.changed()

    def add_last(self, item):
        if not self.queue:
            return self.play_queue([item])
        self.queue.append(item)
        self.changed()

    def set_queue_tail(self, items):
        """Radio: replaces everything after the current song."""
        cur = self.current()
        rest = [it for it in items if not cur or it['id'] != cur['id']]
        self.queue = self.queue[:self.index + 1] + rest
        self.changed()

    def append_items(self, items):
        """Autoplay: adds songs not in the queue yet. -> number added."""
        have = {}
        for it in self.queue:
            have[it['id']] = 1
        n = 0
        for it in items:
            if it.get('kind') in ('song', 'video') and it.get('id') and it['id'] not in have:
                have[it['id']] = 1
                self.queue.append(it)
                if self.orig is not None:
                    self.orig.append(it)
                n += 1
        self.changed()
        return n

    def remove(self, i):
        if not (0 <= i < len(self.queue)) or i == self.index:
            return
        it = self.queue.pop(i)
        if i < self.index:
            self.index -= 1
        if self.orig is not None:
            self.orig = [x for x in self.orig if x is not it]
        if self.pre is not None and self.pre.vid == it['id']:
            self._drop_prefetch()
        self.changed()

    def move(self, i, d):
        j = i + d
        if not (0 <= i < len(self.queue) and 0 <= j < len(self.queue)):
            return
        q = self.queue
        q[i], q[j] = q[j], q[i]
        if self.index == i:
            self.index = j
        elif self.index == j:
            self.index = i
        self._drop_prefetch()
        self.changed()

    def set_shuffle(self, on):
        if on and not self.shuffle:
            self.orig = list(self.queue)
            rest = self.queue[self.index + 1:]
            random.shuffle(rest)
            self.queue = self.queue[:self.index + 1] + rest
        elif not on and self.shuffle and self.orig is not None:
            cur = self.current()
            q = list(self.orig)
            ids = {}
            for it in q:
                ids[id(it)] = 1
            for it in self.queue:
                if id(it) not in ids:
                    q.append(it)
            self.queue = q
            for k in range(len(q)):
                if q[k] is cur:
                    self.index = k
                    break
            self.orig = None
        self.shuffle = on and 1 or 0
        self._drop_prefetch()
        self.changed()

    def cycle_repeat(self):
        self.repeat = {'off': 'all', 'all': 'one', 'one': 'off'}[self.repeat]
        self.changed()
        return self.repeat

    def loudness(self):
        """Loudness (dB, from the player answer) of the current song or None."""
        cur = self.current()
        if cur is None:
            return None
        if self.dl is not None and self.dl.vid == cur['id'] and self.dl.loudness is not None:
            return self.dl.loudness
        return (self.cache.get(cur['id']) or {}).get('loud')

    def _want_more(self):
        if (self.autoplay and self.need_more and self.queue and
                self.index >= len(self.queue) - 2 and self.repeat == 'off'):
            last = self.queue[-1]
            if localmusic.is_local(last['id']):
                return                     # no radio for a file on the phone
            if self.more_for != last['id']:
                self.more_for = last['id']
                try:
                    self.need_more(last)
                except Exception:
                    self.log('autoplay failed: %s' % net._exc())

    def jump(self, index):
        if 0 <= index < len(self.queue):
            self.fails = 0
            self._start(index)

    def next(self):
        if self.index + 1 < len(self.queue):
            self._start(self.index + 1)
        elif self.repeat == 'all' and self.queue:
            self._start(0)
        else:
            self._stop_sound()
            self.state = 'idle'
            self.changed()

    def prev(self):
        if self.position() > 4 or self.index <= 0:
            self.seek(0)
        else:
            self._start(self.index - 1)

    def toggle(self):
        if self.state == 'playing':
            self.pos = self.sound.position()
            self.sound.stop()
            self.state = 'paused'
            self.want_play = 0
        elif self.state == 'paused':
            self.want_play = 1
            self._resume()
        elif self.state in ('idle', 'error') and self.current():
            self._start(self.index)
        self.changed()

    def seek(self, secs):
        avail = self.available()
        if secs > avail - 1:
            secs = max(0, avail - 1)
        self.pos = secs
        if self.opened:
            try:
                self.sound.seek(secs)
            except Exception:
                pass
        self.changed()

    def position(self):
        if self.state == 'playing':
            return self.sound.position()
        return self.pos

    def available(self):
        """Seconds of audio we have for the current song."""
        cur = self.current()
        if cur is None:
            return 0
        if self.dl is not None and self.dl.vid == cur['id']:
            return self.dl.seconds()
        e = self.cache.get(cur['id'])
        if e:
            return e.get('secs', 0)
        return 0

    def duration(self):
        cur = self.current()
        if cur is None:
            return 0
        if self.dl is not None and self.dl.vid == cur['id'] and self.dl.total_seconds():
            return self.dl.total_seconds()
        e = self.cache.get(cur['id'])
        if e and e.get('dur'):
            return e['dur']
        if self.local_secs.get(cur['id']):
            return self.local_secs[cur['id']]
        return ytm.dur_seconds(cur.get('dur')) or self.available()

    def buffering(self):
        """0..1 download progress of the current song, None when complete."""
        if self.dl is None or self.dl.state != 'loading':
            return None
        return self.dl.progress()

    def partial(self):
        cur = self.current()
        if cur is None:
            return 0
        if self.dl is not None and self.dl.vid == cur['id']:
            return self.dl.partial
        e = self.cache.get(cur['id'])
        return e and e.get('partial') or 0

    # ------------------------------------------------------------ internals
    def _stop_sound(self):
        try:
            self.sound.close()
        except Exception:
            pass
        self.opened = None

    def _drop_prefetch(self):
        if self.pre is not None:
            self.pre.cancel()
            try:
                os.remove(self.pre.path)
            except Exception:
                pass
            self.pre = None

    def _start(self, index):
        self._stop_sound()
        if self.dl is not None and self.dl.state != 'done':
            self.dl.cancel()
        self.index = index
        self.pos = 0.0
        self.want_play = 1
        self.message = u''
        item = self.queue[index]
        vid = item['id']
        if item.get('path'):
            self.local[vid] = item['path']      # a file on the phone
        if self.store is not None:
            self.store.add_history(item)
        if self.pre is not None and self.pre.vid == vid:
            self.dl = self.pre
            self.pre = None
            self.dl.pri = net.PRI_SONG
        elif self.bg is not None and self.bg.vid == vid:
            # being saved for offline: play from that download
            self.dl = self.bg
            self.bg = None
            self.dl.pri = net.PRI_SONG
            self._pump()
        elif self.cached(vid):
            self.dl = None
        else:
            self._drop_prefetch()
            self.dl = Download(self, item, self.song_path(vid), net.PRI_SONG)
        self.state = 'loading'
        self._maybe_open()
        self._want_more()
        self.changed()

    def download_done(self, d):
        if d.state == 'done':
            self.cache[d.vid] = {'secs': d.seconds(), 'partial': d.partial,
                                 't': int(_now()), 'dur': d.total_seconds(),
                                 'loud': d.loudness}
            self._export(d)
            self._save_cache()
        if d is self.bg:
            self.bg = None
            self._pump()
        if d is self.dl:
            self._maybe_open()
            self._prefetch()

    def export_saved(self):
        """Moves offline songs that are still in app storage to the download
        folder (after the folder was chosen). -> count moved."""
        n = 0
        for it in list(self.downloads()):
            e = self.cache.get(it.get('id'))
            if not e or e.get('partial') or e.get('file'):
                continue
            if self.dl is not None and self.dl.vid == it['id']:
                continue            # playing from that file right now

            class D(object):
                vid = it['id']
                path = self.song_path(it['id'])
            self._export(D())
            if e.get('file'):
                n += 1
        if n:
            self._save_cache()
        return n

    def _export(self, d):
        """A finished offline song goes to the chosen folder as
        'Artist - Title.aac' with an ID3 tag, so the phone's own player
        finds it too."""
        e = self.cache.get(d.vid)
        if not self.export_dir or e is None or e.get('partial') or not self.is_download(d.vid):
            return
        item = None
        for it in self.downloads():
            if it.get('id') == d.vid:
                item = it
        if item is None:
            return
        try:
            if not os.path.isdir(self.export_dir):
                os.makedirs(self.export_dir)
            dest = os.path.join(self.export_dir, localmusic.song_filename(item))
            if os.path.exists(dest):
                base = dest[:-4]
                dest = u'%s (%s).aac' % (base, d.vid)
            src = d.path
            tag = localmusic.to_bytes(localmusic.id3_header(
                item.get('title') or u'', item.get('artist') or u'', item.get('album') or u''))
            fin = open(src, 'rb')
            fout = open(dest, 'wb')
            try:
                fout.write(tag)
                while 1:
                    chunk = fin.read(65536)
                    if not chunk:
                        break
                    fout.write(chunk)
            finally:
                fin.close()
                fout.close()
            e['file'] = dest
            try:
                os.remove(src)
            except Exception:
                pass
        except Exception:
            self.log('cannot save to %s: %s' % (self.export_dir, net._exc()))

    def _prefetch(self):
        nxt = self.index + 1
        if nxt >= len(self.queue) or self.pre is not None:
            return
        item = self.queue[nxt]
        if self.cached(item['id']) or (self.bg is not None and self.bg.vid == item['id']):
            return
        self.pre = Download(self, item, self.song_path(item['id']), net.PRI_PREFETCH)

    def _maybe_open(self):
        """Opens the file for playback once there is enough of it."""
        cur = self.current()
        if cur is None or not self.want_play or self.state == 'playing':
            return
        path = self.song_path(cur['id'])
        if self.dl is not None:
            if self.dl.state == 'error':
                return
            need = START_SECS
            if self.pos > 0:
                need = 8.0       # restarting after the end of what we had
            if self.dl.state != 'done' and self.dl.seconds() - self.pos < need:
                return
            secs = self.dl.seconds()
        else:
            secs = self.cache.get(cur['id'], {}).get('secs', 0)
        try:
            self.sound.open(path, secs)
            self.opened = (path, secs)
            if cur['id'] in self.local:
                dur = getattr(self.sound, 'duration', None)
                if dur is not None:
                    try:
                        self.local_secs[cur['id']] = dur()
                    except Exception:
                        pass
            if self.pos > 0:
                self.sound.seek(self.pos)
            self.sound.play()
            self.state = 'playing'
            self.fails = 0
        except Exception:
            self.log('cannot play %s: %s' % (path, net._exc()))
            vid = cur['id']
            if self.dl is None and vid in self.cache and not getattr(self, '_refetched', {}).get(vid):
                # a cached file the player cannot open is broken: fetch it again once
                if not hasattr(self, '_refetched'):
                    self._refetched = {}
                self._refetched[vid] = 1
                self.sound.close()
                try:
                    os.remove(path)
                except Exception:
                    pass
                del self.cache[vid]
                self._save_cache()
                self.dl = Download(self, cur, path, net.PRI_SONG)
                self.state = 'loading'
                self.changed()
                return
            self.state = 'error'
            self.message = u'cannot play this file'
        self.changed()

    def _resume(self):
        if self.opened:
            try:
                self.sound.seek(self.pos)
                self.sound.play()
                self.state = 'playing'
                return
            except Exception:
                pass
        self.state = 'loading'
        self._maybe_open()

    def tick(self):
        """Call a few times a second."""
        if self.bg is not None and self.bg.state == 'error':
            self.dl_err[self.bg.vid] = self.bg.error
            self.bg = None
            self._pump()
            self.changed()
        elif self.bg is None and self.dlq:
            self._pump()
        cur = self.current()
        if cur is None:
            return
        if self.dl is not None and self.dl.state == 'error' and self.dl.vid == cur['id']:
            if self.state != 'error':
                self.state = 'error'
                self.message = u'%s' % self.dl.error
                self.err_t = _now()
                self.fails += 1
                self.changed()
            # skip a song that cannot be played, but not forever
            elif (self.fails < 3 and self.index + 1 < len(self.queue) and
                  _now() - getattr(self, 'err_t', 0) > 3):
                self.next()
            return
        if self.state == 'loading':
            self._maybe_open()
            return
        if self.state != 'playing':
            return
        if self.sound.is_playing():
            self.pos = self.sound.position()
            return
        # playback stopped by itself: end of what was in the file
        self.pos = max(self.pos, self.sound.position())
        opened_secs = self.opened and self.opened[1] or 0
        more = self.available() - opened_secs
        loading = self.dl is not None and self.dl.vid == cur['id'] and self.dl.state == 'loading'
        if more > 1.0 or loading:
            # the file grew while we played: reopen where we stopped
            self._stop_sound()
            self.state = 'loading'
            self._maybe_open()
            return
        self._stop_sound()
        self.pos = 0.0
        if self.end_hook is not None:
            # sleep timer 'end of this song'
            h = self.end_hook
            self.end_hook = None
            if h():
                self.state = 'paused'
                self.want_play = 0
                self.changed()
                return
        if self.repeat == 'one':
            self._start(self.index)
        elif self.index + 1 < len(self.queue):
            self._start(self.index + 1)
        elif self.repeat == 'all' and self.queue:
            self._start(0)
        else:
            self.state = 'idle'
            self.changed()
