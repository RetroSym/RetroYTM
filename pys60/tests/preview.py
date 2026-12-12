# PC preview + end-to-end check of the UI with live data: drives AppCore and
# Ui with the real servers (through tests/fake_retrotls.py) and renders the
# screens to PNG files with PIL (Python 3). The phone draws the same calls
# on a PyS60 Canvas.
#
#   python3 tests/preview.py OUTDIR
import os
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
sys.path.insert(0, HERE)

from PIL import Image, ImageDraw, ImageFont

import appcore
import fake_retrotls
import net
import player
import store
import ytm
import ui

FONT = '/usr/share/fonts/noto/NotoSans-Regular.ttf'
BOLD = '/usr/share/fonts/noto/NotoSans-Bold.ttf'
if not os.path.exists(BOLD):
    BOLD = FONT


def rgb(c):
    return ((c >> 16) & 255, (c >> 8) & 255, c & 255)


class PilImage(object):
    def __init__(self, im):
        self.im = im
        self.size = im.size


class PilCanvas(object):
    """The PyS60 drawing calls ui.py uses, on a PIL image."""

    def __init__(self, w, h):
        self.im = Image.new('RGB', (w, h))
        self.d = ImageDraw.Draw(self.im)
        self.fonts = {}

    def font(self, f):
        size = f[1]
        bold = len(f) > 2 and f[2]
        k = (size, bold)
        if k not in self.fonts:
            self.fonts[k] = ImageFont.truetype(bold and BOLD or FONT, size)
        return self.fonts[k]

    def rectangle(self, box, outline=None, fill=None, width=1):
        x1, y1, x2, y2 = box
        if x2 <= x1 or y2 <= y1:
            return
        if fill is not None:
            self.d.rectangle((x1, y1, x2 - 1, y2 - 1), fill=rgb(fill))
        else:
            self.d.rectangle((x1, y1, x2 - 1, y2 - 1), outline=rgb(outline), width=width)

    def ellipse(self, box, outline=None, fill=None, width=1):
        x1, y1, x2, y2 = box
        if fill is not None:
            self.d.ellipse((x1, y1, x2 - 1, y2 - 1), fill=rgb(fill))
        else:
            self.d.ellipse((x1, y1, x2 - 1, y2 - 1), outline=rgb(outline), width=width)

    def polygon(self, pts, outline=None, fill=None):
        self.d.polygon(pts, fill=rgb(fill))

    def line(self, pts, outline=None, width=1):
        self.d.line(pts, fill=rgb(outline), width=width, joint='curve')

    def text(self, pos, s, fill=None, font=None):
        f = self.font(font)
        self.d.text(pos, s, fill=rgb(fill), font=f, anchor='ls')

    def measure_text(self, s, font=None):
        f = self.font(font)
        w = int(self.d.textlength(s, font=f))
        return ((0, -font[1], w, 0), w, len(s))

    def blit(self, img, target=(0, 0)):
        self.im.paste(img.im, (int(target[0]), int(target[1])))


