# net: a small job queue over RetroTLS (retrotls.pyd, HTTPS in a native
# thread). RetroTLS runs one transfer at a time; this queue decides which
# job goes next (user actions first, then the song, then thumbnails) and
# calls back on the UI thread from tick(). Python 2.5 compatible; the PC
# tests drive it with tests/fake_retrotls.py.
import os
import time

import rjson

PRI_UI = 0          # what the user is waiting for (search, pages, player URL)
PRI_SONG = 1        # audio chunks
PRI_THUMB = 2       # thumbnails
PRI_PREFETCH = 3    # the next song in the queue

E_CONNECT = -3
E_DNS = -2
E_TIMEOUT = -12
E_HTTP = -5
E_NET = -14



try:
    unicode
except NameError:      # PC tests on Python 3: nothing to convert
    class unicode(object):
        pass


def _b(v):
    """str for the native module: unicode becomes UTF-8, None empty."""
    if v is None:
        return ''
    if isinstance(v, unicode):
        return v.encode('utf-8')
    return v

class Job(object):
    def __init__(self, url, headers, body, path, cb, pri, tag, flags=0, alt_url=None):
        self.url = url
        self.headers = headers or ''
        self.body = body or ''
        self.path = path
        self.cb = cb
        self.pri = pri
        self.tag = tag
        self.flags = flags
        self.alt_url = alt_url
        self.handle = None
        self.ok = 0
        self.err = 0
        self.detail = 0
        self.http = 0
        self.msg = ''
        self.done = 0
        self.total = -1
        self.cancelled = 0
        self.used_alt = 0


