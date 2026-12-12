# RetroYTM: a music client for the Nokia 808 PureView (Symbian Belle,
# 360x640 touch) on Python for S60 2.0. Native HTTPS through RetroTLS
# (kf_retrotls.pyd, BearSSL), no relay. This file is the phone part: the
# window, touch events, timers, thumbnails and the audio backend; the logic is
# in appcore.py / ui.py / player.py / ytm.py.
import os
import sys
import time

import appuifw
import e32
import graphics
import key_codes

import appcore
import net
import player
import rjson
import store
import ui

VERSION = appcore.VERSION
LOG_PATH = None


def pick_root():
    for d in ('E:', 'F:', 'C:'):
        try:
            if os.path.exists(d + '\\'):
                if d == 'C:':
                    return 'C:\\Data\\RetroYTM'
                return d + '\\Data\\RetroYTM'
        except Exception:
            pass
    return 'C:\\Data\\RetroYTM'


def log(text):
    try:
        f = open(LOG_PATH, 'a')
        f.write('%s %s\n' % (time.strftime('%H:%M:%S'), text))
        f.close()
    except Exception:
        pass


class PhoneSound(object):
    """player.py audio backend on audio.Sound (MMF)."""

    def __init__(self):
        import audio
        self.audio = audio
        self.s = None
        self.vol = None

    def open(self, path, secs):
        self.close()
        self.s = self.audio.Sound.open(unicode(path))
        # the player may still be opening: wait (up to 3 s) for ENotPlaying
        n = 0
        while n < 30 and self.s.state() == self.audio.ENotReady:
            e32.ao_sleep(0.1)
            n += 1
        if self.vol is not None:
            self.set_frac(self.vol)

    def play(self):
        self.s.play()

    def stop(self):
        if self.s is not None:
            self.s.stop()

    def close(self):
        if self.s is not None:
            try:
                self.s.stop()
            except Exception:
                pass
            try:
                self.s.close()
            except Exception:
                pass
            self.s = None

    def position(self):
        if self.s is None:
            return 0.0
        try:
            return self.s.current_position() / 1000000.0
        except Exception:
            return 0.0

    def seek(self, secs):
        if self.s is not None:
            self.s.set_position(int(secs * 1000000))

    def duration(self):
        """Length of the open file in seconds (0 when unknown)."""
        try:
            return self.s.duration() / 1000000.0
        except Exception:
            return 0

    def is_playing(self):
        if self.s is None:
            return 0
        try:
            return self.s.state() == self.audio.EPlaying
        except Exception:
            return 0

    def max_volume(self):
        try:
            if self.s is not None:
                return self.s.max_volume()
        except Exception:
            pass
        return 10

    def set_frac(self, f):
        """Volume as 0..1 of the player's maximum."""
        self.vol = f
        if self.s is not None:
            try:
                self.s.set_volume(int(self.s.max_volume() * f + 0.5))
            except Exception:
                pass


