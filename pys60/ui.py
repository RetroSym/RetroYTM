# ui: the RetroYTM screen, drawn on a PyS60 2.0 Canvas (or, for the PC
# previews, on any object with the same drawing calls). Dark music-app look:
# top bar, pages of shelves (rows of cards) and lists, a mini player above
# the bottom tabs Home / Explore / Library, and a full-screen now-playing
# page. Touch: tap, drag to scroll (rows scroll sideways), long press for the
# item menu. Python 2.5 compatible.
import time

BG = 0x0F0F12
BAR = 0x17171C
CARD = 0x24242B
CARD2 = 0x2E2E37
FG = 0xFFFFFF
SUB = 0xA8A8B3
DIM = 0x6C6C78
ACC = 0x3DDC97          # accent (teal green)
ONACC = 0x0B1F17
ERR = 0xFF7A7A

TABS = ((u'Home', 'home'), (u'Explore', 'explore'), (u'Library', 'library'))
FILTERS = ((u'Songs', 'songs'), (u'Videos', 'videos'), (u'Albums', 'albums'),
           (u'Artists', 'artists'), (u'Playlists', 'playlists'))
SEP = u' \u2022 '


def clean(s):
    """Text the phone's fonts can draw: no surrogates (emoji), no controls."""
    s = u'%s' % (s or u'')
    out = []
    for ch in s:
        o = ord(ch)
        if o < 32 or 0xD800 <= o <= 0xDFFF or o > 0xFFFF:
            continue
        out.append(ch)
    return u''.join(out).strip()


def songs(n):
    if n == 1:
        return u'1 song'
    return u'%d songs' % n