class Net(object):
    def __init__(self, rt, tmpdir, iap=0, log=None):
        self.rt = rt
        self.tmpdir = tmpdir
        self.iap = iap
        self.log = log
        self.queue = []
        self.cur = None
        self.seq = 0
        self.busy_cb = None        # called with 1/0 when work starts/stops
        self.net_error_cb = None   # called when the access point cannot start

    def _log(self, s):
        if self.log:
            try:
                self.log(s)
            except Exception:
                pass

    def tmp(self, name):
        self.seq += 1
        return os.path.join(self.tmpdir, '%s%d.tmp' % (name, self.seq % 1000))

    def fetch(self, url, headers, body, path, cb, pri=PRI_UI, tag=None, flags=0,
              alt_url=None):
        j = Job(url, headers, body, path, cb, pri, tag, flags, alt_url)
        self.seq += 1
        # stable order: priority, then first come first served
        self.queue.append((pri, self.seq, j))
        self.queue.sort()
        self.kick()
        return j

    def api(self, req, parse, cb, tag=None, pri=PRI_UI):
        """req = (url, headers, body); cb(result, error_text)."""
        path = self.tmp('api')

        def done(job, parse=parse, cb=cb, path=path):
            if job.cancelled:
                self._rm(path)
                return
            if not job.ok:
                msg = job.msg or 'network error'
                if job.http and ('%d' % job.http) not in msg:
                    msg = '%s %d' % (msg, job.http)
                cb(None, msg)
                return
            try:
                f = open(path, 'rb')
                data = f.read()
                f.close()
            except Exception:
                cb(None, 'cannot read the answer')
                return
            self._rm(path)
            try:
                res = parse(data)
            except Exception:
                self._log('parse failed: %s' % _exc())
                cb(None, 'unexpected answer from the server')
                return
            cb(res, None)
        return self.fetch(req[0], req[1], req[2], path, done, pri, tag)

    def _rm(self, path):
        try:
            os.remove(path)
        except Exception:
            pass

    def cancel(self, tag):
        """Drops queued jobs with this tag (their callbacks run with
        cancelled set) and stops the running one."""
        keep = []
        gone = []
        for e in self.queue:
            if e[2].tag == tag:
                e[2].cancelled = 1
                gone.append(e[2])
            else:
                keep.append(e)
        self.queue = keep
        for j in gone:
            self._finish(j)
        if self.cur is not None and self.cur.tag == tag:
            self.cur.cancelled = 1
            try:
                self.rt.cancel(self.cur.handle)
            except Exception:
                pass

    def drop(self, tag, max_keep):
        """Keeps only the newest max_keep queued jobs of a tag (thumbnails)."""
        mine = [e for e in self.queue if e[2].tag == tag]
        if len(mine) <= max_keep:
            return
        mine.sort()
        mine.reverse()
        gone = {}
        for e in mine[max_keep:]:
            e[2].cancelled = 1
            gone[e[1]] = 1
        self.queue = [e for e in self.queue if e[1] not in gone]
        for e in mine[max_keep:]:
            self._finish(e[2])

    def idle(self):
        return self.cur is None and not self.queue

    def kick(self):
        if self.cur is not None or not self.queue:
            return
        pri, seq, j = self.queue.pop(0)
        self.cur = j
        j.t0 = time.time()
        try:
            url, path = _b(j.url), _b(j.path)
            if j.headers or j.body or j.flags:
                j.handle = self.rt.request(url, path, _b(j.headers), _b(j.body), self.iap, j.flags)
            else:
                j.handle = self.rt.start(url, path, self.iap)
        except Exception:
            j.ok = 0
            j.err = -11
            j.msg = 'cannot start: %s' % _exc()
            if self.log:
                self.log(j.msg)
            self.cur = None
            self._finish(j)
            return
        if self.busy_cb:
            self.busy_cb(1)

    def progress(self, job):
        """(bytes done, total) of a running job."""
        return job.done, job.total

    def tick(self):
        """Polls the running job; returns 1 while there is work."""
        j = self.cur
        if j is None:
            self.kick()
            return self.cur is not None
        try:
            state, done, total, err = self.rt.status(j.handle)
        except Exception:
            state, done, total, err = 6, 0, -1, -8
        j.done = done
        j.total = total
        if state < 5:
            return 1
        try:
            info = self.rt.info(j.handle)
            j.err, j.detail, j.http = info[0], info[1], info[2]
            j.msg = info[4]
        except Exception:
            j.err = err
        try:
            self.rt.close(j.handle)
        except Exception:
            pass
        j.ok = (state == 5)
        self.cur = None
        if (not j.ok and not j.cancelled and j.alt_url and
                j.err in (E_CONNECT, E_DNS, E_TIMEOUT)):
            # the stream's own fallback server (from its 'mn' parameter)
            self._log('retrying on the fallback server: %s' % j.msg)
            j.url = j.alt_url
            j.alt_url = None
            j.used_alt = 1
            self.queue.insert(0, (j.pri, -1, j))
        else:
            self._finish(j)
        self.kick()
        if self.cur is None and self.busy_cb:
            self.busy_cb(0)
        return self.cur is not None

    def _finish(self, j):
        if j.cancelled:
            j.ok = 0
        if not j.ok and j.err == E_NET and self.net_error_cb:
            try:
                self.net_error_cb(j)
            except Exception:
                pass
        t1 = time.time()
        try:
            j.cb(j)
        except Exception:
            self._log('callback failed: %s' % _exc())
        t2 = time.time()
        if t2 - t1 > 0.15 or t1 - getattr(j, 't0', t1) > 1.5:
            # timing line for slow requests: network+TLS time, then parse/draw time
            u = j.url.split('?')[0].split('/')
            self._log('slow %s net %.1fs cb %.2fs' % ('/'.join(u[-2:])[:40], t1 - getattr(j, 't0', t1), t2 - t1))


def _exc():
    import sys
    import traceback
    t, v, tb = sys.exc_info()
    try:
        return ''.join(traceback.format_exception(t, v, tb))[-600:]
    finally:
        del tb


def stream_fallback(url):
    """The same stream URL on the fallback server named in its 'mn'
    parameter (rr<fvip>---<second mn>.googlevideo.com), or None. Knows both
    the query form (?mn=a,b&fvip=5) and the path form of HLS segments
    (/mn/a,b/.../fvip/5/)."""
    try:
        i = url.index('://') + 3
        host_end = url.index('/', i)
        host = url[i:host_end]
        if not host.endswith('.googlevideo.com'):
            return None
        mn = fvip = None
        if '?' in url:
            q = url[url.index('?') + 1:]
            for part in q.split('&'):
                if part.startswith('mn='):
                    mn = part[3:].replace('%2C', ',').split(',')
                elif part.startswith('fvip='):
                    fvip = part[5:]
        else:
            parts = url[host_end + 1:].split('/')
            for k in range(len(parts) - 1):
                if parts[k] == 'mn' and mn is None:
                    mn = parts[k + 1].replace('%2C', ',').split(',')
                elif parts[k] == 'fvip' and fvip is None:
                    fvip = parts[k + 1]
        if not mn or len(mn) < 2 or not fvip:
            return None
        alt = 'rr%s---%s.googlevideo.com' % (fvip, mn[1])
        if alt == host:
            return None
        return url[:i] + alt + url[host_end:]
    except ValueError:
        return None
