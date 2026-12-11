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
        if self.vol is not None:
            try:
                self.s.set_volume(self.vol)
            except Exception:
                pass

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

    def set_volume(self, v):
        self.vol = v
        if self.s is not None:
            try:
                self.s.set_volume(v)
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
            self.app.net.fetch(url, '', '', part, done, net.PRI_THUMB, 'thumb')
            self.app.net.drop('thumb', 14)
        return None

    def tick(self):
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
            self.load_root('home')
            self.player.streams.warm()

    def ask_first(self):
        self.pick_ap()
        self.load_root('home')
        self.player.streams.warm()
        self.dirty = 1

    def on_focus(self, fg):
        self.fg = fg
        if fg:
            self.dirty = 1

    def on_redraw(self, rect=None):
        self.dirty = 1
        if hasattr(self, 'ui'):
            self.paint()

    def paint(self):
        if not self.fg or not hasattr(self, 'buf'):
            return
        try:
            self.ui.draw(self.buf)
            self.canvas.blit(self.buf)
        except Exception:
            log('draw failed: %s' % net._exc())
        self.dirty = 0
        self.last_draw = time.time()

    def redraw(self):
        self.dirty = 1

    def on_event(self, ev):
        try:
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
                if kind == 'drag':
                    self.paint()       # follow the finger now
                else:
                    self.dirty = 1
        except Exception:
            log('touch failed: %s' % net._exc())

    def on_key(self, name):
        if self.ui.key(name):
            self.dirty = 1

    def on_back(self):
        self.action(('back',))

    # ------------------------------------------------------------ platform
    def query_text(self, title, default=u''):
        try:
            return appuifw.query(title, 'text', default or u'')
        except Exception:
            return None

    def choose(self, title, options):
        try:
            return appuifw.popup_menu([ui.clean(o) for o in options], ui.clean(title)[:40])
        except Exception:
            return None

    def thumb(self, url, size):
        return self.thumbs.get(url, size)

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
        mx = self.sound.max_volume() or 10
        self.sound.set_volume(int(mx * self.vol_frac + 0.5))

    def quit(self):
        self.running = 0
        self.lock.signal()

    # ------------------------------------------------------------ loop
    def tick(self):
        if not self.running:
            return
        try:
            busy = self.net.tick()
            self.player.tick()
            self.thumbs.tick()
            playing = self.player.state in ('playing', 'loading')
            if playing and time.time() - self.last_draw > 0.5:
                self.dirty = 1
            if self.ui.toast and time.time() > self.ui.toast[1]:
                self.ui.toast = None
                self.dirty = 1
            if self.dirty:
                self.paint()
        except Exception:
            log('tick failed: %s' % net._exc())
            busy = 0
            playing = 0
        delay = 1.0
        if busy or self.thumbs.decode or self.dirty:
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