class Thumbs(object):
    """Thumbnail files on the card, decoded and cropped square in memory."""

    MAX_MEM = 70

    def __init__(self, app, folder):
        self.app = app
        self.folder = folder
        self.mem = {}          # (url, size) -> Image
        self.order = []        # LRU keys
        self.fetching = {}
        self.failed = {}
        self.decode = []       # keys waiting for decode
        self.colors = {}       # url -> average colour (now-playing background)

    def path(self, url):
        h = 0
        for ch in url:
            h = (h * 31 + ord(ch)) & 0x7FFFFFFF
        return os.path.join(self.folder, '%08x%04x.jpg' % (h, len(url) & 0xFFFF))

    def get(self, url, size):
        k = (url, size)
        img = self.mem.get(k)
        if img is not None:
            return img
        if k in self.failed:
            return None
        url = url.encode('ascii', 'ignore')
        path = self.path(url)
        if os.path.exists(path):
            if k not in self.decode:
                self.decode.append(k)
            return None
        self._fetch(url, path, net.PRI_THUMB, 'thumb', 14)
        return None

    def prefetch(self, url):
        """Only the file, for rows coming into view soon."""
        url = url.encode('ascii', 'ignore')
        if url in self.fetching:
            return
        path = self.path(url)
        if not os.path.exists(path):
            self._fetch(url, path, net.PRI_THUMB + 2, 'thumbpre', 10)

    def _fetch(self, url, path, pri, tag, keep):
        if url not in self.fetching:
            self.fetching[url] = 1
            part = path + '.part'

            def done(job, url=url, path=path, part=part):
                try:
                    del self.fetching[url]
                except KeyError:
                    pass
                if job.ok:
                    try:
                        os.rename(part, path)
                    except Exception:
                        pass
                    self.app.redraw()
            self.app.net.fetch(url, '', '', part, done, pri, tag)
            self.app.net.drop(tag, keep)

    def color(self, url):
        """Average colour of a decoded thumbnail of url, or None."""
        c = self.colors.get(url)
        if c is not None:
            return c
        img = None
        for k in self.order:
            if k[0] == url:
                img = self.mem.get(k)
                break
        if img is None:
            return None
        try:
            w, h = img.size
            r = g = b = n = 0
            for i in range(5):
                for j in range(5):
                    px = img.getpixel((w * (2 * i + 1) // 10, h * (2 * j + 1) // 10))
                    if isinstance(px, list):
                        px = px[0]
                    r += px[0]
                    g += px[1]
                    b += px[2]
                    n += 1
            c = ((r // n) << 16) | ((g // n) << 8) | (b // n)
        except Exception:
            c = 0x4A3A30
        self.colors[url] = c
        if len(self.colors) > 200:
            self.colors = {}
        return c

    def tick(self):
        ui_ = self.app.ui
        if ui_.drag is not None or ui_.fling is not None:
            return       # decoding a JPEG would stall the scrolling
        n = 0
        while self.decode and n < 2:
            k = self.decode.pop()
            n += 1
            url, size = k
            path = self.path(url.encode('ascii', 'ignore'))
            try:
                img = graphics.Image.open(unicode(path))
                w, h = img.size
                s = min(w, h)
                if w != h:
                    sq = graphics.Image.new((s, s))
                    x0 = (w - s) // 2
                    y0 = (h - s) // 2
                    sq.blit(img, target=(0, 0), source=(x0, y0, x0 + s, y0 + s))
                    img = sq
                if s != size:
                    img = img.resize((size, size))
                self.mem[k] = img
                self.order.append(k)
                if len(self.order) > self.MAX_MEM:
                    old = self.order.pop(0)
                    try:
                        del self.mem[old]
                    except KeyError:
                        pass
            except Exception:
                self.failed[k] = 1     # not again in this session
                try:
                    os.remove(path)
                except Exception:
                    pass
        if n:
            self.app.redraw()
        self.decode = self.decode[-20:]


class PhoneApp(appcore.AppCore):
    def __init__(self):
        global LOG_PATH
        root = pick_root()
        self.root = root
        for sub in ('', '\\songs', '\\thumbs', '\\tmp'):
            try:
                os.makedirs(root + sub)
            except Exception:
                pass
        LOG_PATH = root[:2] + '\\retroytm_log.txt'
        log('RetroYTM %s start, data in %s' % (VERSION, root))
        import retrotls
        self.rt = retrotls
        if hasattr(retrotls, 'jloads'):
            rjson.use_native(retrotls.jloads)
        try:
            retrotls.set_log(root[:2] + '\\retroytm_tls_log.txt')
        except Exception:
            pass
        log(retrotls.version())
        st = store.Store(root + '\\library.json')
        iap = st.setting('iap', 0) or 0
        n = net.Net(retrotls, root + '\\tmp', iap, log)
        self.sound = PhoneSound()
        pl = player.Player(n, root + '\\songs', self.sound, st, log,
                           root + '\\clients.json')
        appcore.AppCore.__init__(self, n, pl, st, log)
        self.thumbs = Thumbs(self, root + '\\thumbs')
        self.cookie_file = root + '\\cookie.txt'
        self.local_file = root + '\\local.json'
        self.dirty = 1
        self.fg = 1
        self.lock = e32.Ao_lock()
        self.timer = e32.Ao_timer()
        self.timer2 = e32.Ao_timer()
        self.asked_ap = 0
        n.net_error_cb = self.on_net_error
        self.running = 1
        self.last_draw = 0
        try:
            self.font_flags = (graphics.FONT_ANTIALIAS,
                               graphics.FONT_ANTIALIAS | graphics.FONT_BOLD)
        except AttributeError:
            self.font_flags = None
        self.veil = None
        self.keylog = 0
        self.pstat = [0, 0.0, 0.0, 0.0, time.time()]
        self.ticking = 0
        vol = st.setting('volume', 0.6)
        self.vol_frac = vol

    # ------------------------------------------------------------ window
    def setup(self):
        appuifw.app.screen = 'full'
        try:
            appuifw.app.orientation = 'portrait'
        except Exception:
            pass
        try:
            appuifw.app.directional_pad = False
        except Exception:
            pass
        self.canvas = appuifw.Canvas(redraw_callback=self.on_redraw,
                                     event_callback=self.on_event)
        appuifw.app.body = self.canvas
        appuifw.app.title = u'RetroYTM'
        appuifw.app.exit_key_handler = self.on_back
        appuifw.app.menu = [(u'Exit', self.quit)]
        try:
            appuifw.app.focus = self.on_focus
        except Exception:
            pass
        w, h = self.canvas.size
        self.buf = graphics.Image.new((w, h))
        self.ui = ui.Ui(self, w, h)
        log('canvas %dx%d' % (w, h))
        self.volume_keys(1)
        for code, name in ((key_codes.EKeyUpArrow, 'up'), (key_codes.EKeyDownArrow, 'down'),
                           (key_codes.EKeySelect, 'select')):
            try:
                self.canvas.bind(code, lambda n=name: self.on_key(n))
            except Exception:
                pass
        if not self.store.setting('iap'):
            # first start: choose how to connect (the default connection
            # often cannot start on its own)
            self.asked_ap = 1
            self.timer2.after(0.5, self.ask_first)
        else:
            self.start_auth()
            self.load_root('home')
            self.player.streams.warm()

    def ask_first(self):
        self.pick_ap()
        self.start_auth()
        self.load_root('home')
        self.player.streams.warm()
        self.dirty = 1

    def on_focus(self, fg):
        self.fg = fg
        # the phone's volume keys belong to us only while we are on screen
        self.volume_keys(fg)
        if fg:
            self.dirty = 1

    def volume_keys(self, on):
        """The side volume keys come through the system Remote Control
        service (RemCon), like in the phone's own music player
        (retrovol.pyd). The newest registered target gets them, so this is
        called again whenever playback starts."""
        if not on:
            return
        try:
            import retrovol
            err = retrovol.start()
            log('retrovol start -> %s' % (err,))
            self.rv = (err == 0) and retrovol or 0
        except Exception:
            log('retrovol: %s' % net._exc())
            self.rv = 0

    def poll_volume(self):
        rv = getattr(self, 'rv', 0)
        if not rv:
            return
        st = self.player.state
        if st == 'playing' and getattr(self, 'rv_state', '') != 'playing' and self.fg:
            self.volume_keys(1)
            rv = self.rv
            if not rv:
                return
        self.rv_state = st
        n = rv.poll()
        seen = rv.seen()
        if seen != getattr(self, 'rv_seen', 0):
            self.rv_seen = seen
            log('volume commands seen %d (steps %d)' % (seen, n))
        if n:
            self.change_volume(n)
            self.ui.show_toast(u'Volume %d%%' % int(self.vol_frac * 100 + 0.5))
            self.dirty = 1

    def on_volume_key(self, code):
        try:
            import keycapture
            if self.keylog < 12:
                self.keylog += 1
                log('captured key %s' % (code,))
            if code in (keycapture.EKeyIncVolume, keycapture.EStdKeyIncVolume):
                d = 1
            elif code in (keycapture.EKeyDecVolume, keycapture.EStdKeyDecVolume):
                d = -1
            else:
                return
            now = time.time()
            if now - getattr(self, 'vol_t', 0) < 0.12:
                return                 # one press gives a key code and a scan code
            self.vol_t = now
            self.change_volume(d)
            self.ui.show_toast(u'Volume %d%%' % int(self.vol_frac * 100 + 0.5))
            self.paint()
        except Exception:
            log('volume key failed: %s' % net._exc())

    def on_redraw(self, rect=None):
        self.dirty = 1
        if hasattr(self, 'ui'):
            self.paint()

    def paint(self):
        if not self.fg or not hasattr(self, 'buf'):
            return
        t0 = time.time()
        t1 = t0
        try:
            self.ui.draw(self.buf)
            t1 = time.time()
            self.canvas.blit(self.buf)
        except Exception:
            log('draw failed: %s' % net._exc())
        self.dirty = 0
        now = self.last_draw = time.time()
        # frame statistics: how long drawing and blitting take on the phone
        st = self.pstat
        st[0] += 1
        st[1] += t1 - t0
        st[2] += now - t1
        st[3] = max(st[3], now - t0)
        if now - st[4] > 5.0:
            if st[0] > 3:
                log('frames %d draw %.0f ms blit %.0f ms worst %.0f ms' % (
                    st[0], st[1] * 1000 / st[0], st[2] * 1000 / st[0], st[3] * 1000))
            self.pstat = [0, 0.0, 0.0, 0.0, now]

    def redraw(self):
        self.dirty = 1

    def volume_event(self, ev):
        """The side volume keys, when the canvas gets them. -> 1 if used."""
        code = ev.get('keycode')
        scan = ev.get('scancode')
        d = 0
        if code == key_codes.EKeyIncVolume or scan == key_codes.EStdKeyIncVolume:
            d = 1
        elif code == key_codes.EKeyDecVolume or scan == key_codes.EStdKeyDecVolume:
            d = -1
        if not d:
            return 0
        t = ev.get('type')
        if t in (getattr(key_codes, "EEventKey", 1), getattr(key_codes, "EEventKeyDown", 2)) or t is None:
            self.change_volume(d)
            self.ui.show_toast(u'Volume %d%%' % int(self.vol_frac * 100 + 0.5))
            self.paint()
        return 1

    def on_event(self, ev):
        try:
            if 'keycode' in ev or 'scancode' in ev:
                if self.keylog < 6:
                    self.keylog += 1
                    log('key event %s' % (ev,))
                if self.volume_event(ev):
                    return
            t = ev.get('type')
            kind = None
            if t == key_codes.EButton1Down:
                kind = 'down'
            elif t == key_codes.EDrag:
                kind = 'drag'
            elif t == key_codes.EButton1Up:
                kind = 'up'
            if kind is None or 'pos' not in ev:
                return
            x, y = ev['pos']
            if self.ui.pointer(kind, x, y):
                # paint at once (the loop may sleep up to a second), but
                # skip drag frames that come faster than we can draw
                if kind != 'drag' or time.time() - self.last_draw > 0.03:
                    self.paint()
                else:
                    self.dirty = 1
                    self.kick()
        except Exception:
            log('touch failed: %s' % net._exc())

    def on_key(self, name):
        if self.ui.key(name):
            self.paint()

    def kick(self):
        """Runs the loop again soon (it may be sleeping for a second)."""
        if self.ticking:
            return
        try:
            self.timer.cancel()
        except Exception:
            pass
        self.timer.after(0.02, self.tick)

    def on_back(self):
        self.action(('back',))

    # ------------------------------------------------------------ platform
    def query_text(self, title, default=u''):
        try:
            return appuifw.query(title, 'text', default or u'')
        except Exception:
            return None

    def drives(self):
        try:
            import e32
            ds = [d for d in e32.drive_list() if d[:1].upper() != 'Z']
            return ds
        except Exception:
            return [u'C:', u'E:', u'F:']

    def choose(self, title, options):
        try:
            return appuifw.popup_menu([ui.clean(o) for o in options], ui.clean(title)[:40])
        except Exception:
            return None

    def thumb(self, url, size):
        return self.thumbs.get(url, size)

    def art_color(self, url):
        return self.thumbs.color(url)

    def prefetch_thumb(self, url):
        self.thumbs.prefetch(url)

    def shade(self, p, box):
        # a 25% white veil: a white image blitted through a grey mask
        x1, y1, x2, y2 = [int(v) for v in box]
        x1 = max(0, x1)
        y1 = max(0, y1)
        w = min(x2, self.ui.w) - x1
        h = min(y2, self.ui.h) - y1
        if w <= 0 or h <= 0:
            return
        try:
            if self.veil is None:
                W, H = self.ui.w, self.ui.u(240)
                white = graphics.Image.new((W, H))
                white.clear(0xFFFFFF)
                mask = graphics.Image.new((W, H), 'L')
                mask.clear(0x404040)
                self.veil = (white, mask)
            white, mask = self.veil
            h = min(h, white.size[1])
            p.c.blit(white, target=(x1, y1), source=((0, 0), (w, h)), mask=mask)
        except Exception:
            self.veil = 0
            appcore.AppCore.shade(self, p, box)

    def pick_ap(self):
        try:
            import btsocket as sk
        except ImportError:
            import socket as sk
        try:
            aps = sk.access_points()
        except Exception:
            log('access_points failed: %s' % net._exc())
            return 0
        if not aps:
            appuifw.note(u'No access points. Set one up in Settings.', 'error')
            return 0
        names = [ui.clean(ap['name']) for ap in aps]
        i = appuifw.popup_menu(names, u'Connect with')
        if i is None or i < 0:
            return 0
        iap = aps[i]['iapid']
        self.store.set_setting('iap', iap)
        self.net.iap = iap
        log('access point %d %s' % (iap, names[i].encode('utf-8')))
        return 1

    def on_net_error(self, job):
        # the phone's default connection did not start: ask once
        if self.asked_ap:
            return
        self.asked_ap = 1
        self.timer2.after(0.2, self.ask_ap)

    def ask_ap(self):
        if self.pick_ap():
            self.retry_failed()
            self.dirty = 1

    def volume_frac(self):
        return self.vol_frac

    def change_volume(self, d):
        self.vol_frac = max(0.0, min(1.0, self.vol_frac + d * 0.1))
        self.apply_volume()
        self.store.set_setting('volume', self.vol_frac)

    def apply_volume(self):
        f = round(self.vol_frac * self.gain(), 3)
        if f != getattr(self, 'vol_set', None) or self.sound.s is not getattr(self, 'vol_s', None):
            self.vol_set = f
            self.vol_s = self.sound.s
            self.sound.set_frac(f)

    def quit(self):
        self.running = 0
        self.lock.signal()

    # ------------------------------------------------------------ loop
    def tick(self):
        if not self.running:
            return
        self.ticking = 1
        try:
            anim = self.ui.animate()
            busy = self.net.tick()
            self.player.tick()
            self.tick_extra()
            self.apply_volume()
            self.poll_volume()
            self.thumbs.tick()
            playing = self.player.state in ('playing', 'loading')
            if playing and time.time() - self.last_draw > 0.5:
                self.dirty = 1
            if self.ui.toast and time.time() > self.ui.toast[1]:
                self.ui.toast = None
                self.dirty = 1
            if self.dirty or anim:
                self.paint()
        except Exception:
            log('tick failed: %s' % net._exc())
            busy = 0
            playing = 0
            anim = 0
        self.ticking = 0
        delay = getattr(self, 'rv', 0) and self.fg and 0.2 or 1.0
        if anim or self.ui.fling is not None:
            delay = 0.02
        elif busy or self.thumbs.decode or self.dirty:
            delay = 0.08
        elif playing:
            delay = 0.25
        self.timer.after(delay, self.tick)

    def run(self):
        self.setup()
        self.apply_volume()
        self.timer.after(0.05, self.tick)
        self.lock.wait()
        log('exit')
        for t in (self.timer, self.timer2):
            try:
                t.cancel()
            except Exception:
                pass
        try:
            self.sound.close()
        except Exception:
            pass
        try:
            self.store.save()
        except Exception:
            pass
        try:
            self.rt.shutdown()
        except Exception:
            pass


def main():
    app = None
    try:
        app = PhoneApp()
        app.run()
    except Exception:
        log('fatal: %s' % net._exc())
        try:
            appuifw.note(u'RetroYTM failed: %s' % sys.exc_info()[1], 'error')
        except Exception:
            pass
    try:
        appuifw.app.set_exit()
    except Exception:
        pass
