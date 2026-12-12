# ui: the RetroYTM screen, drawn on a PyS60 2.0 Canvas (or, for the PC
# previews, on any object with the same drawing calls). Dark music-app look:
# top bar, pages of shelves (rows of cards) and lists, a mini player above
# the bottom tabs Home / Explore / Library, and a full-screen now-playing
# page. Touch: tap, drag to scroll (rows scroll sideways), long press for the
# item menu. Python 2.5 compatible.
import time

import translit

BG = 0x030303            # page background (Q3 design)
BAR = 0x030303
CHIP = 0x272727
MINI = 0x212121
CARD = 0x1C1C1C
CARD2 = 0x2C2C2C
LINE = 0x222222
FG = 0xFFFFFF
SUB = 0xAAAAAA
DIM = 0x717171
ACC = 0xF0A030          # the app's record mark (orange)
ONACC = 0x030303
ERR = 0xFF7A7A
TINT = 0x4A3A30         # now-playing background when the art has no colour yet


def blend(c1, c2, a):
    """c1 * (1 - a) + c2 * a, colours as 0xRRGGBB."""
    out = 0
    for sh in (16, 8, 0):
        x = (c1 >> sh) & 255
        y = (c2 >> sh) & 255
        out |= int(x + (y - x) * a + 0.5) << sh
    return out


def scale(c, f):
    out = 0
    for sh in (16, 8, 0):
        out |= min(255, int(((c >> sh) & 255) * f)) << sh
    return out


TABS = ((u'Home', 'home'), (u'Explore', 'explore'), (u'Library', 'library'))
FILTERS = ((u'Songs', 'songs'), (u'Videos', 'videos'), (u'Albums', 'albums'),
           (u'Artists', 'artists'), (u'Playlists', 'playlists'))
SEP = u' \u2022 '