def fmt_time(secs):
    secs = int(secs or 0)
    return u'%d:%02d' % (secs // 60, secs % 60)


class Painter(object):
    """Font sizes in pixels, y = top of the text line."""

    def __init__(self, c, flags=None, wcache=None):
        self.c = c
        self.flags = flags          # (normal, bold) font flags or None
        if wcache is None:
            wcache = {}
        self.wcache = wcache

    def font(self, size, bold=0):
        if self.flags is not None:
            return (u'normal', int(size), self.flags[bold and 1 or 0])
        return (u'normal', int(size))

    def text(self, x, y, s, color, size, bold=0):
        base = int(y + size * 0.82)
        try:
            self.c.text((int(x), base), s, fill=color, font=self.font(size, bold))
        except Exception:
            self.c.text((int(x), base), s, fill=color)

    def width(self, s, size, bold=0):
        k = (s, size, bold)
        w = self.wcache.get(k)
        if w is not None:
            return w
        try:
            box = self.c.measure_text(s, font=self.font(size, bold))[0]
            w = box[2] - box[0]
        except Exception:
            w = int(len(s) * size * 0.55)
        if len(self.wcache) > 3000:
            self.wcache = {}
        self.wcache[k] = w
        return w

    def fit(self, s, size, maxw, bold=0):
        s = clean(s)
        if maxw <= 0:
            return u''
        if self.width(s, size, bold) <= maxw:
            return s
        lo, hi = 0, len(s)
        while lo < hi:          # longest prefix that fits with '..'
            mid = (lo + hi + 1) // 2
            if self.width(s[:mid] + u'..', size, bold) <= maxw:
                lo = mid
            else:
                hi = mid - 1
        return s[:lo].rstrip() + u'..'

    def rect(self, x1, y1, x2, y2, fill):
        self.c.rectangle((int(x1), int(y1), int(x2), int(y2)), outline=fill, fill=fill)

    def frame(self, x1, y1, x2, y2, color, width=1):
        try:
            self.c.rectangle((int(x1), int(y1), int(x2), int(y2)), outline=color,
                             width=int(width))
        except Exception:
            self.c.rectangle((int(x1), int(y1), int(x2), int(y2)), outline=color)

    def rrect(self, x1, y1, x2, y2, r, fill):
        r = int(min(r, (x2 - x1) // 2, (y2 - y1) // 2))
        if r < 2:
            return self.rect(x1, y1, x2, y2, fill)
        x1, y1, x2, y2 = int(x1), int(y1), int(x2), int(y2)
        self.rect(x1 + r, y1, x2 - r, y2, fill)
        self.rect(x1, y1 + r, x2, y2 - r, fill)
        d = 2 * r
        for cx, cy in ((x1, y1), (x2 - d, y1), (x1, y2 - d), (x2 - d, y2 - d)):
            self.c.ellipse((cx, cy, cx + d, cy + d), outline=fill, fill=fill)

    def circle(self, cx, cy, r, fill):
        self.c.ellipse((int(cx - r), int(cy - r), int(cx + r), int(cy + r)),
                       outline=fill, fill=fill)

    def ring(self, cx, cy, r, color, width=2):
        try:
            self.c.ellipse((int(cx - r), int(cy - r), int(cx + r), int(cy + r)),
                           outline=color, width=int(width))
        except Exception:
            self.c.ellipse((int(cx - r), int(cy - r), int(cx + r), int(cy + r)),
                           outline=color)

    def poly(self, pts, fill):
        flat = [(int(x), int(y)) for x, y in pts]
        self.c.polygon(flat, outline=fill, fill=fill)

    def line(self, pts, color, width=2):
        flat = [(int(x), int(y)) for x, y in pts]
        try:
            self.c.line(flat, outline=color, width=int(width))
        except Exception:
            self.c.line(flat, outline=color)

    def image(self, img, x, y):
        try:
            self.c.blit(img, target=(int(x), int(y)))
        except Exception:
            pass


# ------------------------------------------------------------------ icons

def icon(p, name, cx, cy, s, color):
    """Simple vector icons, s = size in pixels."""
    h = s / 2.0
    if name == 'play':
        p.poly([(cx - h * 0.6, cy - h * 0.8), (cx + h * 0.85, cy), (cx - h * 0.6, cy + h * 0.8)], color)
    elif name == 'pause':
        w = s * 0.22
        p.rect(cx - h * 0.65, cy - h * 0.8, cx - h * 0.65 + w, cy + h * 0.8, color)
        p.rect(cx + h * 0.65 - w, cy - h * 0.8, cx + h * 0.65, cy + h * 0.8, color)
    elif name in ('next', 'prev'):
        d = name == 'next' and 1 or -1
        p.poly([(cx - d * h * 0.75, cy - h * 0.7), (cx + d * h * 0.4, cy),
                (cx - d * h * 0.75, cy + h * 0.7)], color)
        bx = cx + d * h * 0.45
        p.rect(min(bx, bx + d * s * 0.16), cy - h * 0.7, max(bx, bx + d * s * 0.16), cy + h * 0.7, color)
    elif name == 'search':
        r = s * 0.3
        p.ring(cx - s * 0.08, cy - s * 0.08, r, color, max(2, int(s / 10)))
        p.line([(cx + r * 0.55, cy + r * 0.55), (cx + h * 0.9, cy + h * 0.9)], color, max(2, int(s / 8)))
    elif name == 'back':
        p.line([(cx + h * 0.7, cy), (cx - h * 0.7, cy)], color, max(2, int(s / 9)))
        p.line([(cx - h * 0.05, cy - h * 0.65), (cx - h * 0.7, cy), (cx - h * 0.05, cy + h * 0.65)],
               color, max(2, int(s / 9)))
    elif name == 'down':
        p.line([(cx - h * 0.7, cy - h * 0.3), (cx, cy + h * 0.35), (cx + h * 0.7, cy - h * 0.3)],
               color, max(2, int(s / 9)))
    elif name == 'more':
        for k in (-1, 0, 1):
            p.circle(cx, cy + k * s * 0.3, max(2, s * 0.08), color)
    elif name == 'home':
        p.poly([(cx - h * 0.85, cy - h * 0.05), (cx, cy - h * 0.85), (cx + h * 0.85, cy - h * 0.05)], color)
        p.rect(cx - h * 0.6, cy - h * 0.1, cx + h * 0.6, cy + h * 0.8, color)
    elif name == 'explore':
        p.ring(cx, cy, h * 0.85, color, max(2, int(s / 11)))
        p.poly([(cx + h * 0.45, cy - h * 0.45), (cx + h * 0.12, cy + h * 0.12), (cx - h * 0.12, cy - h * 0.12)], color)
        p.poly([(cx - h * 0.45, cy + h * 0.45), (cx + h * 0.12, cy + h * 0.12), (cx - h * 0.12, cy - h * 0.12)], color)
    elif name == 'library':
        for k in range(3):
            x = cx - h * 0.75 + k * h * 0.42
            p.rect(x, cy - h * 0.8 + (k == 2 and h * 0.15 or 0), x + h * 0.26, cy + h * 0.8, color)
        p.poly([(cx + h * 0.35, cy - h * 0.65), (cx + h * 0.6, cy - h * 0.72),
                (cx + h * 0.95, cy + h * 0.72), (cx + h * 0.7, cy + h * 0.8)], color)
    elif name in ('heart', 'heart_on'):
        r = s * 0.24
        if name == 'heart_on':
            p.circle(cx - r * 0.9, cy - r * 0.4, r, color)
            p.circle(cx + r * 0.9, cy - r * 0.4, r, color)
            p.poly([(cx - r * 1.85, cy - r * 0.15), (cx + r * 1.85, cy - r * 0.15), (cx, cy + r * 2)], color)
        else:
            w = max(2, int(s / 12))
            p.ring(cx - r * 0.9, cy - r * 0.4, r, color, w)
            p.ring(cx + r * 0.9, cy - r * 0.4, r, color, w)
            p.line([(cx - r * 1.8, cy), (cx, cy + r * 2), (cx + r * 1.8, cy)], color, w)
    elif name == 'queue':
        for k in range(3):
            y = cy - h * 0.6 + k * h * 0.55
            p.rect(cx - h * 0.8, y, cx + h * 0.3, y + s * 0.09, color)
        p.poly([(cx + h * 0.45, cy + h * 0.05), (cx + h * 0.95, cy + h * 0.4), (cx + h * 0.45, cy + h * 0.75)], color)
    elif name == 'shuffle':
        w = max(2, int(s / 10))
        p.line([(cx - h * 0.8, cy - h * 0.5), (cx - h * 0.3, cy - h * 0.5), (cx + h * 0.3, cy + h * 0.5),
                (cx + h * 0.7, cy + h * 0.5)], color, w)
        p.line([(cx - h * 0.8, cy + h * 0.5), (cx - h * 0.3, cy + h * 0.5), (cx + h * 0.3, cy - h * 0.5),
                (cx + h * 0.7, cy - h * 0.5)], color, w)
        p.poly([(cx + h * 0.6, cy - h * 0.8), (cx + h * 0.95, cy - h * 0.5), (cx + h * 0.6, cy - h * 0.2)], color)
        p.poly([(cx + h * 0.6, cy + h * 0.2), (cx + h * 0.95, cy + h * 0.5), (cx + h * 0.6, cy + h * 0.8)], color)
    elif name == 'plus':
        w = max(2, s * 0.12)
        p.rect(cx - h * 0.75, cy - w / 2, cx + h * 0.75, cy + w / 2, color)
        p.rect(cx - w / 2, cy - h * 0.75, cx + w / 2, cy + h * 0.75, color)
    elif name == 'minus':
        w = max(2, s * 0.12)
        p.rect(cx - h * 0.75, cy - w / 2, cx + h * 0.75, cy + w / 2, color)
    elif name == 'note':
        p.circle(cx - h * 0.3, cy + h * 0.45, h * 0.32, color)
        p.rect(cx - h * 0.02, cy - h * 0.8, cx + h * 0.14, cy + h * 0.45, color)
        p.poly([(cx + h * 0.14, cy - h * 0.8), (cx + h * 0.7, cy - h * 0.45), (cx + h * 0.14, cy - h * 0.3)], color)


# ------------------------------------------------------------------ the UI

class Ui(object):
    def __init__(self, app, w=360, h=640):
        self.app = app
        self.w = w
        self.h = h
        self.tab = 'home'
        self.stack = []          # pages over the tab root
        self.roots = {'home': {'type': 'home', 'scroll': 0, 'shelves': None, 'loading': 0},
                      'explore': {'type': 'explore', 'scroll': 0, 'shelves': None, 'loading': 0},
                      'library': {'type': 'library', 'scroll': 0}}
        self.hits = []
        self.rows = {}           # row id -> (x scroll, content width, y1, y2)
        self.down = None         # (x, y, t)
        self.drag = None         # 'v', ('h', row id) or 'seek'
        self.last = None
        self.max_scroll = 0
        self.toast = None        # (text, until)
        self.overlay = None      # 'now' or 'queue' or None
        self.wcache = {}         # text widths

    # ------------------------------------------------------------ pages
    def page(self):
        if self.stack:
            return self.stack[-1]
        return self.roots[self.tab]

    def push(self, pg):
        pg.setdefault('scroll', 0)
        self.stack.append(pg)
        self.overlay = None

    def back(self):
        """1 if something was closed, 0 at the root (= leave the app)."""
        if self.overlay == 'queue':
            self.overlay = 'now'
            return 1
        if self.overlay:
            self.overlay = None
            return 1
        if self.stack:
            self.stack.pop()
            return 1
        if self.tab != 'home':
            self.tab = 'home'
            return 1
        return 0

    def show_toast(self, text, secs=2.5):
        self.toast = (clean(text), time.time() + secs)

    # ------------------------------------------------------------ geometry
    def u(self, v):
        return int(v * self.w / 360.0)

    def areas(self):
        """(content top, content bottom, mini player top, tabs top)."""
        tabs = self.h - self.u(56)
        mini = tabs
        if self.app.player.current() is not None:
            mini = tabs - self.u(60)
        return self.u(52), mini, mini, tabs

    # ------------------------------------------------------------ drawing
    def draw(self, c):
        p = Painter(c, getattr(self.app, 'font_flags', None), self.wcache)
        self.p = p
        self.hits = []
        w, h = self.w, self.h
        p.rect(0, 0, w, h, BG)
        if self.overlay == 'now':
            self.draw_now(p)
        elif self.overlay == 'queue':
            self.draw_queue(p)
        else:
            top, bottom, mini, tabs = self.areas()
            self.content_box = (top, bottom)
            self.draw_page(p, top, bottom)
            self.draw_topbar(p)
            if mini < tabs:
                self.draw_mini(p, mini, tabs)
            self.draw_tabs(p, tabs)
        if self.toast and time.time() < self.toast[1]:
            s = self.u(13)
            t = p.fit(self.toast[0], s, w - self.u(48))
            tw = p.width(t, s)
            y = self.h - self.u(150)
            p.rrect((w - tw) // 2 - self.u(14), y, (w + tw) // 2 + self.u(14), y + self.u(34),
                    self.u(16), CARD2)
            p.text((w - tw) // 2, y + self.u(9), t, FG, s)

    def hit(self, box, action):
        self.hits.append((box, action))

    def draw_topbar(self, p):
        w = self.w
        hh = self.u(52)
        p.rect(0, 0, w, hh, BG)
        pg = self.page()
        x = self.u(14)
        if self.stack:
            icon(p, 'back', self.u(26), hh // 2, self.u(22), FG)
            self.hit((0, 0, self.u(52), hh), ('back',))
            x = self.u(52)
        title = self.page_title(pg)
        if pg['type'] == 'search':
            # the search field
            bx1, bx2 = x, w - self.u(56)
            p.rrect(bx1, self.u(8), bx2, hh - self.u(8), self.u(18), CARD)
            icon(p, 'search', bx1 + self.u(20), hh // 2, self.u(18), SUB)
            q = pg.get('query') or u''
            t = q and p.fit(q, self.u(15), bx2 - bx1 - self.u(44)) or u'Search songs, artists...'
            p.text(bx1 + self.u(38), hh // 2 - self.u(9), t, q and FG or DIM, self.u(15))
            self.hit((bx1, 0, bx2, hh), ('query',))
        else:
            size = self.u(20)
            if not self.stack:
                # app name on the tab roots
                icon(p, 'note', x + self.u(11), hh // 2, self.u(22), ACC)
                p.text(x + self.u(28), hh // 2 - self.u(11), u'RetroYTM', FG, size, 1)
            else:
                p.text(x, hh // 2 - self.u(11), p.fit(title, size, w - x - self.u(100)), FG, size, 1)
            icon(p, 'search', w - self.u(72), hh // 2, self.u(22), FG)
            self.hit((w - self.u(96), 0, w - self.u(48), hh), ('search',))
        icon(p, 'more', w - self.u(24), hh // 2, self.u(20), FG)
        self.hit((w - self.u(48), 0, w, hh), ('appmenu',))

    def page_title(self, pg):
        t = pg['type']
        if t == 'detail':
            return (pg.get('data') or {}).get('title') or pg['item'].get('title') or u''
        if t == 'list':
            return pg.get('title') or u''
        if t == 'search':
            return u'Search'
        return {'home': u'Home', 'explore': u'Explore', 'library': u'Library'}.get(t, u'')

    def draw_tabs(self, p, y):
        w = self.w
        p.rect(0, y, w, self.h, BAR)
        n = len(TABS)
        for i in range(n):
            label, key = TABS[i]
            x1 = w * i // n
            x2 = w * (i + 1) // n
            on = (self.tab == key and not self.stack)
            col = on and FG or DIM
            cx = (x1 + x2) // 2
            if on:
                p.rrect(cx - self.u(28), y + self.u(6), cx + self.u(28), y + self.u(32), self.u(13), CARD2)
            icon(p, key, cx, y + self.u(19), self.u(20), on and ACC or col)
            s = self.u(11)
            p.text(cx - p.width(label, s) // 2, y + self.u(36), label, col, s)
            self.hit((x1, y, x2, self.h), ('tab', key))

    def draw_mini(self, p, y1, y2):
        w = self.w
        pl = self.app.player
        it = pl.current()
        p.rect(0, y1, w, y2, CARD)
        # progress line on top
        dur = pl.duration() or 1
        frac = min(1.0, pl.position() / float(dur))
        p.rect(0, y1, w, y1 + self.u(2), CARD2)
        p.rect(0, y1, int(w * frac), y1 + self.u(2), ACC)
        a = self.u(44)
        ax, ay = self.u(10), y1 + (y2 - y1 - a) // 2
        self.art(p, it, ax, ay, a)
        tx = ax + a + self.u(10)
        tw = w - tx - self.u(100)
        p.text(tx, y1 + self.u(11), p.fit(it.get('title'), self.u(15), tw, 1), FG, self.u(15), 1)
        sub = self.status_line(pl, it)
        p.text(tx, y1 + self.u(32), p.fit(sub, self.u(12), tw), pl.state == 'error' and ERR or SUB, self.u(12))
        cy = (y1 + y2) // 2
        bx = w - self.u(78)
        self.draw_playbtn(p, bx, cy, self.u(30), 0)
        self.hit((bx - self.u(24), y1, bx + self.u(24), y2), ('toggle',))
        icon(p, 'next', w - self.u(26), cy, self.u(22), FG)
        self.hit((w - self.u(50), y1, w, y2), ('next',))
        self.hit((0, y1, bx - self.u(24), y2), ('now',))

    def status_line(self, pl, it):
        if pl.state == 'error':
            return pl.message or u'cannot play'
        if pl.state == 'loading':
            b = pl.buffering()
            if b is not None:
                return u'Loading %d%%' % int(b * 100)
            return u'Loading...'
        return it.get('artist') or it.get('sub') or u''

    def draw_playbtn(self, p, cx, cy, size, big):
        pl = self.app.player
        r = size // 2
        if big:
            p.circle(cx, cy, r, FG)
            col = BG
        else:
            col = FG
        if pl.state == 'playing':
            icon(p, 'pause', cx, cy, int(size * (big and 0.45 or 0.75)), col)
        elif pl.state == 'loading':
            # three dots while buffering
            for k in (-1, 0, 1):
                p.circle(cx + k * size * 0.2, cy, max(2, size * 0.06), col)
        else:
            icon(p, 'play', cx + size * 0.04, cy, int(size * (big and 0.45 or 0.75)), col)

    def art(self, p, it, x, y, s, rounded=1):
        """Thumbnail of an item (or a placeholder) in an s x s square."""
        img = None
        if it and it.get('thumb'):
            img = self.app.thumb(it['thumb'], s)
        if img is not None:
            p.image(img, x, y)
            return
        p.rrect(x, y, x + s, y + s, rounded and self.u(4) or 0, CARD2)
        icon(p, 'note', x + s // 2, y + s // 2, s // 2, DIM)

    # ------------------------------------------------------------ pages
    def blocks(self, pg):
        """The page as a list of blocks: (kind, height, data)."""
        u = self.u
        out = []
        t = pg['type']
        if t == 'home':
            hist = self.app.store.data['history'][:12]
            if hist:
                out.append(('title', u(44), u'Recently played'))
                out.append(('row', u(184), ('hist', hist)))
            self.feed_blocks(pg, out)
        elif t == 'explore':
            self.feed_blocks(pg, out)
        elif t == 'library':
            st = self.app.store.data
            out.append(('title', u(44), u'Your library'))
            out.append(('lib', u(64), ('likes', u'Liked songs', songs(len(st['likes'])), 'heart_on')))
            out.append(('lib', u(64), ('history', u'History', songs(len(st['history'])), 'queue')))
            n = len([k for k in self.app.player.cache.keys()])
            out.append(('lib', u(64), ('cached', u'On this phone', songs(n) + u' saved', 'note')))
            out.append(('title', u(44), u'Playlists'))
            for pl in st['playlists']:
                out.append(('lib', u(64), ('pl:' + pl['name'], pl['name'], songs(len(pl['items'])), 'library')))
            out.append(('lib', u(64), ('newpl', u'New playlist', u'', 'plus')))
            out.append(('title', u(44), u'About'))
            out.append(('text', u(80), u'RetroYTM %s. Music search, radio and playback. '
                        u'Library, likes and playlists stay on this phone.' % self.app.version))
        elif t == 'search':
            out.append(('chips', u(48), ('filter', FILTERS, pg.get('filter') or 'songs')))
            if not pg.get('query'):
                recent = self.app.store.setting('searches', []) or []
                if recent:
                    out.append(('title', u(40), u'Recent searches'))
                    for q in recent[:10]:
                        out.append(('recent', u(48), q))
                else:
                    out.append(('text', u(60), u'Tap the search field to type.'))
            self.status_blocks(pg, out)
            for it in pg.get('items') or []:
                out.append(('item', u(64), it))
            if pg.get('cont') and pg.get('items'):
                out.append(('more', u(56), u'More results'))
        elif t == 'detail':
            d = pg.get('data')
            out.append(('header', u(236), pg))
            self.status_blocks(pg, out)
            if d:
                first = 1
                for sh in d['shelves']:
                    if sh['style'] == 'list':
                        if sh['title'] and not first:
                            out.append(('title', u(44), sh['title']))
                        for it in sh['items']:
                            out.append(('item', u(64), it))
                    else:
                        out.append(('title', u(44), sh['title']))
                        out.append(('row', u(184), (id(sh), sh['items'])))
                    first = 0
        elif t == 'list':
            items = pg['items']
            out.append(('listhead', u(72), pg))
            if not items:
                out.append(('text', u(60), pg.get('empty') or u'Nothing here yet.'))
            for it in items:
                out.append(('item', u(64), it))
        return out

    def feed_blocks(self, pg, out):
        u = self.u
        self.status_blocks(pg, out)
        for sh in pg.get('shelves') or []:
            items = sh['items']
            if items and items[0]['kind'] == 'mood':
                if sh['title']:
                    out.append(('title', u(44), sh['title']))
                for k in range(0, len(items), 2):
                    out.append(('moods', u(52), items[k:k + 2]))
                continue
            out.append(('title', u(44), sh['title']))
            if sh['style'] == 'list':
                for it in items[:8]:
                    out.append(('item', u(64), it))
            else:
                out.append(('row', u(184), (id(sh), items)))

    def status_blocks(self, pg, out):
        if pg.get('loading'):
            out.append(('text', self.u(60), u'Loading...'))
        elif pg.get('error'):
            out.append(('error', self.u(96), pg['error']))

    def draw_page(self, p, top, bottom):
        pg = self.page()
        bl = self.blocks(pg)
        total = 0
        for b in bl:
            total += b[1]
        self.max_scroll = max(0, total + self.u(12) - (bottom - top))
        if pg['scroll'] > self.max_scroll:
            pg['scroll'] = self.max_scroll
        if pg['scroll'] < 0:
            pg['scroll'] = 0
        y = top - pg['scroll']
        self.rows = {}
        for kind, bh, data in bl:
            if y + bh > top and y < bottom:
                self.draw_block(p, kind, y, bh, data, top, bottom)
            y += bh
        # cover what scrolled under the bars
        if self.max_scroll > 0 and total:
            # scroll indicator
            frac = pg['scroll'] / float(self.max_scroll)
            vh = bottom - top
            bar = max(self.u(30), vh * vh // (total + 1))
            by = top + int((vh - bar) * frac)
            p.rect(self.w - self.u(3), by, self.w, by + bar, CARD2)

    def draw_block(self, p, kind, y, bh, data, top, bottom):
        u = self.u
        w = self.w
        if kind == 'title':
            p.text(u(16), y + u(14), p.fit(data, u(19), w - u(32), 1), FG, u(19), 1)
        elif kind == 'text':
            self.wrap(p, data, u(16), y + u(12), w - u(32), u(14), SUB, 3)
        elif kind == 'error':
            self.wrap(p, data, u(16), y + u(8), w - u(32), u(14), ERR, 2)
            bx = u(16)
            p.rrect(bx, y + u(52), bx + u(96), y + u(86), u(17), CARD2)
            p.text(bx + u(28), y + u(61), u'Retry', FG, u(14), 1)
            self.hit((bx, y + u(52), bx + u(96), y + u(86)), ('retry',))
        elif kind == 'item':
            self.draw_item(p, data, y, bh)
        elif kind == 'row':
            self.draw_row(p, data[0], data[1], y, bh)
        elif kind == 'chips':
            self.draw_chips(p, data, y, bh)
        elif kind == 'recent':
            icon(p, 'search', u(30), y + bh // 2, u(18), DIM)
            p.text(u(56), y + u(14), p.fit(data, u(15), w - u(72)), FG, u(15))
            self.hit((0, y, w, y + bh), ('recent', data))
        elif kind == 'more':
            p.rrect(u(16), y + u(10), w - u(16), y + bh - u(6), u(20), CARD)
            t = data
            p.text((w - p.width(t, u(14))) // 2, y + u(20), t, FG, u(14), 1)
            self.hit((0, y, w, y + bh), ('more',))
        elif kind == 'lib':
            key, title, sub, ic = data
            p.rrect(u(16), y + u(8), u(64), y + u(56), u(6), CARD2)
            icon(p, ic, u(40), y + u(32), u(22), key == 'likes' and ACC or FG)
            p.text(u(78), y + u(12), p.fit(title, u(16), w - u(100), 1), FG, u(16), 1)
            if sub:
                p.text(u(78), y + u(34), sub, SUB, u(13))
            self.hit((0, y, w, y + bh), ('lib', key))
        elif kind == 'moods':
            cw = (w - u(16) * 2 - u(10)) // 2
            x = u(16)
            for it in data:
                p.rrect(x, y + u(4), x + cw, y + bh - u(4), u(6), CARD)
                col = it.get('color') or ACC
                p.rect(x, y + u(4) + u(6), x + u(5), y + bh - u(4) - u(6), col)
                p.text(x + u(16), y + u(17), p.fit(it['title'], u(14), cw - u(24), 1), FG, u(14), 1)
                self.hit((x, y, x + cw, y + bh), ('open', it))
                x += cw + u(10)
        elif kind == 'header':
            self.draw_header(p, data, y, bh)
        elif kind == 'listhead':
            pg = data
            p.text(u(16), y + u(6), p.fit(pg.get('title'), u(22), w - u(140), 1), FG, u(22), 1)
            p.text(u(16), y + u(36), songs(len(pg['items'])), SUB, u(13))
            if pg['items']:
                self.draw_round_btn(p, w - u(48), y + u(30), u(44), 'play', ('playall', 0))
                self.draw_round_btn(p, w - u(104), y + u(30), u(40), 'shuffle', ('playall', 1), 0)

    def wrap(self, p, text, x, y, maxw, size, color, lines):
        words = clean(text).split(u' ')
        cur = u''
        n = 0
        for wd in words:
            t = cur and cur + u' ' + wd or wd
            if p.width(t, size) <= maxw:
                cur = t
                continue
            if cur:
                p.text(x, y, cur, color, size)
                y += int(size * 1.35)
                n += 1
                if n >= lines:
                    return
            cur = wd
        if cur and n < lines:
            p.text(x, y, p.fit(cur, size, maxw), color, size)

    def draw_round_btn(self, p, cx, cy, size, ic, action, filled=1):
        if filled:
            p.circle(cx, cy, size // 2, ACC)
            icon(p, ic, cx + (ic == 'play' and size * 0.04 or 0), cy, int(size * 0.42), ONACC)
        else:
            p.circle(cx, cy, size // 2, CARD2)
            icon(p, ic, cx, cy, int(size * 0.5), FG)
        r = size // 2 + self.u(4)
        self.hit((cx - r, cy - r, cx + r, cy + r), action)

    def draw_item(self, p, it, y, bh):
        u = self.u
        w = self.w
        cur = self.app.player.current()
        playing = cur is not None and cur.get('id') == it.get('id')
        a = u(48)
        self.art(p, it, u(16), y + (bh - a) // 2, a, it['kind'] != 'artist')
        if it['kind'] == 'artist':
            pass
        tx = u(16) + a + u(12)
        tw = w - tx - u(48)
        p.text(tx, y + u(12), p.fit(it.get('title'), u(15), tw, 1), playing and ACC or FG, u(15), 1)
        sub = it.get('sub') or u''
        kind = it['kind']
        if kind in ('album', 'playlist', 'artist') and not sub:
            sub = kind.capitalize()
        if it.get('dur'):
            sub = sub and sub + SEP + it['dur'] or it['dur']
        p.text(tx, y + u(34), p.fit(sub, u(12), tw), SUB, u(12))
        icon(p, 'more', w - u(24), y + bh // 2, u(18), SUB)
        self.hit((w - u(48), y, w, y + bh), ('itemmenu', it))
        self.hit((0, y, w - u(48), y + bh), ('open', it))

    def draw_row(self, p, rid, items, y, bh):
        u = self.u
        card = u(132)
        gap = u(12)
        x0 = u(16)
        content = x0 * 2 + len(items) * (card + gap) - gap
        rs = self.page().setdefault('rows', {})
        sx = rs.get(rid, 0)
        maxx = max(0, content - self.w)
        sx = max(0, min(sx, maxx))
        rs[rid] = sx
        self.rows[rid] = (maxx, y, y + bh)
        for i in range(len(items)):
            it = items[i]
            x = x0 + i * (card + gap) - sx
            if x + card < 0 or x > self.w:
                continue
            self.art(p, it, x, y + u(4), card)
            if it['kind'] in ('album', 'playlist') and it.get('plid'):
                # small play button on the art
                bx, by = x + card - u(22), y + u(4) + card - u(22)
                p.circle(bx, by, u(15), 0x000000)
                icon(p, 'play', bx + u(1), by, u(13), FG)
                self.hit((bx - u(18), by - u(18), bx + u(18), by + u(18)), ('playitem', it))
            p.text(x, y + card + u(10), p.fit(it.get('title'), u(14), card, 1), FG, u(14), 1)
            sub = it.get('sub') or it['kind'].capitalize()
            p.text(x, y + card + u(29), p.fit(sub, u(12), card), SUB, u(12))
            self.hit((x, y, x + card, y + bh), ('open', it))

    def draw_chips(self, p, data, y, bh):
        u = self.u
        tag, chips, sel = data
        x = u(16)
        for label, key in chips:
            tw = p.width(label, u(13))
            cw = tw + u(26)
            on = key == sel
            p.rrect(x, y + u(8), x + cw, y + bh - u(8), u(16), on and FG or CARD)
            p.text(x + u(13), y + u(15), label, on and BG or FG, u(13))
            self.hit((x, y, x + cw, y + bh), (tag, key))
            x += cw + u(8)

    def draw_header(self, p, pg, y, bh):
        u = self.u
        w = self.w
        it = pg['item']
        d = pg.get('data') or {}
        a = u(150)
        x = (w - a) // 2
        art_item = {'thumb': d.get('thumb') or it.get('thumb')}
        if art_item['thumb'] and u'=w120-h120' in art_item['thumb']:
            art_item['thumb'] = art_item['thumb'].replace(u'=w120-h120', u'=w226-h226')
        self.art(p, art_item, x, y + u(8), a)
        title = d.get('title') or it.get('title') or u''
        sub = d.get('sub') or it.get('sub') or u''
        ty = y + a + u(16)
        t = p.fit(title, u(18), w - u(130), 1)
        p.text(u(16), ty, t, FG, u(18), 1)
        p.text(u(16), ty + u(24), p.fit(sub, u(12), w - u(130)), SUB, u(12))
        if d and self.page_tracks(pg):
            self.draw_round_btn(p, w - u(42), ty + u(22), u(48), 'play', ('playall', 0))
            self.draw_round_btn(p, w - u(98), ty + u(22), u(40), 'shuffle', ('playall', 1), 0)

    def page_tracks(self, pg):
        if pg['type'] == 'list':
            return pg['items']
        d = pg.get('data')
        if not d:
            return []
        for sh in d['shelves']:
            if sh['style'] == 'list':
                songs = [it for it in sh['items'] if it['kind'] in ('song', 'video')]
                if songs:
                    return songs
        return []

    # ------------------------------------------------------------ now playing
    def draw_now(self, p):
        u = self.u
        w, h = self.w, self.h
        pl = self.app.player
        it = pl.current() or {}
        icon(p, 'down', u(28), u(28), u(24), FG)
        self.hit((0, 0, u(60), u(56)), ('close',))
        t = u'Now playing'
        p.text((w - p.width(t, u(13))) // 2, u(18), t, SUB, u(13))
        icon(p, 'queue', w - u(28), u(28), u(24), FG)
        self.hit((w - u(60), 0, w, u(56)), ('queue',))
        a = w - u(60)
        ay = u(64)
        big = dict(it)
        if big.get('thumb'):
            big['thumb'] = big['thumb'].replace(u'=w120-h120', u'=w544-h544').replace(
                u'/mqdefault.jpg', u'/hqdefault.jpg')
        self.art(p, big, u(30), ay, a)
        y = ay + a + u(22)
        p.text(u(30), y, p.fit(it.get('title'), u(21), w - u(110), 1), FG, u(21), 1)
        p.text(u(30), y + u(30), p.fit(it.get('artist') or it.get('sub'), u(15), w - u(110)), SUB, u(15))
        liked = it.get('id') and self.app.store.liked(it['id'])
        icon(p, liked and 'heart_on' or 'heart', w - u(46), y + u(22), u(26), liked and ACC or FG)
        self.hit((w - u(76), y, w, y + u(52)), ('like', it))
        # seek bar
        y += u(70)
        bx1, bx2 = u(30), w - u(30)
        self.seekbar = (bx1, bx2, y - u(16), y + u(16))
        dur = pl.duration() or 1
        pos = pl.position()
        if self.drag == 'seek':
            pos = getattr(self, 'seek_pos', pos)
        avail = pl.available()
        p.rrect(bx1, y - u(2), bx2, y + u(2), u(2), CARD2)
        ax = bx1 + int((bx2 - bx1) * min(1.0, avail / float(dur)))
        p.rect(bx1, y - u(2), ax, y + u(2), DIM)
        px = bx1 + int((bx2 - bx1) * min(1.0, pos / float(dur)))
        p.rect(bx1, y - u(2), px, y + u(2), FG)
        p.circle(px, y, u(7), FG)
        self.hit((bx1 - u(10), y - u(20), bx2 + u(10), y + u(20)), ('seek',))
        p.text(bx1, y + u(12), fmt_time(pos), SUB, u(12))
        right = fmt_time(dur)
        p.text(bx2 - p.width(right, u(12)), y + u(12), right, SUB, u(12))
        msg = None
        if pl.state == 'error':
            msg = (pl.message or u'cannot play', ERR)
        elif pl.state == 'loading':
            b = pl.buffering()
            msg = (b is not None and u'Loading %d%%' % int(b * 100) or u'Loading...', SUB)
        elif pl.partial():
            msg = (u'Only the start of this song is available', SUB)
        if msg:
            t = p.fit(msg[0], u(12), w - u(120))
            p.text((w - p.width(t, u(12))) // 2, y + u(12), t, msg[1], u(12))
        # buttons
        y += u(66)
        cx = w // 2
        self.draw_playbtn(p, cx, y, u(72), 1)
        self.hit((cx - u(40), y - u(40), cx + u(40), y + u(40)), ('toggle',))
        icon(p, 'prev', cx - u(96), y, u(30), FG)
        self.hit((cx - u(136), y - u(36), cx - u(56), y + u(36)), ('prev',))
        icon(p, 'next', cx + u(96), y, u(30), FG)
        self.hit((cx + u(56), y - u(36), cx + u(136), y + u(36)), ('next',))
        # volume
        y += u(66)
        if y + u(20) < h:
            icon(p, 'minus', u(44), y, u(18), SUB)
            self.hit((0, y - u(22), u(88), y + u(22)), ('vol', -1))
            icon(p, 'plus', w - u(44), y, u(18), SUB)
            self.hit((w - u(88), y - u(22), w, y + u(22)), ('vol', 1))
            v = self.app.volume_frac()
            p.rrect(u(80), y - u(2), w - u(80), y + u(2), u(2), CARD2)
            p.rect(u(80), y - u(2), u(80) + int((w - u(160)) * v), y + u(2), SUB)

    def draw_queue(self, p):
        u = self.u
        w, h = self.w, self.h
        pl = self.app.player
        icon(p, 'down', u(28), u(28), u(24), FG)
        self.hit((0, 0, u(60), u(56)), ('back',))
        p.text(u(60), u(16), u'Up next', FG, u(19), 1)
        top = u(56)
        pg = self.queue_page
        bh = u(64)
        total = len(pl.queue) * bh
        self.max_scroll = max(0, total - (h - top))
        pg['scroll'] = max(0, min(pg['scroll'], self.max_scroll))
        y = top - pg['scroll']
        self.content_box = (top, h)
        for i in range(len(pl.queue)):
            if y + bh > top and y < h:
                it = pl.queue[i]
                if i == pl.index:
                    p.rect(0, y, w, y + bh, CARD)
                self.draw_item(p, it, y, bh)
                # replace the item's open action with a jump
                self.hits[-1] = ((0, y, w - u(48), y + bh), ('jump', i))
            y += bh
        p.rect(0, 0, w, top, BG)
        icon(p, 'down', u(28), u(28), u(24), FG)
        p.text(u(60), u(16), u'Up next', FG, u(19), 1)

    # ------------------------------------------------------------ input
    def find(self, x, y):
        for i in range(len(self.hits) - 1, -1, -1):
            (x1, y1, x2, y2), action = self.hits[i]
            if x1 <= x < x2 and y1 <= y < y2:
                return action
        return None

    def scroll_page(self):
        if self.overlay == 'queue':
            return self.queue_page
        if self.overlay:
            return None
        return self.page()

    def pointer(self, kind, x, y):
        """kind 'down' / 'drag' / 'up'. Returns 1 when a redraw is needed."""
        now = time.time()
        if kind == 'down':
            self.down = (x, y, now)
            self.last = (x, y)
            self.drag = None
            a = self.find(x, y)
            if a and a[0] == 'seek' and self.overlay == 'now':
                self.drag = 'seek'
                self.seek_to(x, 0)
                return 1
            return 0
        if self.down is None:
            return 0
        if kind == 'drag':
            dx = x - self.last[0]
            dy = y - self.last[1]
            self.last = (x, y)
            if self.drag == 'seek':
                self.seek_to(x, 0)
                return 1
            if self.drag is None:
                tx = abs(x - self.down[0])
                ty = abs(y - self.down[1])
                if tx < self.u(10) and ty < self.u(10):
                    return 0
                self.drag = 'v'
                if tx > ty:
                    for rid in self.rows.keys():
                        maxx, y1, y2 = self.rows[rid]
                        if y1 <= self.down[1] < y2 and maxx > 0:
                            self.drag = ('h', rid)
                            break
                dx = x - self.down[0]
                dy = y - self.down[1]
            pg = self.scroll_page()
            if pg is None:
                return 0
            if self.drag == 'v':
                pg['scroll'] = max(0, min(self.max_scroll, pg['scroll'] - dy))
            else:
                rid = self.drag[1]
                rs = pg.setdefault('rows', {})
                rs[rid] = max(0, min(self.rows[rid][0], rs.get(rid, 0) - dx))
            return 1
        # up
        d = self.down
        self.down = None
        if self.drag == 'seek':
            self.seek_to(x, 1)
            self.drag = None
            return 1
        if self.drag is not None:
            self.drag = None
            return 1
        long_press = now - d[2] > 0.6
        a = self.find(d[0], d[1])
        if a is None:
            return 0
        if long_press and a[0] == 'open' and a[1].get('kind') in ('song', 'video'):
            a = ('itemmenu', a[1])
        self.app.action(a)
        return 1

    def seek_to(self, x, commit):
        bx1, bx2 = self.seekbar[0], self.seekbar[1]
        frac = max(0.0, min(1.0, (x - bx1) / float(bx2 - bx1)))
        pl = self.app.player
        if commit:
            pl.seek(frac * (pl.duration() or 0))
        self.seek_pos = frac * (pl.duration() or 0)

    def key(self, name):
        """Hardware keys (up/down scroll, select = play/pause)."""
        pg = self.scroll_page()
        if name in ('up', 'down') and pg is not None:
            step = self.u(120) * (name == 'down' and 1 or -1)
            pg['scroll'] = max(0, min(self.max_scroll, pg['scroll'] + step))
            return 1
        if name == 'select':
            self.app.action(('toggle',))
            return 1
        return 0
