# appcore: what the buttons do. Loads pages through Net + ytm, starts
# playback, handles the item menu and the library. The platform part (the
# phone in retroytm.py, the PC preview/tests) subclasses AppCore and
# provides: query_text, choose, note, thumb, redraw, quit, volume_frac,
# change_volume. Python 2.5 compatible.
import os
import random
import time

import auth
import localmusic
import net
import rjson
import scrobble
import ytm

VERSION = u'0.7.6'

DEFAULT_MUSIC_DIRS = [u'F:\\Music', u'E:\\Music', u'F:\\Sounds', u'E:\\Sounds', u'C:\\Data\\Sounds\\Digital']


class AppCore(object):
    version = VERSION

    def __init__(self, net_, player, store, log=None):
        self.net = net_
        self.player = player
        self.store = store
        self._log = log
        self.ui = None
        self.lyrics = None       # {'vid', 'state': loading|none|ok|error, 'data'}
        self.related = None      # {'vid', 'state', 'shelves'}
        self.sleep_at = 0        # time.time() to pause at, 0 = off
        player.listeners.append(self.redraw)
        player.need_more = self.fill_radio
        player.autoplay = store.setting('autoplay', 1) and 1 or 0
        self.scrobbler = scrobble.Scrobbler(net_, player, store, VERSION, log)
        self.account = None      # {'name', 'handle', 'photo'} when signed in
        self.cookie_file = None  # set by the platform (cookie.txt on the card)
        self.yt_playlists = None
        self.local_items = None  # music files on the phone, once scanned
        self.local_file = None   # where the scan result is kept (platform)
        self.apply_export_dir()

    def log(self, s):
        if self._log:
            self._log(s)

    # ------------------------------------------------------------ music on the phone
    def music_dirs(self):
        d = self.store.setting('music_dirs')
        if isinstance(d, list) and d:
            return d
        return list(DEFAULT_MUSIC_DIRS)

    def apply_export_dir(self):
        self.player.export_dir = self.store.setting('download_dir') or None
        if self.player.export_dir:
            try:
                n = self.player.export_saved()
                if n:
                    self.log('moved %d saved songs to %s' % (n, self.player.export_dir))
            except Exception:
                self.log('cannot move saved songs: %s' % net._exc())

    def load_local(self):
        if self.local_items is None:
            self.local_items = []
            if self.local_file:
                try:
                    f = open(self.local_file, 'rb')
                    raw = f.read()
                    f.close()
                    d = rjson.loads(raw)
                    if isinstance(d, list):
                        self.local_items = d
                except Exception:
                    pass
        return self.local_items

    def scan_local(self):
        """Looks through the music folders again; -> the song list. Songs
        that RetroYTM saved itself stay under Downloads, not here."""
        old = self.load_local()
        items = localmusic.scan(self.music_dirs(), old)
        mine = {}
        for e in self.player.cache.values():
            if e.get('file'):
                mine[e['file']] = 1
        items = [it for it in items if it['path'] not in mine]
        self.local_items = items
        if self.local_file:
            try:
                f = open(self.local_file, 'wb')
                f.write(rjson.dumps(items))
                f.close()
            except Exception:
                self.log('cannot save the music list')
        return items

    def local_sub(self):
        n = len(self.load_local())
        if n:
            return u'%d songs' % n
        return u'Music files on the phone'

    # ------------------------------------------------------------ folder picker
    def drives(self):
        return [u'C:', u'E:', u'F:']

    def pick_folder(self, title, start=None):
        """Browse the phone's folders with the list popup. -> a folder path
        or None. 'Use this folder' picks the one shown."""
        path = start or u''
        while 1:
            if not path:
                ds = self.drives()
                k = self.choose(title + u': drive', [d + u'\\' for d in ds])
                if k is None or k < 0:
                    return None
                path = ds[k] + u'\\'
                continue
            try:
                names = [n for n in os.listdir(path) if os.path.isdir(os.path.join(path, n))]
            except Exception:
                names = []
            names.sort(key=lambda n: n.lower())
            opts = [u'Use this folder', u'New folder...', u'.. (up)'] + names
            k = self.choose(path, opts)
            if k is None or k < 0:
                return None
            if k == 0:
                return path
            if k == 1:
                nm = self.query_text(u'New folder name', u'')
                if nm and nm.strip():
                    p2 = os.path.join(path, nm.strip())
                    try:
                        os.makedirs(p2)
                        path = p2
                    except Exception:
                        self.note(u'Cannot create that folder')
                continue
            if k == 2:
                parts = [x for x in path.replace(u'/', u'\\').split(u'\\') if x]
                path = len(parts) > 1 and u'\\'.join(parts[:-1]) + u'\\' or u''
                continue
            path = os.path.join(path, names[k - 3])

    # ------------------------------------------------------------ platform
    def query_text(self, title, default=u''):
        return None

    def choose(self, title, options):
        return None

    def note(self, text):
        if self.ui:
            self.ui.show_toast(text)
            self.redraw()

    def thumb(self, url, size):
        return None

    def art_color(self, url):
        """Main colour of a thumbnail (0xRRGGBB) once it is loaded, or None."""
        return None

    def redraw(self):
        pass

    def shade(self, p, box):
        """Pressed look over box (x1, y1, x2, y2): a light veil where the
        platform can blend, else a thin frame."""
        x1, y1, x2, y2 = box
        p.frame(x1, y1, x2 - 1, y2 - 1, 0x606060, 2)

    def prefetch_thumb(self, url):
        pass

    def quit(self):
        pass

    def pick_ap(self):
        """Lets the user choose the access point. 1 = changed."""
        return 0

    def volume_frac(self):
        return 0.5

    def signed_in(self):
        return ytm.signed_in()

    def change_volume(self, d):
        pass

    # ------------------------------------------------------------ loading
    def load_root(self, key):
        pg = self.ui.roots[key]
        if key == 'library' or pg.get('loading'):
            return
        if pg.get('shelves') is not None and not pg.get('error'):
            return
        pg['loading'] = 1
        pg['error'] = None
        pg['shelves'] = []
        if key == 'home':
            return self.load_home(pg)
        reqs = [ytm.explore_request(), ytm.browse_request('FEmusic_charts'),
                ytm.browse_request('FEmusic_moods_and_genres')]
        state = {'left': len(reqs), 'parts': [None] * len(reqs), 'err': None}

        def done(res, err, i, pg=pg, state=state):
            state['left'] -= 1
            if err:
                state['err'] = err
            else:
                state['parts'][i] = res[0]
            if state['left'] == 0:
                pg['loading'] = 0
                shelves = []
                for part in state['parts']:
                    if part:
                        shelves.extend(part)
                pg['shelves'] = shelves
                if not shelves:
                    pg['error'] = u'Could not load: %s' % (state['err'] or u'nothing found')
            self.redraw()
        for i in range(len(reqs)):
            self.net.api(reqs[i], ytm.parse_feed,
                         lambda res, err, i=i: done(res, err, i), 'page:' + key)
        self.redraw()

    def load_home(self, pg):
        """Home feed (or the selected mood chip's), then pages on demand."""
        chip = pg.get('chip')
        self.net.cancel('page:home')

        def req(chip=chip):
            # built late: it must carry the visitor data fetched below
            if chip:
                return ytm.browse_request('FEmusic_home', chip['params'])
            return ytm.home_request()

        def done(res, err, pg=pg):
            pg['loading'] = 0
            if err:
                pg['error'] = u'Could not load: %s' % err
            else:
                pg['shelves'] = res['shelves']
                pg['cont'] = res['cont']
                if res['chips'] and not pg.get('chips'):
                    pg['chips'] = res['chips']
                if not res['shelves']:
                    pg['error'] = u'Could not load: nothing found'
            self.redraw()
        # with the visitor session, so that the next pages work
        self.player.streams.session(
            lambda: self.net.api(req(), ytm.parse_home, done, 'page:home'))
        self.redraw()

    def home_more(self):
        pg = self.ui.roots['home']
        if pg.get('loading') or pg.get('more_loading') or not pg.get('cont'):
            return
        pg['more_loading'] = 1

        def done(res, err, pg=pg):
            pg['more_loading'] = 0
            if err:
                return
            pg['shelves'] = (pg.get('shelves') or []) + res['shelves']
            pg['cont'] = res['cont']
            self.redraw()
        # the next page needs the visitor session (it is ignored without one)
        self.player.streams.session(
            lambda: self.net.api(ytm.home_more_request(pg['cont']), ytm.parse_home, done,
                                 'page:home'))

    def load_detail(self, pg):
        it = pg['item']
        pg['loading'] = 1
        pg['error'] = None

        def done(res, err, pg=pg):
            pg['loading'] = 0
            if err:
                pg['error'] = u'Could not load: %s' % err
            else:
                pg['data'] = res
                if not res['shelves']:
                    pg['error'] = u'Nothing to show here.'
            self.redraw()
        self.net.api(ytm.browse_request(it['id'], it.get('params')), ytm.parse_browse, done,
                     'detail')

    def run_search(self, pg, more=0):
        q = pg.get('query')
        if not q:
            return
        if not more:
            pg['items'] = []
            pg['cont'] = None
            pg['scroll'] = 0
            recent = [s for s in (self.store.setting('searches', []) or []) if s != q]
            self.store.set_setting('searches', ([q] + recent)[:10])
        pg['loading'] = 1
        pg['error'] = None
        self.net.cancel('search')
        if more and pg.get('cont'):
            req = ytm.continuation_request('search', pg['cont'], ytm.MASK_SEARCH)
        else:
            req = ytm.search_request(q, pg.get('filter') or 'songs')

        def done(res, err, pg=pg):
            pg['loading'] = 0
            if err:
                pg['error'] = u'Search failed: %s' % err
            else:
                items, cont = res
                pg['items'] = (pg.get('items') or []) + items
                pg['cont'] = cont
                if not pg['items']:
                    pg['error'] = u'No results.'
            self.redraw()
        self.net.api(req, ytm.parse_search, done, 'search')
        if not more:
            pg['suggest'] = []

            def got(res, err, pg=pg, q=q):
                if res and pg.get('query') == q:
                    pg['suggest'] = [x for x in res if x.lower() != q.lower()][:4]
                    self.redraw()
            self.net.api(ytm.suggest_request(q), ytm.parse_suggest, got, 'search')
        self.redraw()

    # ------------------------------------------------------------ playback
    def play_radio(self, item):
        """Plays a song now and fills the queue with its radio."""
        self.player.play_queue([item])
        vid = item['id']
        if localmusic.is_local(vid):
            return                     # a file on the phone has no radio

        def done(res, err, vid=vid):
            cur = self.player.current()
            if err or not res or cur is None or cur['id'] != vid:
                return
            self.player.set_queue_tail(res)
        self.net.cancel('radio')
        self.net.api(ytm.next_request(vid), ytm.parse_next, done, 'radio', net.PRI_UI)

    def fill_radio(self, last):
        """Autoplay: the queue runs out, add the last song's radio."""
        def done(res, err):
            if res:
                n = self.player.append_items(res)
                self.log('autoplay: %d songs added' % n)
        self.net.api(ytm.next_request(last['id']), ytm.parse_next, done, 'autoplay',
                     net.PRI_THUMB)

    def want_lyrics(self):
        it = self.player.current()
        if it is None:
            return
        if self.lyrics and self.lyrics['vid'] == it['id']:
            return
        st = {'vid': it['id'], 'state': 'loading', 'data': None}
        self.lyrics = st
        title = it.get('title') or u''
        artist = it.get('artist') or u''
        secs = ytm.dur_seconds(it.get('dur')) or int(self.player.duration() or 0)

        def found(res, st=st):
            st['state'] = res and 'ok' or 'none'
            st['data'] = res
            self.redraw()

        def searched(res, err, st=st):
            if err and not res:
                st['state'] = 'error'
                st['err'] = err
                self.redraw()
                return
            found(res)

        def got(res, err, st=st):
            if res:
                return found(res)
            # no exact match (or 404): LRCLIB's search
            self.net.api(ytm.lyrics_search_request(title, artist), ytm.parse_lyrics,
                         searched, 'lyrics')
        self.net.cancel('lyrics')
        self.net.api(ytm.lyrics_request(title, artist, u'', secs), ytm.parse_lyrics, got,
                     'lyrics')

    def want_related(self):
        it = self.player.current()
        if it is None:
            return
        if self.related and self.related['vid'] == it['id']:
            return
        if localmusic.is_local(it['id']):
            self.related = {'vid': it['id'], 'state': 'none', 'shelves': []}
            return
        st = {'vid': it['id'], 'state': 'loading', 'shelves': []}
        self.related = st

        def page(res, err, st=st):
            if err:
                st['state'] = 'error'
            else:
                st['state'] = 'ok'
                st['shelves'] = res['shelves']
            self.redraw()

        def nxt(res, err, st=st):
            if err or not res['related']:
                st['state'] = 'error'
                self.redraw()
                return
            self.net.api(ytm.browse_request(res['related']), ytm.parse_browse, page, 'related')
        self.net.cancel('related')
        self.net.api(ytm.next_request(it['id']), ytm.parse_next_full, nxt, 'related')

    def set_sleep(self):
        opts = [u'Off', u'15 minutes', u'30 minutes', u'45 minutes', u'1 hour',
                u'End of this song']
        i = self.choose(u'Sleep timer', opts)
        if i is None or i < 0:
            return
        self.sleep_at = 0
        self.player.end_hook = None
        if i == 0:
            self.note(u'Sleep timer off')
        elif i == 5:
            self.player.end_hook = lambda: 1
            self.note(u'Stops after this song')
        else:
            mins = (15, 30, 45, 60)[i - 1]
            self.sleep_at = time.time() + mins * 60
            self.note(u'Stops in %d minutes' % mins)

    def sleep_left(self):
        """Minutes left on the sleep timer, -1 = end of song, 0 = off."""
        if self.player.end_hook is not None:
            return -1
        if self.sleep_at:
            return max(1, int((self.sleep_at - time.time()) / 60 + 0.99))
        return 0

    def tick_extra(self):
        """Call from the platform loop: sleep timer, scrobbling."""
        try:
            self.scrobbler.tick()
        except Exception:
            self.log('scrobble failed: %s' % net._exc())
        if self.sleep_at and time.time() >= self.sleep_at:
            self.sleep_at = 0
            if self.player.state == 'playing':
                self.player.toggle()
            self.note(u'Sleep timer: paused')

    def gain(self):
        """Volume factor for loudness normalization (<= 1 boosts nothing
        past the user's volume)."""
        if not self.store.setting('normalize', 1):
            return 1.0
        db = self.player.loudness()
        if db is None:
            return 1.0
        return max(0.2, min(1.0, 10 ** (-db / 20.0)))

    def player_menu(self):
        pl = self.player
        st = self.store
        it = pl.current()
        left = self.sleep_left()
        sl = left == -1 and u' (end of song)' or (left and u' (%d min)' % left or u'')
        opts = [u'Sleep timer' + sl,
                u'Autoplay: %s' % (pl.autoplay and u'on' or u'off'),
                u'Volume normalization: %s' % (st.setting('normalize', 1) and u'on' or u'off')]
        if it is not None:
            opts += [u'Start radio', u'Add to playlist...', self.dl_label(it)]
        i = self.choose(u'Player', opts)
        if i is None or i < 0:
            return
        if i == 0:
            self.set_sleep()
        elif i == 1:
            pl.autoplay = not pl.autoplay and 1 or 0
            st.set_setting('autoplay', pl.autoplay)
            if pl.autoplay:
                pl.more_for = None
                pl._want_more()
        elif i == 2:
            st.set_setting('normalize', not st.setting('normalize', 1) and 1 or 0)
        elif i == 3:
            self.play_radio(it)
        elif i == 4:
            self.add_to_playlist(it)
        elif i == 5:
            self.toggle_download(it)

    def dl_label(self, it):
        st = self.player.download_state(it['id'])
        if st is None:
            return u'Download'
        if st in ('queued', 'loading'):
            return u'Cancel download'
        return u'Remove download'

    def toggle_download(self, it):
        if self.player.is_download(it['id']):
            self.player.remove_download(it['id'])
            self.note(u'Download removed')
        else:
            self.player.download(it)
            if self.player.saved(it['id']):
                self.note(u'Saved for offline')
            else:
                self.note(u'Downloading')
        pg = self.ui.page()
        if pg.get('key') == 'downloads':
            pg['items'] = list(self.player.downloads())

    def settings_rows(self):
        st = self.store
        sc = self.scrobbler
        if sc.token():
            lb = u'On, %d waiting' % len(sc.queue())
            if sc.status:
                lb = u'%s. %s' % (lb, sc.status)
        else:
            lb = u'Off. Tap to paste your user token'
        onoff = lambda v: v and u'On' or u'Off'
        if ytm.signed_in():
            ac = self.account or {}
            acc = [('set:signout', ac.get('name') or u'Signed in',
                    u'%sTap to sign out' % (ac.get('handle') and ac['handle'] + u'. ' or u''),
                    'person')]
        else:
            acc = [('set:signin', u'Sign in with a cookie',
                    u'Put cookie.txt in %s, then tap' % self.cookie_dir(), 'person')]
        rows = [('title', u'Account')] + acc + [('title', u'ListenBrainz'),
                ('set:lb', u'ListenBrainz token', lb, 'queue'),
                ('title', u'Playback'),
                ('set:autoplay', u'Autoplay', onoff(self.player.autoplay), 'shuffle'),
                ('set:normalize', u'Volume normalization', onoff(st.setting('normalize', 1)), 'note'),
                ('title', u'Music on this phone'),
                ('set:musicdirs', u'Music folders', self.dirs_sub(), 'library'),
                ('set:rescan', u'Scan for music now', self.local_sub(), 'explore'),
                ('title', u'Storage and network'),
                ('set:dldir', u'Download folder', st.setting('download_dir') or u'App storage. Tap to choose a music folder', 'dl'),
                ('set:retrydl', u'Retry failed downloads', self.ui.dl_sub(self.player.downloads()), 'dl'),
                ('set:clear', u'Clear the song cache', u'Downloads are kept', 'minus'),
                ('set:ap', u'Access point', u'Choose how to connect', 'explore')]
        return rows

    def dirs_sub(self):
        d = self.music_dirs()
        s = u', '.join([x.rstrip(u'\\') for x in d[:3]])
        if len(d) > 3:
            s += u' +%d' % (len(d) - 3)
        return s

    def cookie_dir(self):
        f = self.cookie_file or u''
        i = max(f.rfind('\\'), f.rfind('/'))
        return i > 0 and f[:i] or u'the data folder'

    def setting_action(self, key):
        st = self.store
        if key == 'set:signin':
            self.start_auth(0)
        elif key == 'set:signout':
            self.sign_out()
        elif key == 'set:lb':
            old = st.setting('lb_token') or u''
            t = self.query_text(u'ListenBrainz user token (empty = off)', old)
            if t is None:
                return
            st.set_setting('lb_token', t.strip())
            self.scrobbler.bad_token = None
            self.scrobbler.status = u''
            self.note(t.strip() and u'ListenBrainz on' or u'ListenBrainz off')
        elif key == 'set:autoplay':
            pl = self.player
            pl.autoplay = not pl.autoplay and 1 or 0
            st.set_setting('autoplay', pl.autoplay)
        elif key == 'set:normalize':
            st.set_setting('normalize', not st.setting('normalize', 1) and 1 or 0)
        elif key == 'set:retrydl':
            n = self.player.retry_downloads()
            self.note(n and u'Trying %d again' % n or u'Nothing to retry')
        elif key == 'set:clear':
            n = self.player.clear_cache()
            self.note(u'Removed %d songs' % n)
        elif key == 'set:ap':
            if self.pick_ap():
                self.retry_failed()
        elif key == 'set:dldir':
            k = self.choose(u'Download folder', [u'Choose a folder...', u'Use app storage'])
            if k == 0:
                d = self.pick_folder(u'Download folder', st.setting('download_dir') or None)
                if d:
                    st.set_setting('download_dir', d)
                    self.apply_export_dir()
                    self.note(u'New downloads go to %s' % d)
            elif k == 1:
                st.set_setting('download_dir', u'')
                self.apply_export_dir()
                self.note(u'Downloads stay in app storage')
        elif key == 'set:musicdirs':
            dirs = self.music_dirs()
            k = self.choose(u'Music folders', [u'Add a folder...'] + [u'Remove ' + x for x in dirs] + [u'Reset to default'])
            if k is None or k < 0:
                return
            if k == 0:
                d = self.pick_folder(u'Add music folder')
                if d and d not in dirs:
                    st.set_setting('music_dirs', dirs + [d])
                    self.scan_local()
                    self.note(u'Added. %s' % self.local_sub())
            elif k <= len(dirs):
                rest = [x for i, x in enumerate(dirs) if i != k - 1]
                st.set_setting('music_dirs', rest)
                self.scan_local()
                self.note(u'Removed')
            else:
                st.set_setting('music_dirs', [])
                self.scan_local()
                self.note(u'Folders reset')
        elif key == 'set:rescan':
            self.scan_local()
            self.note(self.local_sub())

    def add_to_playlist(self, it):
        if ytm.signed_in():
            k = self.choose(u'Add to', [u'YouTube Music playlist...', u'Playlist on this phone...'])
            if k is None or k < 0:
                return
            if k == 0:
                return self.add_to_yt_playlist(it)
        names = self.store.playlist_names()
        j = self.choose(u'Add to playlist', names + [u'New playlist...'])
        if j is None or j < 0:
            return
        if j == len(names):
            name = self.query_text(u'Playlist name', u'')
            if not name or not name.strip():
                return
            name = name.strip()
        else:
            name = names[j]
        self.store.add_to_playlist(name, it)
        self.note(u'Added to %s' % name)

    # ------------------------------------------------------------ account
    def start_auth(self, quiet=1):
        """Reads cookie.txt (if there) and checks the account. The cookie
        stays in memory and on the card; it is never logged."""
        ck = self.cookie_file and auth.read_file(self.cookie_file) or ''
        if not ck:
            if not quiet:
                self.note(u'No sign-in cookie in %s' % (self.cookie_file or u'cookie.txt'))
            return 0
        ytm.SESSION['cookie'] = ck
        self.yt_playlists = None

        def done(res, err):
            if res:
                self.account = res
                if not quiet:
                    self.note(u'Signed in as %s' % (res['name'] or res['handle']))
                    self.reload_roots()
            elif err:
                # offline or a server error: stay signed in, try later
                self.log('account check failed: %s' % err)
                if not quiet:
                    self.note(u'Could not check the account: %s' % err)
            else:
                ytm.SESSION['cookie'] = ''
                self.account = None
                self.note(u'The sign-in cookie is not valid any more')
            self.redraw()
        self.player.streams.session(
            lambda: self.net.api(ytm.account_request(), ytm.parse_account, done, 'account'))
        return 1

    def sign_out(self):
        k = self.choose(u'Sign out?', [u'Sign out (deletes cookie.txt)', u'Cancel'])
        if k != 0:
            return
        ytm.SESSION['cookie'] = ''
        self.account = None
        self.yt_playlists = None
        try:
            import os
            os.remove(self.cookie_file)
        except Exception:
            pass
        self.note(u'Signed out')
        self.reload_roots()

    def reload_roots(self):
        for key in ('home', 'explore'):
            pg = self.ui.roots[key]
            pg['shelves'] = None
            pg['scroll'] = 0
            pg['rows'] = {}
            pg['chips'] = None
            pg['chip'] = None
        self.load_root(self.ui.tab)

    def rate(self, it, rating):
        """Likes / dislikes on the account too (when signed in)."""
        if not ytm.signed_in() or not it.get('id') or localmusic.is_local(it['id']):
            return

        def done(res, err):
            if err:
                self.note(u'Not saved on the account: %s' % err)
        self.net.api(ytm.rate_request(it['id'], rating), ytm.parse_ok, done, 'rate')

    def open_yt_library(self, key):
        if key == 'yt:liked':
            return self.open_item({'kind': 'playlist', 'id': ytm.LIKED_MUSIC,
                                   'title': u'Liked music', 'sub': u'', 'thumb': u''})
        for k, title, bid in ytm.LIBRARY:
            if 'yt:' + k == key:
                break
        else:
            return
        pg = {'type': 'list', 'title': title, 'items': [], 'loading': 1, 'key': key,
              'empty': u'Nothing here on your account yet.'}
        self.ui.push(pg)

        def done(res, err, pg=pg):
            pg['loading'] = 0
            if err:
                pg['error'] = u'Could not load: %s' % err
            else:
                items = []
                for sh in res[0]:
                    items.extend([i for i in sh['items'] if i['kind'] != 'other'])
                pg['items'] = items
                if k == 'playlists':
                    self.yt_playlists = [i for i in items if i['kind'] == 'playlist']
            self.redraw()
        self.player.streams.session(
            lambda: self.net.api(ytm.library_request(bid), ytm.parse_library, done, 'page:lib'))

    def add_to_yt_playlist(self, it):
        def chosen(pls):
            names = [p['title'] for p in pls]
            j = self.choose(u'Add to playlist', names + [u'New playlist...'])
            if j is None or j < 0:
                return
            if j == len(names):
                name = self.query_text(u'Playlist name', u'')
                if not name or not name.strip():
                    return

                def made(res, err, name=name.strip()):
                    if err:
                        self.note(u'Could not create: %s' % err)
                    else:
                        self.yt_playlists = None
                        self.note(u'Made %s' % name)
                self.net.api(ytm.playlist_create_request(name.strip(), it['id']),
                             ytm.parse_playlist_create, made, 'pledit')
                return
            pl = pls[j]

            def added(res, err, pl=pl):
                self.note(err and u'Not added: %s' % err or u'Added to %s' % pl['title'])
            self.net.api(ytm.playlist_add_request(pl['id'], it['id']),
                         ytm.parse_playlist_edit, added, 'pledit')
        if self.yt_playlists is not None:
            return chosen(self.yt_playlists)
        self.note(u'Loading your playlists')

        def got(res, err):
            if err:
                self.note(u'Could not load your playlists: %s' % err)
                return
            pls = []
            for sh in res[0]:
                pls.extend([i for i in sh['items'] if i['kind'] == 'playlist' and i.get('id')])
            # the first grid entry is 'New playlist' on some answers: no id, skipped
            self.yt_playlists = pls
            chosen(pls)
        self.net.api(ytm.library_request('FEmusic_liked_playlists'), ytm.parse_library, got,
                     'pledit')

    def queue_menu(self, i):
        pl = self.player
        if not (0 <= i < len(pl.queue)):
            return
        it = pl.queue[i]
        opts = [u'Play now', u'Play next', u'Move up', u'Move down', u'Remove from queue']
        if i == pl.index:
            opts = [u'Move up', u'Move down']
        k = self.choose(it.get('title'), opts)
        if k is None or k < 0:
            return
        o = opts[k]
        if o == u'Play now':
            pl.jump(i)
        elif o == u'Play next':
            if i != pl.index + 1:
                pl.queue.pop(i)
                if i < pl.index:
                    pl.index -= 1
                pl.queue.insert(pl.index + 1, it)
                pl._drop_prefetch()
                pl.changed()
        elif o == u'Move up':
            pl.move(i, -1)
        elif o == u'Move down':
            pl.move(i, 1)
        elif o == u'Remove from queue':
            pl.remove(i)

    def play_list(self, items, shuffle=0, start=0):
        items = [it for it in items if it.get('kind') in ('song', 'video')]
        if not items:
            return
        if shuffle:
            items = list(items)
            random.shuffle(items)
            start = 0
        self.player.play_queue(items, start)

    def play_playlist_id(self, plid, title=u''):
        """Album / playlist play button: the queue from the server."""
        self.note(u'Loading %s' % (title or u'playlist'))

        def done(res, err):
            if err or not res:
                self.note(u'Could not load: %s' % (err or u'empty'))
                return
            self.player.play_queue(res, 0)
        self.net.api(ytm.next_request(None, plid), ytm.parse_next, done, 'radio')

    # ------------------------------------------------------------ actions
    def action(self, a):
        try:
            self._action(a)
        except Exception:
            self.log('action %r failed: %s' % (a[0], net._exc()))
            self.note(u'Something went wrong')
        self.redraw()

    def _action(self, a):
        ui = self.ui
        kind = a[0]
        pg = ui.page()
        if kind == 'back':
            if not ui.back():
                self.quit()
        elif kind == 'tab':
            ui.stack = []
            ui.overlay = None
            if ui.tab == a[1]:
                ui.roots[a[1]]['scroll'] = 0
            ui.tab = a[1]
            self.load_root(a[1])
        elif kind == 'search':
            for p in ui.stack:
                if p['type'] == 'search':
                    while ui.stack[-1] is not p:
                        ui.stack.pop()
                    return
            ui.push({'type': 'search', 'query': u'', 'filter': 'songs', 'items': []})
            self._action(('query',))
        elif kind == 'query':
            q = self.query_text(u'Search', pg.get('query') or u'')
            if q is not None and q.strip():
                pg['query'] = q.strip()
                self.run_search(pg)
        elif kind == 'filter':
            pg['filter'] = a[1]
            self.run_search(pg)
        elif kind == 'recent':
            pg['query'] = a[1]
            self.run_search(pg)
        elif kind == 'more':
            self.run_search(pg, 1)
        elif kind == 'retry':
            if pg['type'] in ('home', 'explore'):
                pg['shelves'] = None
                self.load_root(pg['type'])
            elif pg['type'] == 'detail':
                self.load_detail(pg)
            elif pg['type'] == 'search':
                self.run_search(pg)
        elif kind == 'open':
            self.open_item(a[1])
        elif kind == 'playitem':
            it = a[1]
            self.play_playlist_id(it['plid'], it.get('title'))
        elif kind == 'playall':
            self.play_list(ui.page_tracks(pg), a[1])
        elif kind == 'itemmenu':
            self.item_menu(a[1])
        elif kind == 'toggle':
            self.player.toggle()
        elif kind == 'next':
            self.player.next()
        elif kind == 'prev':
            self.player.prev()
        elif kind == 'now':
            ui.overlay = 'now'
        elif kind == 'close':
            if ui.now_tab:
                ui.now_tab = None
            else:
                ui.overlay = None
        elif kind == 'queue':
            ui.overlay = 'now'
            ui.now_tab = 'queue'
            ui.now_pg['scroll'] = max(0, (self.player.index - 1) * ui.u(60))
        elif kind == 'jump':
            self.player.jump(a[1])
        elif kind == 'like':
            if a[1].get('id'):
                on = self.store.toggle_like(a[1])
                self.note(on and u'Added to Liked songs' or u'Removed from Liked songs')
                self.rate(a[1], on and 'like' or 'none')
        elif kind == 'vol':
            self.change_volume(a[1])
        elif kind == 'lib':
            self.open_library(a[1])
        elif kind == 'appmenu':
            self.app_menu()
        elif kind == 'chip':
            home = ui.roots['home']
            if home.get('chip') is a[1]:
                home['chip'] = None
            else:
                home['chip'] = a[1]
            home['shelves'] = None
            home['scroll'] = 0
            home['rows'] = {}
            self.load_root('home')
        elif kind == 'shelf':
            sh = a[1]
            ui.push({'type': 'list', 'title': sh['title'], 'items': sh['items'], 'key': 'shelf'})
        elif kind == 'homemore':
            self.home_more()
        elif kind == 'suggest':
            pg['query'] = a[1]
            self.run_search(pg)
        elif kind == 'nowtab':
            ui.now_tab = ui.now_tab != a[1] and a[1] or None
            ui.now_pg['scroll'] = 0
            if ui.now_tab == 'lyrics':
                self.want_lyrics()
            elif ui.now_tab == 'related':
                self.want_related()
        elif kind == 'shuffle':
            self.player.set_shuffle(not self.player.shuffle)
            self.note(self.player.shuffle and u'Shuffle on' or u'Shuffle off')
        elif kind == 'repeat':
            r = self.player.cycle_repeat()
            self.note({'off': u'Repeat off', 'all': u'Repeat all', 'one': u'Repeat one'}[r])
        elif kind == 'dislike':
            it = a[1]
            if it.get('id') and self.store.liked(it['id']):
                self.store.toggle_like(it)
            if it.get('id'):
                self.rate(it, 'dislike')
            self.note(u'Skipped')
            self.player.next()
        elif kind == 'playermenu':
            self.player_menu()
        elif kind == 'qmenu':
            self.queue_menu(a[1])

    def retry_failed(self):
        """After a new access point: reload what failed."""
        for key in ('home', 'explore'):
            pg = self.ui.roots[key]
            if pg.get('error'):
                pg['shelves'] = None
                if key == self.ui.tab and not self.ui.stack:
                    self.load_root(key)
        pg = self.ui.page()
        if pg.get('error') and pg['type'] == 'detail':
            self.load_detail(pg)
        elif pg.get('error') and pg['type'] == 'search':
            self.run_search(pg)

    def open_item(self, it):
        k = it.get('kind')
        if k in ('song', 'video'):
            if self.ui.page()['type'] in ('list', 'detail'):
                # a song inside a list: play the list from there
                tracks = self.ui.page_tracks(self.ui.page())
                ids = [t['id'] for t in tracks]
                if it['id'] in ids:
                    self.play_list(tracks, 0, ids.index(it['id']))
                    return
            self.play_radio(it)
        elif k in ('album', 'playlist', 'artist', 'mood') and it.get('id'):
            pg = {'type': 'detail', 'item': it, 'data': None}
            self.ui.push(pg)
            self.load_detail(pg)
        elif k == 'playlist' and it.get('plid'):
            self.play_playlist_id(it['plid'], it.get('title'))

    def item_menu(self, it):
        if it.get('kind') not in ('song', 'video'):
            if it.get('plid'):
                i = self.choose(it.get('title'), [u'Play', u'Open'])
                if i == 0:
                    self.play_playlist_id(it['plid'], it.get('title'))
                elif i == 1:
                    self.open_item(it)
            else:
                self.open_item(it)
            return
        liked = self.store.liked(it['id'])
        opts = [u'Play now', u'Play next', u'Add to queue', u'Start radio',
                liked and u'Remove from Liked songs' or u'Like',
                u'Add to playlist...', self.dl_label(it)]
        pg = self.ui.page()
        if pg['type'] == 'list' and pg.get('key', '').startswith('pl:'):
            opts.append(u'Remove from this playlist')
        i = self.choose(it.get('title'), opts)
        if i is None or i < 0:
            return
        if i == 0:
            self.player.play_queue([it])
        elif i == 1:
            self.player.add_next(it)
            self.note(u'Plays next')
        elif i == 2:
            self.player.add_last(it)
            self.note(u'Added to the queue')
        elif i == 3:
            self.play_radio(it)
        elif i == 4:
            on = self.store.toggle_like(it)
            self.note(on and u'Added to Liked songs' or u'Removed from Liked songs')
            self.rate(it, on and 'like' or 'none')
        elif i == 5:
            self.add_to_playlist(it)
        elif i == 6:
            self.toggle_download(it)
        elif i == 7:
            self.store.remove_from_playlist(pg['key'][3:], it['id'])
            pg['items'] = self.store.playlist(pg['key'][3:])['items']

    def open_library(self, key):
        st = self.store.data
        if key == 'likes':
            pg = {'type': 'list', 'title': u'Liked songs', 'items': st['likes'],
                  'empty': u'Tap the heart on the player to like a song.'}
        elif key == 'history':
            pg = {'type': 'list', 'title': u'History', 'items': st['history']}
        elif key == 'cached':
            items = []
            for it in st['history']:
                if self.player.cached(it['id']):
                    items.append(it)
            pg = {'type': 'list', 'title': u'On this phone', 'items': items,
                  'empty': u'Songs you play are kept here for offline listening.'}
        elif key == 'local':
            items = self.scan_local()
            pg = {'type': 'list', 'title': u'On this phone', 'items': items,
                  'empty': u'No music found in %s. Change the folders in Settings.' % self.dirs_sub()}
        elif key == 'downloads':
            pg = {'type': 'list', 'title': u'Downloads', 'items': list(self.player.downloads()),
                  'empty': u'Use Download in a song\'s ... menu to keep it for offline listening.'}
        elif key == 'settings':
            pg = {'type': 'settings', 'title': u'Settings', 'sub': u'RetroYTM %s' % self.version}
        elif key.startswith('set:'):
            self.setting_action(key)
            return
        elif key.startswith('yt:'):
            self.open_yt_library(key)
            return
        elif key == 'newpl':
            name = self.query_text(u'Playlist name', u'')
            if name and name.strip():
                self.store.create_playlist(name.strip())
            return
        elif key.startswith('pl:'):
            p = self.store.playlist(key[3:])
            if p is None:
                return
            pg = {'type': 'list', 'title': p['name'], 'items': p['items'],
                  'empty': u'Add songs with the ... button next to a song.'}
        else:
            return
        pg['key'] = key
        self.ui.push(pg)

    def app_menu(self):
        opts = [u'Settings', u'Access point...', u'Clear the song cache', u'About', u'Exit']
        pg = self.ui.page()
        if pg['type'] == 'list' and pg.get('key', '').startswith('pl:'):
            opts.insert(0, u'Delete this playlist')
        i = self.choose(u'RetroYTM', opts)
        if i is None or i < 0:
            return
        o = opts[i]
        if o == u'Exit':
            self.quit()
        elif o == u'Settings':
            self.open_library('settings')
        elif o == u'Access point...':
            if self.pick_ap():
                self.retry_failed()
        elif o == u'About':
            self.note(u'RetroYTM %s: unofficial, sign-in optional' % self.version)
        elif o == u'Delete this playlist':
            self.store.remove_playlist(pg['key'][3:])
            self.ui.back()
        elif o == u'Clear the song cache':
            n = self.player.clear_cache()
            self.note(u'Removed %d songs' % n)