class PcApp(appcore.AppCore):
    def __init__(self, tmp):
        self.tmp = tmp
        self.logs = []
        n = net.Net(fake_retrotls, tmp, log=self.logs.append)
        st = store.Store(os.path.join(tmp, 'lib.json'))
        pl = player.Player(n, tmp, player.FakeSound(), st, log=self.logs.append)
        appcore.AppCore.__init__(self, n, pl, st, self.logs.append)
        self.ui = ui.Ui(self, 360, 640)
        self.font_flags = (0, 1)
        self.thumbs = {}
        self.answers = []     # scripted answers for query_text / choose
        self.quit_called = 0

    def query_text(self, title, default=u''):
        return self.answers and self.answers.pop(0) or None

    def choose(self, title, options):
        a = self.answers and self.answers.pop(0)
        if a is None:
            return None
        return options.index(a)

    def quit(self):
        self.quit_called = 1

    def thumb(self, url, size):
        k = (url, size)
        v = self.thumbs.get(k)
        if v is None:
            path = os.path.join(self.tmp, 'th%d.jpg' % (abs(hash(url)) % 100000))
            self.thumbs[k] = 'loading'

            def done(job, k=k, path=path, size=size):
                if not job.ok:
                    return
                im = Image.open(path).convert('RGB')
                w, h = im.size
                s = min(w, h)
                im = im.crop(((w - s) // 2, (h - s) // 2, (w - s) // 2 + s, (h - s) // 2 + s))
                self.thumbs[k] = PilImage(im.resize((size, size)))
            self.net.fetch(url, '', '', path, done, net.PRI_THUMB, 'thumb')
            return None
        if v == 'loading':
            return None
        return v

    def shade(self, p, box):
        x1, y1, x2, y2 = [int(v) for v in box]
        im = p.c.im
        x2 = min(x2, im.size[0])
        y2 = min(y2, im.size[1])
        if x2 > x1 and y2 > y1:
            part = im.crop((x1, y1, x2, y2))
            im.paste(Image.blend(part, Image.new('RGB', part.size, (255, 255, 255)), 0.25), (x1, y1))

    def art_color(self, url):
        for k, v in self.thumbs.items():
            if k[0] == url and isinstance(v, PilImage):
                im = v.im.resize((1, 1))
                r, g, b = im.getpixel((0, 0))
                return (r << 16) | (g << 8) | b
        return None

    def wait(self, secs=30):
        t0 = time.time()
        while time.time() - t0 < secs:
            busy = self.net.tick()
            self.player.tick()
            if not busy and self.net.idle():
                return 1
            time.sleep(0.02)
        return 0

    def shot(self, name, outdir):
        c = PilCanvas(360, 640)
        self.ui.draw(c)
        path = os.path.join(outdir, name + '.png')
        c.im.save(path)
        return path


def main():
    out = sys.argv[1]
    if not os.path.isdir(out):
        os.makedirs(out)
    tmp = tempfile.mkdtemp(prefix='retroytm-prev')
    app = PcApp(tmp)
    fails = []

    def check(name, cond):
        print('%s %s' % (cond and 'PASS' or 'FAIL', name))
        if not cond:
            fails.append(name)
    u = app.ui
    app.action(('tab', 'home'))
    app.wait()
    app.ui.draw(PilCanvas(360, 640))   # asks for the thumbnails
    app.wait()
    home = u.roots['home']
    check('home has shelves', len(home['shelves']) >= 2)
    check('home has mood chips', len(home.get('chips') or []) >= 3)
    app.shot('1-home', out)
    n0 = len(home['shelves'])
    app.action(('homemore',))
    app.wait()
    check('home loads more', len(home['shelves']) > n0)
    if len(home['shelves']) <= n0:
        print(n0, len(home['shelves']), home.get('more_loading'), bool(home.get('cont')), app.logs[-6:])
    app.action(('chip', home['chips'][1]))
    app.wait()
    app.ui.draw(PilCanvas(360, 640))
    app.wait()
    check('mood chip home', len(home['shelves']) >= 1 and home.get('chip') is not None)
    app.shot('1b-home-chip', out)
    app.action(('chip', home['chips'][1]))
    app.wait()
    app.action(('tab', 'explore'))
    app.wait()
    app.ui.draw(PilCanvas(360, 640))
    app.wait()
    check('explore has shelves', len(u.roots['explore']['shelves']) >= 3)
    app.shot('2-explore', out)
    u.roots['explore']['scroll'] = 2200
    app.shot('2b-explore-moods', out)
    app.answers = [u'daft punk']
    app.action(('search',))
    app.wait()
    app.ui.draw(PilCanvas(360, 640))
    app.wait()
    pg = u.page()
    check('search results', pg['type'] == 'search' and len(pg['items']) >= 5)
    check('search suggestions', len(pg.get('suggest') or []) >= 1)
    app.shot('3-search', out)
    # play the first result (radio)
    first = pg['items'][0]
    other = [it for it in pg['items'][1:] if it['kind'] in ('song', 'video')][-1]
    app.action(('open', first))
    app.wait(60)
    check('radio queue', len(app.player.queue) >= 10)
    app.ui.draw(PilCanvas(360, 640))
    app.wait()
    app.shot('4-search-mini', out)
    app.action(('filter', 'albums'))
    app.wait()
    album = u.page()['items'][0]
    app.action(('open', album))
    app.wait()
    app.ui.draw(PilCanvas(360, 640))
    app.wait()
    d = u.page().get('data')
    check('album page', d is not None and len(u.page_tracks(u.page())) >= 5)
    app.shot('5-album', out)
    app.action(('now',))
    app.ui.draw(PilCanvas(360, 640))
    app.wait()
    app.ui.draw(PilCanvas(360, 640))
    app.wait()
    app.shot('6-now', out)
    app.action(('like', app.player.current()))
    app.action(('shuffle',))
    check('shuffle on', app.player.shuffle == 1)
    app.action(('repeat',))
    check('repeat all', app.player.repeat == 'all')
    app.action(('nowtab', 'queue'))
    app.shot('7-queue', out)
    n = len(app.player.queue)
    app.player.remove(app.player.index + 1)
    check('queue remove', len(app.player.queue) == n - 1)
    app.action(('nowtab', 'lyrics'))
    app.ui.draw(PilCanvas(360, 640))
    app.wait()
    check('lyrics loaded', app.lyrics is not None and app.lyrics['state'] in ('ok', 'none'))
    # show a synced line in the middle of the song
    real_pos = app.player.position
    app.player.position = lambda: 75.0
    app.shot('7b-lyrics', out)
    app.player.position = real_pos
    app.action(('nowtab', 'related'))
    app.ui.draw(PilCanvas(360, 640))
    app.wait()
    app.ui.draw(PilCanvas(360, 640))
    app.wait()
    check('related loaded', app.related is not None and app.related['state'] == 'ok')
    app.shot('7c-related', out)
    app.action(('shuffle',))
    app.action(('repeat',))
    app.action(('repeat',))
    app.action(('back',))
    app.action(('back',))
    app.action(('back',))
    app.action(('tab', 'library'))
    app.answers = [u'Add to playlist...', u'New playlist...', u'Road trip']
    app.action(('itemmenu', first))
    app.shot('8-library', out)
    app.action(('lib', 'pl:Road trip'))
    check('playlist has the song', len(u.page()['items']) == 1)
    app.shot('9-playlist', out)
    # 0.4.0: save a song for offline in the background
    app.action(('back',))
    app.answers = [app.dl_label(other)]
    app.action(('itemmenu', other))
    t0 = time.time()
    while time.time() - t0 < 120 and app.player.download_state(other['id']) in ('queued', 'loading'):
        app.net.tick()
        app.player.tick()
        time.sleep(0.02)
    st = app.player.download_state(other['id'])
    check('download saved (%s)' % st, st in ('done', 'partial'))
    app.action(('lib', 'downloads'))
    check('downloads page', len(u.page()['items']) == 1)
    app.ui.draw(PilCanvas(360, 640))
    app.wait()
    app.shot('10-downloads', out)
    app.action(('back',))
    app.action(('lib', 'settings'))
    check('settings page', u.page()['type'] == 'settings')
    check('sign-in row when signed out', [r for r in app.settings_rows() if r[0] == 'set:signin'])
    app.shot('11-settings', out)
    app.action(('back',))
    # 0.5.0: the library as it looks signed in (drawing only: dummy cookie,
    # nothing is sent)
    ytm.SESSION['cookie'] = 'SAPISID=preview-only'
    app.account = {'name': u'Preview User', 'handle': u'@preview', 'photo': u''}
    check('account rows when signed in', [r for r in app.settings_rows() if r[0] == 'set:signout'])
    app.shot('14-library-signed-in', out)
    ytm.SESSION['cookie'] = ''
    app.account = None
    # smoothness: pressed look, fling, skeleton
    app.action(('tab', 'home'))
    u.roots['home']['scroll'] = 0
    app.ui.draw(PilCanvas(360, 640))
    check('pressed look on touch', u.pointer('down', 80, 250) == 1)
    app.shot('12-pressed', out)
    u.down = None
    u.pointer('down', 180, 560)
    for k in range(1, 9):
        time.sleep(0.01)
        u.pointer('drag', 180, 560 - k * 30)
    u.pointer('up', 180, 560 - 8 * 30)
    s0 = u.roots['home']['scroll']
    t = time.time()
    n = 0
    while u.fling is not None and n < 200:
        t += 0.02
        u.animate(t)
        n += 1
    check('fling keeps scrolling (%d -> %d px, %d frames)' % (s0, u.roots['home']['scroll'], n),
          u.roots['home']['scroll'] > s0 + 100 and 3 < n < 200)
    ex = u.roots['explore']
    keep = dict(ex)
    ex['loading'] = 1
    ex['shelves'] = []
    u.tab = 'explore'
    app.shot('13-skeleton', out)
    ex.clear()
    ex.update(keep)
    # draw time on the PC (relative numbers only; the 808 is far slower)
    u.tab = 'home'
    c = PilCanvas(360, 640)
    t = time.time()
    for k in range(10):
        u.draw(c)
    print('home draw %.1f ms' % ((time.time() - t) * 100))
    print('log tail:')
    for l in app.logs[-5:]:
        print('  ' + l[:160])
    print('%d failed' % len(fails))
    sys.exit(len(fails) > 0)


if __name__ == '__main__':
    main()
