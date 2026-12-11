# appcore: what the buttons do. Loads pages through Net + ytm, starts
# playback, handles the item menu and the library. The platform part (the
# phone in retroytm.py, the PC preview/tests) subclasses AppCore and
# provides: query_text, choose, note, thumb, redraw, quit, volume_frac,
# change_volume. Python 2.5 compatible.
import random

import net
import ytm

VERSION = u'0.2.0'


class AppCore(object):
    version = VERSION

    def __init__(self, net_, player, store, log=None):
        self.net = net_
        self.player = player
        self.store = store
        self._log = log
        self.ui = None
        player.listeners.append(self.redraw)

    def log(self, s):
        if self._log:
            self._log(s)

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

    def redraw(self):
        pass

    def quit(self):
        pass

    def pick_ap(self):
        """Lets the user choose the access point. 1 = changed."""
        return 0

    def volume_frac(self):
        return 0.5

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
            reqs = [ytm.home_request(), ytm.browse_request('FEmusic_new_releases')]
        else:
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
        self.redraw()

    # ------------------------------------------------------------ playback
    def play_radio(self, item):
        """Plays a song now and fills the queue with its radio."""
        self.player.play_queue([item])
        vid = item['id']

        def done(res, err, vid=vid):
            cur = self.player.current()
            if err or not res or cur is None or cur['id'] != vid:
                return
            self.player.set_queue_tail(res)
        self.net.cancel('radio')
        self.net.api(ytm.next_request(vid), ytm.parse_next, done, 'radio', net.PRI_UI)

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
            ui.overlay = None
        elif kind == 'queue':
            ui.overlay = 'queue'
            ui.queue_page = {'scroll': max(0, (self.player.index - 1) * ui.u(64))}
        elif kind == 'jump':
            self.player.jump(a[1])
        elif kind == 'like':
            if a[1].get('id'):
                on = self.store.toggle_like(a[1])
                self.note(on and u'Added to Liked songs' or u'Removed from Liked songs')
        elif kind == 'vol':
            self.change_volume(a[1])
        elif kind == 'lib':
            self.open_library(a[1])
        elif kind == 'appmenu':
            self.app_menu()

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
                u'Add to playlist...']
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
        elif i == 5:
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
        elif i == 6:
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
        opts = [u'Access point...', u'Clear the song cache', u'About', u'Exit']
        pg = self.ui.page()
        if pg['type'] == 'list' and pg.get('key', '').startswith('pl:'):
            opts.insert(0, u'Delete this playlist')
        i = self.choose(u'RetroYTM', opts)
        if i is None or i < 0:
            return
        o = opts[i]
        if o == u'Exit':
            self.quit()
        elif o == u'Access point...':
            if self.pick_ap():
                self.retry_failed()
        elif o == u'About':
            self.note(u'RetroYTM %s: no account, library on this phone' % self.version)
        elif o == u'Delete this playlist':
            self.store.remove_playlist(pg['key'][3:])
            self.ui.back()
        elif o == u'Clear the song cache':
            n = self.player.clear_cache()
            self.note(u'Removed %d songs' % n)