def clean(s):
    """Text the phone's fonts can draw: no surrogates (emoji), no controls."""
    s = translit.romanize(u'%s' % (s or u''))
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
        s = translit.romanize(s)
        base = int(y + size * 0.82)
        try:
            self.c.text((int(x), base), s, fill=color, font=self.font(size, bold))
        except Exception:
            self.c.text((int(x), base), s, fill=color)

    def width(self, s, size, bold=0):
        s = translit.romanize(s)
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
    elif name in ('dl', 'dl_done'):
        # arrow down onto a bar (download); done = in a filled circle
        fg = color
        if name == 'dl_done':
            p.circle(cx, cy, h, color)
            fg = 0x000000
        lw = max(1, int(s / 9))
        k = name == 'dl_done' and 0.55 or 0.8
        p.line([(cx, cy - h * k), (cx, cy + h * k * 0.45)], fg, lw)
        p.line([(cx - h * k * 0.55, cy - h * k * 0.05), (cx, cy + h * k * 0.5),
                (cx + h * k * 0.55, cy - h * k * 0.05)], fg, lw)
        p.line([(cx - h * k * 0.7, cy + h * k * 0.85), (cx + h * k * 0.7, cy + h * k * 0.85)], fg, lw)
    elif name == 'gear':
        p.ring(cx, cy, h * 0.62, color, max(2, int(s / 8)))
        p.circle(cx, cy, h * 0.2, color)
        for dx, dy in ((0, -1), (0, 1), (-1, 0), (1, 0)):
            p.circle(cx + dx * h * 0.82, cy + dy * h * 0.82, max(1, h * 0.16), color)
    elif name == 'person':
        p.circle(cx, cy - h * 0.35, h * 0.38, color)
        p.rrect(cx - h * 0.75, cy + h * 0.15, cx + h * 0.75, cy + h * 0.9, h * 0.35, color)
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
    elif name == 'home_o':
        w = max(2, int(s / 11))
        p.line([(cx - h * 0.8, cy - h * 0.1), (cx, cy - h * 0.8), (cx + h * 0.8, cy - h * 0.1),
                (cx + h * 0.8, cy + h * 0.8), (cx + h * 0.25, cy + h * 0.8),
                (cx + h * 0.25, cy + h * 0.25), (cx - h * 0.25, cy + h * 0.25),
                (cx - h * 0.25, cy + h * 0.8), (cx - h * 0.8, cy + h * 0.8),
                (cx - h * 0.8, cy - h * 0.1)], color, w)
    elif name == 'explore_o':
        w = max(2, int(s / 11))
        p.ring(cx, cy, h * 0.82, color, w)
        p.line([(cx + h * 0.32, cy - h * 0.32), (cx + h * 0.12, cy + h * 0.12),
                (cx - h * 0.32, cy + h * 0.32), (cx - h * 0.12, cy - h * 0.12),
                (cx + h * 0.32, cy - h * 0.32)], color, w)
    elif name == 'library_o':
        w = max(2, int(s / 11))
        p.line([(cx - h * 0.7, cy - h * 0.8), (cx - h * 0.7, cy + h * 0.8)], color, w)
        p.line([(cx - h * 0.2, cy - h * 0.8), (cx - h * 0.2, cy + h * 0.8)], color, w)
        p.line([(cx + h * 0.25, cy - h * 0.8), (cx + h * 0.8, cy + h * 0.8)], color, w)
    elif name in ('repeat', 'repeat1'):
        w = max(2, int(s / 11))
        p.line([(cx - h * 0.75, cy + h * 0.1), (cx - h * 0.75, cy - h * 0.45),
                (cx + h * 0.6, cy - h * 0.45)], color, w)
        p.poly([(cx + h * 0.45, cy - h * 0.75), (cx + h * 0.85, cy - h * 0.45),
                (cx + h * 0.45, cy - h * 0.15)], color)
        p.line([(cx + h * 0.75, cy - h * 0.1), (cx + h * 0.75, cy + h * 0.45),
                (cx - h * 0.6, cy + h * 0.45)], color, w)
        p.poly([(cx - h * 0.45, cy + h * 0.15), (cx - h * 0.85, cy + h * 0.45),
                (cx - h * 0.45, cy + h * 0.75)], color)
        if name == 'repeat1':
            p.rect(cx - h * 0.06, cy - h * 0.3, cx + h * 0.1, cy + h * 0.3, color)
    elif name in ('thumbup', 'thumbup_on', 'thumbdown'):
        d = name == 'thumbdown' and -1 or 1
        hand = [(-0.45, -0.05), (-0.1, -0.85), (0.05, -0.85), (0.12, -0.7), (0.0, -0.22),
                (0.7, -0.22), (0.85, -0.05), (0.65, 0.75), (0.5, 0.85), (-0.45, 0.85)]
        cuff = [(-0.85, -0.05), (-0.55, -0.05), (-0.55, 0.85), (-0.85, 0.85)]
        hp = [(cx + x * h, cy + d * y * h) for x, y in hand]
        cp = [(cx + x * h, cy + d * y * h) for x, y in cuff]
        if name == 'thumbup_on':
            p.poly(hp, color)
            p.poly(cp, color)
        else:
            w = max(2, int(s / 12))
            p.line(hp + [hp[0]], color, w)
            p.line(cp + [cp[0]], color, w)
    elif name == 'close':
        w = max(2, int(s / 9))
        p.line([(cx - h * 0.6, cy - h * 0.6), (cx + h * 0.6, cy + h * 0.6)], color, w)
        p.line([(cx + h * 0.6, cy - h * 0.6), (cx - h * 0.6, cy + h * 0.6)], color, w)
    elif name == 'logo':
        p.circle(cx, cy, h, ACC)
        p.circle(cx, cy, h * 0.3, BG)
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
        self.rows = {}           # row id -> (max x scroll, y1, y2)
        self.down = None         # (x, y, t)
        self.drag = None         # 'v', ('h', row id) or 'seek'
        self.last = None
        self.max_scroll = 0
        self.toast = None        # (text, until)
        self.overlay = None      # 'now' or None
        self.now_tab = None      # None (player), 'queue', 'lyrics', 'related'
        self.now_pg = {'scroll': 0}
        self.lyr_auto = 1        # lyrics follow the song until the user scrolls
        self.wcache = {}         # text widths
        self.tint = TINT
        self.fling = None        # [velocity px/s, last time, target]
        self.trail = []          # recent (time, x, y) of the finger
        self.fling_stopped = 0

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
        if self.overlay and self.now_tab:
            self.now_tab = None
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
            mini = tabs - self.u(52)
        return self.u(56), mini, mini, tabs

    # ------------------------------------------------------------ drawing
    def draw(self, c):
        p = Painter(c, getattr(self.app, 'font_flags', None), self.wcache)
        self.p = p
        self.hits = []
        w, h = self.w, self.h
        if self.overlay == 'now':
            self.draw_now(p)
        else:
            p.rect(0, 0, w, h, BG)
            top, bottom, mini, tabs = self.areas()
            self.content_box = (top, bottom)
            self.draw_page(p, top, bottom)
            self.draw_topbar(p)
            if mini < tabs:
                self.draw_mini(p, mini, tabs)
            self.draw_tabs(p, tabs)
        self.draw_pressed(p)
        if self.toast and time.time() < self.toast[1]:
            s = self.u(13)
            t = p.fit(self.toast[0], s, w - self.u(48))
            tw = p.width(t, s)
            y = self.h - self.u(160)
            p.rrect((w - tw) // 2 - self.u(14), y, (w + tw) // 2 + self.u(14), y + self.u(34),
                    self.u(17), 0x3A3A3A)
            p.text((w - tw) // 2, y + self.u(9), t, FG, s)

    def draw_pressed(self, p):
        """Lights up what the finger is on, from the moment it touches."""
        if self.down is None or self.drag is not None or self.fling_stopped:
            return
        x, y = self.down[0], self.down[1]
        for i in range(len(self.hits) - 1, -1, -1):
            (x1, y1, x2, y2), action = self.hits[i]
            if x1 <= x < x2 and y1 <= y < y2:
                if action[0] in ('seek', 'nop') or y2 - y1 > self.u(240):
                    return
                self.app.shade(p, (x1, y1, x2, y2))
                return

    def hit(self, box, action):
        self.hits.append((box, action))

    def draw_topbar(self, p):
        w = self.w
        u = self.u
        hh = u(56)
        p.rect(0, 0, w, hh, BG)
        pg = self.page()
        x = u(16)
        if self.stack:
            icon(p, 'back', u(28), hh // 2, u(22), FG)
            self.hit((0, 0, u(56), hh), ('back',))
            x = u(56)
        if pg['type'] == 'search':
            bx1, bx2 = x, w - u(52)
            p.rrect(bx1, u(9), bx2, hh - u(9), u(19), CHIP)
            icon(p, 'search', bx1 + u(20), hh // 2, u(18), SUB)
            q = pg.get('query') or u''
            t = q and p.fit(q, u(15), bx2 - bx1 - u(44)) or u'Search songs, artists...'
            p.text(bx1 + u(38), hh // 2 - u(9), t, q and FG or DIM, u(15))
            self.hit((bx1, 0, bx2, hh), ('query',))
        else:
            if not self.stack:
                # the app name with its record mark on the tab roots
                icon(p, 'logo', x + u(13), hh // 2, u(26), ACC)
                p.text(x + u(34), hh // 2 - u(11), u'RetroYTM', FG, u(20), 1)
            else:
                title = self.page_title(pg)
                p.text(x, hh // 2 - u(11), p.fit(title, u(20), w - x - u(100), 1), FG, u(20), 1)
            icon(p, 'search', w - u(70), hh // 2, u(22), FG)
            self.hit((w - u(94), 0, w - u(46), hh), ('search',))
        icon(p, 'more', w - u(24), hh // 2, u(20), FG)
        self.hit((w - u(46), 0, w, hh), ('appmenu',))

    def page_title(self, pg):
        t = pg['type']
        if t == 'detail':
            return (pg.get('data') or {}).get('title') or pg['item'].get('title') or u''
        if t in ('list', 'settings'):
            return pg.get('title') or u''
        if t == 'search':
            return u'Search'
        return {'home': u'Home', 'explore': u'Explore', 'library': u'Library'}.get(t, u'')

    def draw_tabs(self, p, y):
        w = self.w
        u = self.u
        p.rect(0, y, w, self.h, BAR)
        p.rect(0, y, w, y + 1, LINE)
        n = len(TABS)
        for i in range(n):
            label, key = TABS[i]
            x1 = w * i // n
            x2 = w * (i + 1) // n
            on = (self.tab == key and not self.stack)
            col = on and FG or SUB
            cx = (x1 + x2) // 2
            icon(p, key + '_o', cx, y + u(20), u(22), col)
            s = u(11)
            p.text(cx - p.width(label, s) // 2, y + u(36), label, col, s)
            self.hit((x1, y, x2, self.h), ('tab', key))

    def draw_mini(self, p, y1, y2):
        w = self.w
        u = self.u
        pl = self.app.player
        it = pl.current()
        p.rect(0, y1, w, y2, MINI)
        dur = pl.duration() or 1
        frac = min(1.0, pl.position() / float(dur))
        p.rect(0, y1, w, y1 + u(2), 0x3A3A3A)
        p.rect(0, y1, int(w * frac), y1 + u(2), FG)
        a = u(40)
        ax, ay = u(10), y1 + (y2 - y1 - a) // 2
        self.art(p, it, ax, ay, a)
        tx = ax + a + u(10)
        tw = w - tx - u(96)
        p.text(tx, y1 + u(8), p.fit(it.get('title'), u(14), tw), FG, u(14))
        sub = self.status_line(pl, it)
        p.text(tx, y1 + u(27), p.fit(sub, u(12), tw), pl.state == 'error' and ERR or SUB, u(12))
        cy = (y1 + y2) // 2
        bx = w - u(70)
        self.draw_playbtn(p, bx, cy, u(28), 0)
        self.hit((bx - u(24), y1, bx + u(24), y2), ('toggle',))
        icon(p, 'next', w - u(24), cy, u(20), FG)
        self.hit((w - u(46), y1, w, y2), ('next',))
        self.hit((0, y1, bx - u(24), y2), ('now',))

    def status_line(self, pl, it):
        if pl.state == 'error':
            return pl.message or u'cannot play'
        if pl.state == 'loading':
            b = pl.buffering()
            if b is not None:
                return u'Loading %d%%' % int(b * 100)
            return u'Loading...'
        return it.get('artist') or it.get('sub') or u''

    def draw_playbtn(self, p, cx, cy, size, big, bg=FG, fg=0x111111):
        pl = self.app.player
        r = size // 2
        if big:
            p.circle(cx, cy, r, bg)
            col = fg
        else:
            col = FG
        if pl.state == 'playing':
            icon(p, 'pause', cx, cy, int(size * (big and 0.42 or 0.75)), col)
        elif pl.state == 'loading':
            for k in (-1, 0, 1):
                p.circle(cx + k * size * 0.2, cy, max(2, size * 0.06), col)
        else:
            icon(p, 'play', cx + size * 0.04, cy, int(size * (big and 0.42 or 0.75)), col)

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
            if pg.get('chips'):
                out.append(('chips', u(50), ('chip', pg['chips'], pg.get('chip'))))
            hist = self.app.store.data['history'][:12]
            if hist and not pg.get('chip'):
                out.append(('title', u(46), u'Listen again'))
                out.append(('row', u(206), ('hist', hist)))
            self.feed_blocks(pg, out)
            if pg.get('cont') and pg.get('shelves'):
                out.append(('loadmore', u(56), None))
        elif t == 'explore':
            self.feed_blocks(pg, out)
        elif t == 'library':
            st = self.app.store.data
            if self.app.signed_in():
                ac = self.app.account or {}
                out.append(('title', u(46), u'YouTube Music'))
                out.append(('lib', u(64), ('settings', ac.get('name') or u'Signed in',
                                           ac.get('handle') or u'Account', 'person')))
                out.append(('lib', u(64), ('yt:liked', u'Liked music', u'On your account', 'heart_on')))
                out.append(('lib', u(64), ('yt:playlists', u'Playlists', u'On your account', 'library')))
                out.append(('lib', u(64), ('yt:albums', u'Albums', u'Saved albums', 'note')))
                out.append(('lib', u(64), ('yt:artists', u'Artists', u'Subscriptions', 'person')))
            out.append(('title', u(46), u'Your library'))
            out.append(('lib', u(64), ('likes', u'Liked songs', songs(len(st['likes'])), 'heart_on')))
            out.append(('lib', u(64), ('history', u'History', songs(len(st['history'])), 'queue')))
            out.append(('lib', u(64), ('local', u'On this phone', self.app.local_sub(), 'note')))
            dls = self.app.player.downloads()
            out.append(('lib', u(64), ('downloads', u'Downloads', self.dl_sub(dls), 'dl')))
            n = len([k for k in self.app.player.cache.keys()])
            out.append(('lib', u(64), ('cached', u'Recently played', songs(n) + u' cached', 'note')))
            out.append(('title', u(46), u'Playlists'))
            for pl in st['playlists']:
                out.append(('lib', u(64), ('pl:' + pl['name'], pl['name'], songs(len(pl['items'])), 'library')))
            out.append(('lib', u(64), ('newpl', u'New playlist', u'', 'plus')))
            out.append(('lib', u(64), ('settings', u'Settings', u'ListenBrainz, playback', 'gear')))
            out.append(('title', u(46), u'About'))
            out.append(('text', u(80), u'RetroYTM %s. Unofficial music client. The library here stays '
                        u'on this phone; sign-in is optional.' % self.app.version))
        elif t == 'settings':
            out.append(('listhead', u(72), pg))
            for row in self.app.settings_rows():
                if row[0] == 'title':
                    out.append(('title', u(46), row[1]))
                else:
                    out.append(('lib', u(64), row))
        elif t == 'search':
            out.append(('chips', u(50), ('filter', FILTERS, pg.get('filter') or 'songs')))
            if not pg.get('query'):
                recent = self.app.store.setting('searches', []) or []
                if recent:
                    out.append(('title', u(42), u'Recent searches'))
                    for q in recent[:10]:
                        out.append(('recent', u(48), ('recent', q, 'search')))
                else:
                    out.append(('text', u(60), u'Tap the search field to type.'))
            for q in pg.get('suggest') or []:
                out.append(('recent', u(44), ('suggest', q, 'search')))
            self.status_blocks(pg, out)
            for it in pg.get('items') or []:
                out.append(('item', u(60), it))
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
                            out.append(('title', u(46), sh['title']))
                        for it in sh['items']:
                            out.append(('item', u(60), it))
                    else:
                        out.append(('title', u(46), sh['title']))
                        out.append(('row', u(206), (id(sh), sh['items'])))
                    first = 0
        elif t == 'list':
            items = pg['items']
            out.append(('listhead', u(72), pg))
            self.status_blocks(pg, out)
            if not items and not pg.get('loading') and not pg.get('error'):
                out.append(('text', u(60), pg.get('empty') or u'Nothing here yet.'))
            for it in items:
                out.append(('item', u(60), it))
        return out

    def dl_sub(self, dls):
        pl = self.app.player
        n = len(dls)
        busy = len(pl.dlq) + (pl.bg is not None and 1 or 0)
        if busy:
            return u'%s, %d to go' % (songs(n), busy)
        return songs(n)

    def feed_blocks(self, pg, out):
        u = self.u
        self.status_blocks(pg, out)
        for sh in pg.get('shelves') or []:
            items = sh['items']
            if items and items[0]['kind'] == 'mood':
                if sh['title']:
                    out.append(('title', u(46), sh['title']))
                for k in range(0, len(items), 2):
                    out.append(('moods', u(52), items[k:k + 2]))
                continue
            if sh.get('strap'):
                out.append(('strap', u(20), sh['strap']))
            songs_only = items and len([1 for it in items if it['kind'] in ('song', 'video')]) == len(items)
            if sh['style'] == 'list' or (songs_only and sh['style'] != 'row'):
                n = len(items)
                out.append(('title', u(42), (sh['title'], n > 4 and sh or None)))
                for it in items[:4]:
                    out.append(('item', u(60), it))
            else:
                out.append(('title', u(46), sh['title']))
                out.append(('row', u(206), (id(sh), items)))

    def status_blocks(self, pg, out):
        if pg.get('loading'):
            # placeholder rows at once, the content replaces them
            for i in range(7):
                out.append(('skel', self.u(60), i))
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
        ahead = bottom + (bottom - top)
        for kind, bh, data in bl:
            if y + bh > top and y < bottom:
                self.draw_block(p, kind, y, bh, data, top, bottom)
            elif bottom <= y < ahead or top - (bottom - top) < y + bh <= top:
                self.prefetch(kind, data)
            y += bh
        if self.max_scroll > 0 and total:
            frac = pg['scroll'] / float(self.max_scroll)
            vh = bottom - top
            bar = max(self.u(30), vh * vh // (total + 1))
            by = top + int((vh - bar) * frac)
            p.rect(self.w - self.u(3), by, self.w, by + bar, CARD2)

    def prefetch(self, kind, data):
        """Thumbnails of blocks one screen away start loading early."""
        if kind == 'item':
            its = [data]
        elif kind == 'row':
            its = data[1][:3]
        else:
            return
        for it in its:
            if it.get('thumb'):
                self.app.prefetch_thumb(it['thumb'])

    def draw_block(self, p, kind, y, bh, data, top, bottom):
        u = self.u
        w = self.w
        if kind == 'title':
            more = None
            if isinstance(data, tuple):
                data, more = data
            tw = w - u(32)
            if more:
                t = u'More'
                mw = p.width(t, u(12)) + u(24)
                p.rrect(w - u(16) - mw, y + u(10), w - u(16), y + u(36), u(13), BG)
                p.frame(w - u(16) - mw, y + u(10), w - u(16), y + u(36), 0x3A3A3A)
                p.text(w - u(16) - mw + u(12), y + u(16), t, FG, u(12))
                self.hit((w - u(32) - mw, y, w, y + bh), ('shelf', more))
                tw -= mw + u(8)
            p.text(u(16), y + u(10), p.fit(data, u(22), tw, 1), FG, u(22), 1)
        elif kind == 'strap':
            p.text(u(16), y + u(4), p.fit(data.upper(), u(12), w - u(32)), SUB, u(12))
        elif kind == 'text':
            self.wrap(p, data, u(16), y + u(12), w - u(32), u(14), SUB, 3)
        elif kind == 'error':
            self.wrap(p, data, u(16), y + u(8), w - u(32), u(14), ERR, 2)
            bx = u(16)
            p.rrect(bx, y + u(52), bx + u(96), y + u(86), u(17), CHIP)
            p.text(bx + u(28), y + u(61), u'Retry', FG, u(14), 1)
            self.hit((bx, y + u(52), bx + u(96), y + u(86)), ('retry',))
        elif kind == 'item':
            self.draw_item(p, data, y, bh)
        elif kind == 'row':
            self.draw_row(p, data[0], data[1], y, bh)
        elif kind == 'chips':
            self.draw_chips(p, data, y, bh)
        elif kind == 'recent':
            act, q, ic = data
            icon(p, ic, u(30), y + bh // 2, u(18), DIM)
            p.text(u(56), y + (bh - u(15)) // 2, p.fit(q, u(15), w - u(72)), FG, u(15))
            self.hit((0, y, w, y + bh), (act, q))
        elif kind == 'more':
            p.rrect(u(16), y + u(10), w - u(16), y + bh - u(6), u(20), CHIP)
            t = data
            p.text((w - p.width(t, u(14))) // 2, y + u(20), t, FG, u(14), 1)
            self.hit((0, y, w, y + bh), ('more',))
        elif kind == 'loadmore':
            t = u'Loading more...'
            p.text((w - p.width(t, u(13))) // 2, y + u(18), t, DIM, u(13))
            self.app.home_more()
        elif kind == 'skel':
            p.rrect(u(16), y + u(6), u(64), y + u(54), u(4), CARD2)
            p.rrect(u(76), y + u(14), w - u(60 + 18 * (data % 3)), y + u(26), u(5), CHIP)
            p.rrect(u(76), y + u(34), w - u(140 + 14 * (data % 2)), y + u(44), u(5), CARD2)
        elif kind == 'lib':
            key, title, sub, ic = data
            p.rrect(u(16), y + u(8), u(64), y + u(56), u(4), CHIP)
            icon(p, ic, u(40), y + u(32), u(22), key == 'likes' and ACC or FG)
            p.text(u(78), y + u(12), p.fit(title, u(16), w - u(100)), FG, u(16))
            if sub:
                p.text(u(78), y + u(34), sub, SUB, u(13))
            self.hit((0, y, w, y + bh), ('lib', key))
        elif kind == 'moods':
            cw = (w - u(16) * 2 - u(10)) // 2
            x = u(16)
            for it in data:
                p.rrect(x, y + u(4), x + cw, y + bh - u(4), u(8), CHIP)
                col = it.get('color') or ACC
                p.rect(x, y + u(4) + u(8), x + u(4), y + bh - u(4) - u(8), col)
                p.text(x + u(16), y + u(17), p.fit(it['title'], u(14), cw - u(24), 1), FG, u(14), 1)
                self.hit((x, y, x + cw, y + bh), ('open', it))
                x += cw + u(10)
        elif kind == 'header':
            self.draw_header(p, data, y, bh)
        elif kind == 'listhead':
            pg = data
            p.text(u(16), y + u(6), p.fit(pg.get('title'), u(22), w - u(140), 1), FG, u(22), 1)
            if 'items' not in pg:
                if pg.get('sub'):
                    p.text(u(16), y + u(38), p.fit(pg['sub'], u(13), w - u(32)), SUB, u(13))
                return
            p.text(u(16), y + u(38), songs(len(pg['items'])), SUB, u(13))
            if pg['items']:
                self.draw_round_btn(p, w - u(46), y + u(30), u(48), 'play', ('playall', 0))
                self.draw_round_btn(p, w - u(102), y + u(30), u(40), 'shuffle', ('playall', 1), 0)

    def wrap(self, p, text, x, y, maxw, size, color, lines, bold=0, step=None):
        """Draws text over at most `lines` lines; returns the lines used."""
        words = clean(text).split(u' ')
        cur = u''
        n = 0
        step = step or int(size * 1.35)
        for wd in words:
            t = cur and cur + u' ' + wd or wd
            if p.width(t, size, bold) <= maxw:
                cur = t
                continue
            if cur:
                if color is not None:
                    p.text(x, y, cur, color, size, bold)
                y += step
                n += 1
                if n >= lines:
                    return n
            cur = wd
        if cur and n < lines:
            if color is not None:
                p.text(x, y, p.fit(cur, size, maxw, bold), color, size, bold)
            n += 1
        return n

    def draw_round_btn(self, p, cx, cy, size, ic, action, filled=1):
        if filled:
            p.circle(cx, cy, size // 2, FG)
            icon(p, ic, cx + (ic == 'play' and size * 0.04 or 0), cy, int(size * 0.42), 0x111111)
        else:
            p.circle(cx, cy, size // 2, CHIP)
            icon(p, ic, cx, cy, int(size * 0.5), FG)
        r = size // 2 + self.u(4)
        self.hit((cx - r, cy - r, cx + r, cy + r), action)

    def draw_item(self, p, it, y, bh, fg=FG, sub_col=SUB, menu=1):
        u = self.u
        w = self.w
        cur = self.app.player.current()
        playing = cur is not None and cur.get('id') == it.get('id')
        a = u(48)
        self.art(p, it, u(16), y + (bh - a) // 2, a, it['kind'] != 'artist')
        tx = u(16) + a + u(12)
        tw = w - tx - u(44)
        p.text(tx, y + (bh - u(36)) // 2, p.fit(it.get('title'), u(15), tw), playing and ACC or fg, u(15))
        sub = it.get('sub') or u''
        kind = it['kind']
        if kind in ('album', 'playlist', 'artist') and not sub:
            sub = kind.capitalize()
        if it.get('dur'):
            sub = sub and sub + SEP + it['dur'] or it['dur']
        sx = tx
        if kind in ('song', 'video'):
            ds = self.app.player.download_state(it.get('id'))
            if ds is not None:
                cy = y + (bh - u(36)) // 2 + u(28)
                if ds == 'done':
                    icon(p, 'dl_done', tx + u(6), cy, u(13), SUB)
                else:
                    icon(p, 'dl', tx + u(6), cy, u(13), ds in ('error', 'partial') and 0xE05A4A or ACC)
                sx = tx + u(17)
        p.text(sx, y + (bh - u(36)) // 2 + u(21), p.fit(sub, u(12), tw - (sx - tx)), sub_col, u(12))
        if menu:
            icon(p, 'more', w - u(24), y + bh // 2, u(18), sub_col)
            self.hit((w - u(44), y, w, y + bh), ('itemmenu', it))
        self.hit((0, y, w - u(44), y + bh), ('open', it))

    def draw_row(self, p, rid, items, y, bh):
        u = self.u
        card = u(140)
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
                bx, by = x + card - u(22), y + u(4) + card - u(22)
                p.circle(bx, by, u(15), 0x000000)
                icon(p, 'play', bx + u(1), by, u(13), FG)
                self.hit((bx - u(18), by - u(18), bx + u(18), by + u(18)), ('playitem', it))
            p.text(x, y + card + u(12), p.fit(it.get('title'), u(14), card, 1), FG, u(14), 1)
            sub = it.get('sub') or it['kind'].capitalize()
            p.text(x, y + card + u(32), p.fit(sub, u(12), card), SUB, u(12))
            self.hit((x, y, x + card, y + bh), ('open', it))

    def draw_chips(self, p, data, y, bh):
        """A row of chips; scrolls sideways when it does not fit."""
        u = self.u
        tag, chips, sel = data
        rid = 'chips:' + tag
        widths = []
        for c in chips:
            label = isinstance(c, tuple) and c[0] or c.get('title') or u''
            widths.append(p.width(clean(label), u(13)) + u(24))
        content = u(16) * 2 + sum(widths) + u(8) * (len(widths) - 1)
        rs = self.page().setdefault('rows', {})
        maxx = max(0, content - self.w)
        sx = max(0, min(rs.get(rid, 0), maxx))
        rs[rid] = sx
        self.rows[rid] = (maxx, y, y + bh)
        x = u(16) - sx
        for i in range(len(chips)):
            c = chips[i]
            if isinstance(c, tuple):
                label, key = c
                on = key == sel
            else:
                label, key = c.get('title') or u'', c
                on = c is sel
            cw = widths[i]
            if x + cw > 0 and x < self.w:
                p.rrect(x, y + u(8), x + cw, y + bh - u(8), u(8), on and FG or CHIP)
                p.text(x + u(12), y + (bh - u(13)) // 2 - u(1), clean(label), (on and [0x000000] or [FG])[0], u(13))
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
        p.text(u(16), ty, p.fit(title, u(20), w - u(130), 1), FG, u(20), 1)
        p.text(u(16), ty + u(26), p.fit(sub, u(12), w - u(130)), SUB, u(12))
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
    def grad_color(self, y):
        """The now-playing background at height y (art colour to near black)."""
        c = self.tint
        f = y / float(self.h)
        if f < 0.55:
            return blend(scale(c, 1.0), scale(c, 0.48), f / 0.55)
        return blend(scale(c, 0.48), scale(c, 0.14), (f - 0.55) / 0.45)

    def grad(self, p, y1, y2):
        step = self.u(8)
        y = y1
        while y < y2:
            y3 = min(y2, y + step)
            p.rect(0, y, self.w, y3, self.grad_color(y))
            y = y3

    def big_thumb(self, it):
        big = dict(it)
        if big.get('thumb'):
            big['thumb'] = big['thumb'].replace(u'=w120-h120', u'=w544-h544').replace(
                u'/mqdefault.jpg', u'/hqdefault.jpg')
        return big

    def draw_now(self, p):
        u = self.u
        w, h = self.w, self.h
        pl = self.app.player
        it = pl.current() or {}
        col = None
        if it.get('thumb'):
            col = self.app.art_color(it['thumb'])
        self.tint = col is not None and col or TINT
        self.grad(p, 0, h)
        if self.now_tab:
            self.draw_now_tab(p, it)
        else:
            self.draw_player(p, it)
        # the tabs at the bottom: UP NEXT / LYRICS / RELATED
        ty = h - u(52)
        n = 3
        for i in range(n):
            label, key = ((u'UP NEXT', 'queue'), (u'LYRICS', 'lyrics'), (u'RELATED', 'related'))[i]
            x1 = w * i // n
            x2 = w * (i + 1) // n
            on = self.now_tab == key
            bgc = self.grad_color(ty + u(26))
            c = on and FG or blend(bgc, FG, 0.75)
            tw = p.width(label, u(13), 1)
            p.text((x1 + x2 - tw) // 2, ty + u(18), label, c, u(13), 1)
            if on:
                p.rect((x1 + x2 - tw) // 2, ty + u(40), (x1 + x2 + tw) // 2, ty + u(42), FG)
            self.hit((x1, ty, x2, h), ('nowtab', key))

    def draw_player(self, p, it):
        u = self.u
        w, h = self.w, self.h
        pl = self.app.player
        icon(p, 'down', u(30), u(28), u(24), FG)
        self.hit((0, 0, u(60), u(56)), ('close',))
        icon(p, 'more', w - u(28), u(28), u(20), FG)
        self.hit((w - u(60), 0, w, u(56)), ('playermenu',))
        a = u(280)
        ax, ay = (w - a) // 2, u(58)
        # soft shadow under the art
        for k in range(6, 0, -1):
            c = blend(self.grad_color(ay + a), 0x000000, 0.12 * (7 - k))
            p.rrect(ax - k + u(2), ay + k * 2, ax + a + k - u(2), ay + a + k * 2, u(8), c)
        self.art(p, self.big_thumb(it), ax, ay, a)
        y = ay + a + u(20)
        bgc = self.grad_color(y)
        tw = w - u(48) - u(100)
        p.text(u(24), y, p.fit(it.get('title'), u(22), tw, 1), FG, u(22), 1)
        p.text(u(24), y + u(30), p.fit(it.get('artist') or it.get('sub'), u(15), tw),
               blend(bgc, FG, 0.75), u(15))
        # like / dislike pill
        px2 = w - u(24)
        px1 = px2 - u(88)
        py = y + u(4)
        p.rrect(px1, py, px2, py + u(40), u(20), blend(bgc, FG, 0.12))
        liked = it.get('id') and self.app.store.liked(it['id'])
        icon(p, liked and 'thumbup_on' or 'thumbup', px1 + u(22), py + u(20), u(20), FG)
        self.hit((px1 - u(4), py - u(6), px1 + u(44), py + u(46)), ('like', it))
        icon(p, 'thumbdown', px2 - u(22), py + u(20), u(20), FG)
        self.hit((px1 + u(44), py - u(6), px2 + u(4), py + u(46)), ('dislike', it))
        # seek bar
        y += u(70)
        bx1, bx2 = u(24), w - u(24)
        self.seekbar = (bx1, bx2, y - u(16), y + u(16))
        dur = pl.duration() or 1
        pos = pl.position()
        if self.drag == 'seek':
            pos = getattr(self, 'seek_pos', pos)
        bgc = self.grad_color(y)
        p.rrect(bx1, y - u(2), bx2, y + u(2), u(2), blend(bgc, FG, 0.25))
        avail = pl.available()
        axx = bx1 + int((bx2 - bx1) * min(1.0, avail / float(dur)))
        p.rect(bx1, y - u(2), axx, y + u(2), blend(bgc, FG, 0.4))
        px = bx1 + int((bx2 - bx1) * min(1.0, pos / float(dur)))
        p.rect(bx1, y - u(2), px, y + u(2), FG)
        p.circle(px, y, u(6), FG)
        self.hit((bx1 - u(10), y - u(20), bx2 + u(10), y + u(20)), ('seek',))
        tc = blend(bgc, FG, 0.7)
        p.text(bx1, y + u(10), fmt_time(pos), tc, u(12))
        right = fmt_time(dur)
        p.text(bx2 - p.width(right, u(12)), y + u(10), right, tc, u(12))
        msg = None
        if pl.state == 'error':
            msg = (pl.message or u'cannot play', ERR)
        elif pl.state == 'loading':
            b = pl.buffering()
            msg = (b is not None and u'Loading %d%%' % int(b * 100) or u'Loading...', tc)
        elif pl.partial():
            msg = (u'Only the start of this song is available', tc)
        else:
            left = self.app.sleep_left()
            if left:
                msg = (left < 0 and u'Sleep: end of song' or u'Sleep in %d min' % left, tc)
        if msg:
            t = p.fit(msg[0], u(12), w - u(130))
            p.text((w - p.width(t, u(12))) // 2, y + u(10), t, msg[1], u(12))
        # controls: shuffle, prev, play, next, repeat
        y += u(62)
        cx = w // 2
        bgc = self.grad_color(y)
        self.draw_playbtn(p, cx, y, u(72), 1)
        self.hit((cx - u(40), y - u(40), cx + u(40), y + u(40)), ('toggle',))
        icon(p, 'prev', cx - u(74), y, u(28), FG)
        self.hit((cx - u(102), y - u(34), cx - u(42), y + u(34)), ('prev',))
        icon(p, 'next', cx + u(74), y, u(28), FG)
        self.hit((cx + u(42), y - u(34), cx + u(102), y + u(34)), ('next',))
        off = blend(bgc, FG, 0.55)
        icon(p, 'shuffle', u(46), y, u(22), pl.shuffle and FG or off)
        if pl.shuffle:
            p.circle(u(46), y + u(17), u(2), FG)
        self.hit((u(14), y - u(30), u(76), y + u(30)), ('shuffle',))
        icon(p, pl.repeat == 'one' and 'repeat1' or 'repeat', w - u(46), y, u(22),
             pl.repeat != 'off' and FG or off)
        if pl.repeat != 'off':
            p.circle(w - u(46), y + u(17), u(2), FG)
        self.hit((w - u(76), y - u(30), w - u(14), y + u(30)), ('repeat',))
        # volume
        y += u(62)
        if y + u(14) < h - u(52):
            bgc = self.grad_color(y)
            icon(p, 'minus', u(40), y, u(16), off)
            self.hit((0, y - u(20), u(76), y + u(20)), ('vol', -1))
            icon(p, 'plus', w - u(40), y, u(16), off)
            self.hit((w - u(76), y - u(20), w, y + u(20)), ('vol', 1))
            v = self.app.volume_frac()
            p.rrect(u(76), y - u(2), w - u(76), y + u(2), u(2), blend(bgc, FG, 0.25))
            p.rect(u(76), y - u(2), u(76) + int((w - u(152)) * v), y + u(2), blend(bgc, FG, 0.8))

    def draw_now_tab(self, p, it):
        u = self.u
        w, h = self.w, self.h
        pl = self.app.player
        top = u(112)
        bottom = h - u(52) - u(108)
        self.content_box = (top, bottom)
        if self.now_tab == 'queue':
            self.draw_queue_list(p, top, bottom)
        elif self.now_tab == 'lyrics':
            self.app.want_lyrics()
            self.draw_lyrics(p, top, bottom)
        else:
            self.app.want_related()
            self.draw_related(p, top, bottom)
        # header over what scrolled up
        self.grad(p, 0, top)
        icon(p, 'down', u(30), u(28), u(24), FG)
        self.hit((0, 0, u(60), u(56)), ('close',))
        icon(p, 'more', w - u(28), u(28), u(20), FG)
        self.hit((w - u(60), 0, w, u(56)), ('playermenu',))
        a = u(48)
        self.art(p, it, u(24), u(56), a)
        bgc = self.grad_color(u(80))
        p.text(u(84), u(58), p.fit(it.get('title'), u(16), w - u(108), 1), FG, u(16), 1)
        p.text(u(84), u(80), p.fit(it.get('artist') or it.get('sub'), u(13), w - u(108)),
               blend(bgc, FG, 0.75), u(13))
        self.hit((0, u(50), w, top), ('nowtab', self.now_tab))
        # compact controls under the list
        self.grad(p, bottom, h - u(52))
        y = bottom + u(16)
        bx1, bx2 = u(24), w - u(24)
        self.seekbar = (bx1, bx2, y - u(14), y + u(14))
        dur = pl.duration() or 1
        pos = pl.position()
        if self.drag == 'seek':
            pos = getattr(self, 'seek_pos', pos)
        bgc = self.grad_color(y)
        p.rrect(bx1, y - u(2), bx2, y + u(2), u(2), blend(bgc, FG, 0.25))
        p.rect(bx1, y - u(2), bx1 + int((bx2 - bx1) * min(1.0, pos / float(dur))), y + u(2), FG)
        self.hit((bx1 - u(10), y - u(16), bx2 + u(10), y + u(16)), ('seek',))
        cy = y + u(44)
        cx = w // 2
        self.draw_playbtn(p, cx, cy, u(56), 1)
        self.hit((cx - u(32), cy - u(32), cx + u(32), cy + u(32)), ('toggle',))
        icon(p, 'prev', cx - u(72), cy, u(26), FG)
        self.hit((cx - u(100), cy - u(30), cx - u(36), cy + u(30)), ('prev',))
        icon(p, 'next', cx + u(72), cy, u(26), FG)
        self.hit((cx + u(36), cy - u(30), cx + u(100), cy + u(30)), ('next',))
        if self.now_tab == 'lyrics':
            t = u'Lyrics from LRCLIB'
            c = blend(self.grad_color(h - u(60)), FG, 0.6)
            p.text((w - p.width(t, u(11))) // 2, h - u(52) - u(16), t, c, u(11))

    def _list_scroll(self, total, top, bottom):
        pg = self.now_pg
        self.max_scroll = max(0, total - (bottom - top))
        pg['scroll'] = max(0, min(pg['scroll'], self.max_scroll))
        return top - pg['scroll']

    def draw_queue_list(self, p, top, bottom):
        u = self.u
        w = self.w
        pl = self.app.player
        bh = u(60)
        y = self._list_scroll(len(pl.queue) * bh + u(36), top, bottom)
        bgc = self.grad_color((top + bottom) // 2)
        sub = blend(bgc, FG, 0.65)
        mode = []
        if pl.shuffle:
            mode.append(u'shuffle')
        if pl.repeat != 'off':
            mode.append(u'repeat ' + pl.repeat)
        if pl.autoplay:
            mode.append(u'autoplay')
        head = u'Up next' + (mode and u' (' + u', '.join(mode) + u')' or u'')
        if y + u(36) > top:
            p.text(u(24), y + u(8), head, sub, u(13), 1)
        y += u(36)
        for i in range(len(pl.queue)):
            if y + bh > top and y < bottom:
                it = pl.queue[i]
                if i == pl.index:
                    p.rect(0, y, w, y + bh, blend(self.grad_color(y), FG, 0.1))
                self.draw_item(p, it, y, bh, FG, blend(self.grad_color(y), FG, 0.65))
                # tap = play this one, ... = move / remove
                self.hits[-1] = ((0, y, w - u(44), y + bh), ('jump', i))
                self.hits[-2] = ((w - u(44), y, w, y + bh), ('qmenu', i))
            y += bh

    def draw_lyrics(self, p, top, bottom):
        u = self.u
        w = self.w
        L = self.app.lyrics
        bgc = self.grad_color((top + bottom) // 2)
        dim = blend(bgc, FG, 0.45)
        if L is None or L['state'] == 'loading':
            p.text(u(24), top + u(20), u'Loading lyrics...', dim, u(16))
            return
        if L['state'] != 'ok':
            t = L['state'] == 'error' and u'Could not load lyrics' or u'No lyrics for this song'
            p.text(u(24), top + u(20), t, dim, u(16))
            return
        lines = L['data']['lines']
        synced = L['data']['synced']
        size = u(22)
        step = int(size * 1.3)
        gap = u(14)
        maxw = w - u(48)
        # measure every line (cached per song)
        key = (L['vid'], w)
        if getattr(self, 'lyr_key', None) != key:
            self.lyr_key = key
            hs = []
            for t, text in lines:
                n = text and self.wrap(p, text, 0, 0, maxw, size, None, 6, 1, step) or 1
                hs.append(n * step + gap)
            self.lyr_h = hs
        hs = self.lyr_h
        total = sum(hs)
        cur = -1
        if synced:
            ms = self.app.player.position() * 1000
            for i in range(len(lines)):
                if lines[i][0] <= ms:
                    cur = i
            if self.lyr_auto and cur >= 0 and self.drag is None:
                yy = sum(hs[:cur])
                self.now_pg['scroll'] = max(0, yy - (bottom - top) // 3)
        y = self._list_scroll(total + (bottom - top) // 2, top, bottom)
        y += u(8)
        for i in range(len(lines)):
            hh = hs[i]
            if y + hh > top and y < bottom and lines[i][1]:
                c = (not synced or i == cur) and FG or blend(self.grad_color(y), FG, 0.45)
                self.wrap(p, lines[i][1], u(24), y, maxw, size, c, 6, 1, step)
            y += hh

    def draw_related(self, p, top, bottom):
        u = self.u
        w = self.w
        R = self.app.related
        bgc = self.grad_color((top + bottom) // 2)
        dim = blend(bgc, FG, 0.45)
        if R is None or R['state'] == 'loading':
            p.text(u(24), top + u(20), u'Loading...', dim, u(16))
            return
        if R['state'] != 'ok' or not R['shelves']:
            p.text(u(24), top + u(20), u'Nothing related found', dim, u(16))
            return
        bl = []
        for sh in R['shelves']:
            if sh['title']:
                bl.append(('t', u(44), sh['title']))
            for it in sh['items'][:6]:
                bl.append(('i', u(60), it))
        total = 0
        for b in bl:
            total += b[1]
        y = self._list_scroll(total, top, bottom)
        for kind, bh, data in bl:
            if y + bh > top and y < bottom:
                if kind == 't':
                    p.text(u(16), y + u(12), p.fit(data, u(18), w - u(32), 1), FG, u(18), 1)
                else:
                    self.draw_item(p, data, y, bh, FG, blend(self.grad_color(y), FG, 0.65))
            y += bh

    # ------------------------------------------------------------ input
    def find(self, x, y):
        for i in range(len(self.hits) - 1, -1, -1):
            (x1, y1, x2, y2), action = self.hits[i]
            if x1 <= x < x2 and y1 <= y < y2:
                return action
        return None

    def scroll_page(self):
        if self.overlay == 'now':
            if self.now_tab:
                return self.now_pg
            return None
        return self.page()

    def pointer(self, kind, x, y):
        """kind 'down' / 'drag' / 'up'. Returns 1 when a redraw is needed."""
        now = time.time()
        if kind == 'down':
            # a touch stops a fling (and is not a tap then)
            self.fling_stopped = self.fling is not None and abs(self.fling[0]) > 150
            self.fling = None
            self.down = (x, y, now)
            self.last = (x, y)
            self.trail = [(now, x, y)]
            self.drag = None
            a = self.find(x, y)
            if a and a[0] == 'seek' and self.overlay == 'now':
                self.drag = 'seek'
                self.seek_to(x, 0)
                return 1
            return a is not None or self.fling_stopped   # pressed look
        if self.down is None:
            return 0
        if kind == 'drag':
            dx = x - self.last[0]
            dy = y - self.last[1]
            self.last = (x, y)
            self.trail.append((now, x, y))
            if len(self.trail) > 6:
                del self.trail[0]
            if self.drag == 'seek':
                self.seek_to(x, 0)
                return 1
            if self.drag is None:
                tx = abs(x - self.down[0])
                ty = abs(y - self.down[1])
                if tx < self.u(10) and ty < self.u(10):
                    return 0
                self.drag = 'v'
                if tx > ty and self.overlay is None:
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
                if self.overlay == 'now' and self.now_tab == 'lyrics':
                    self.lyr_auto = 0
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
            self.start_fling(now, x, y)
            self.drag = None
            return 1
        if self.fling_stopped:
            self.fling_stopped = 0
            return 1
        long_press = now - d[2] > 0.6
        a = self.find(d[0], d[1])
        if a is None:
            return 0
        if long_press and a[0] == 'open' and a[1].get('kind') in ('song', 'video'):
            a = ('itemmenu', a[1])
        elif long_press and a[0] == 'jump':
            a = ('qmenu', a[1])
        if a[0] == 'nowtab':
            self.lyr_auto = 1
        self.app.action(a)
        return 1

    def start_fling(self, now, x, y):
        old = [e for e in self.trail if now - e[0] <= 0.12]
        if not old or now - old[0][0] < 0.01:
            return
        dt = now - old[0][0]
        horiz = self.drag != 'v'
        v = ((horiz and x - old[0][1]) or (not horiz and y - old[0][2]) or 0) / dt
        if abs(v) > self.u(300):
            self.fling = [-v, now, self.drag]

    def animate(self, now=None):
        """Moves a fling on; 1 while it runs (redraw needed)."""
        f = self.fling
        if f is None:
            return 0
        if now is None:
            now = time.time()
        dt = min(0.1, max(0.0, now - f[1]))
        f[1] = now
        pg = self.scroll_page()
        if pg is None or self.down is not None:
            self.fling = None
            return 0
        step = f[0] * dt
        if f[2] == 'v':
            new = max(0, min(self.max_scroll, pg['scroll'] + step))
            moved = new != pg['scroll']
            pg['scroll'] = new
            if self.overlay == 'now' and self.now_tab == 'lyrics':
                self.lyr_auto = 0
        else:
            rid = f[2][1]
            if rid not in self.rows:
                self.fling = None
                return 0
            rs = pg.setdefault('rows', {})
            old = rs.get(rid, 0)
            rs[rid] = max(0, min(self.rows[rid][0], old + step))
            moved = rs[rid] != old
        f[0] *= 0.04 ** dt                 # friction: 4% left after 1 s
        if not moved or abs(f[0]) < self.u(40):
            self.fling = None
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
