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
    check('home has shelves', len(u.roots['home']['shelves']) >= 2)
    app.shot('1-home', out)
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
    app.shot('3-search', out)
    # play the first result (radio)
    first = pg['items'][0]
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
    app.shot('6-now', out)
    app.action(('like', app.player.current()))
    app.action(('queue',))
    app.shot('7-queue', out)
    app.action(('back',))
    app.action(('back',))
    app.action(('tab', 'library'))
    app.answers = [u'Add to playlist...', u'New playlist...', u'Road trip']
    app.action(('itemmenu', first))
    app.shot('8-library', out)
    app.action(('lib', 'pl:Road trip'))
    check('playlist has the song', len(u.page()['items']) == 1)
    app.shot('9-playlist', out)
    print('log tail:')
    for l in app.logs[-5:]:
        print('  ' + l[:160])
    print('%d failed' % len(fails))
    sys.exit(len(fails) > 0)


if __name__ == '__main__':
    main()
