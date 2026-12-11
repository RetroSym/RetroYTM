# A stand-in for retrotls.pyd on the PC: same calls, same states, one
# transfer at a time in a background thread (urllib). Used by the tests to
# run net.py / player.py against the real servers.
import os
import socket
import threading

# the laptop's IPv6 route is broken: resolve IPv4 only (the phone does too)
_gai = socket.getaddrinfo


def _gai4(host, port, family=0, *a, **k):
    return _gai(host, port, socket.AF_INET, *a, **k)


socket.getaddrinfo = _gai4

try:
    import urllib.request as ur
    import urllib.error as ue
except ImportError:
    import urllib2 as ur
    ue = ur

QUEUED, CONNECTING, TLS, WAITING, BODY, DONE, FAILED, CANCELLED = range(8)
APPEND = 1
E_CONNECT, E_HTTP, E_CANCEL = -3, -5, -10

_jobs = {}
_lock = threading.Lock()
_next = [1]
_sem = threading.Semaphore(0)
_order = []
_worker = [None]
calls = []          # (url, headers) of every request, for the tests
refuse_hosts = []   # hosts that fail with E_CONNECT (fallback test)


def _run():
    while 1:
        _sem.acquire()
        with _lock:
            h = _order.pop(0)
            j = _jobs[h]
        if j['cancel']:
            j.update(state=CANCELLED, err=E_CANCEL, msg='cancelled')
            continue
        j['state'] = CONNECTING
        try:
            host = j['url'].split('/')[2]
            if host in refuse_hosts:
                raise IOError('refused')
            hdr = {}
            for line in (j['headers'] or '').split('\r\n'):
                if ':' in line:
                    k, v = line.split(':', 1)
                    hdr[k.strip()] = v.strip()
            body = j['body'] or None
            if body is not None and not isinstance(body, bytes):
                body = body.encode('utf-8')
            r = ur.urlopen(ur.Request(j['url'], body, hdr), timeout=30)
            j['http'] = r.getcode()
            data = r.read()
            mode = (j['flags'] & APPEND) and 'ab' or 'wb'
            f = open(j['path'], mode)
            f.write(data)
            f.close()
            j.update(state=DONE, done=len(data), total=len(data), err=0,
                     msg='OK, %d bytes' % len(data))
        except ue.HTTPError as e:
            j.update(state=FAILED, err=E_HTTP, detail=e.code, http=e.code,
                     msg='HTTP error %d' % e.code)
        except Exception as e:
            j.update(state=FAILED, err=E_CONNECT, msg='cannot connect (%s)' % e)


def _ensure():
    if _worker[0] is None:
        t = threading.Thread(target=_run)
        t.daemon = True
        t.start()
        _worker[0] = t


def start(url, path, iap=0):
    return request(url, path, '', '', iap, 0)


def request(url, path, headers, body, iap=0, flags=0):
    _ensure()
    calls.append((url, headers))
    with _lock:
        h = _next[0]
        _next[0] += 1
        _jobs[h] = {'url': url, 'path': path, 'headers': headers, 'body': body,
                    'flags': flags, 'state': QUEUED, 'done': 0, 'total': -1,
                    'err': 0, 'detail': 0, 'http': 0, 'msg': '', 'cancel': 0}
        _order.append(h)
    _sem.release()
    return h


def status(h):
    j = _jobs[h]
    return (j['state'], j['done'], j['total'], j['state'] >= DONE and j['err'] or 0)


def info(h):
    j = _jobs[h]
    return (j['err'], j['detail'], j['http'], 0, j['msg'], '')


def cancel(h):
    _jobs[h]['cancel'] = 1


def close(h):
    if _jobs[h]['state'] < DONE:
        _jobs[h]['cancel'] = 1
        return 0
    del _jobs[h]
    return 1
