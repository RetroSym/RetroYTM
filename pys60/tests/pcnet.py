# PC transport for the tests: does what RetroTLS does on the phone.
import socket
import sys

# IPv4 only (the laptop's IPv6 route is broken)
_gai = socket.getaddrinfo
socket.getaddrinfo = lambda h, p, f=0, *a, **k: _gai(h, p, socket.AF_INET, *a, **k)
try:
    import urllib.request as ur
except ImportError:
    import urllib2 as ur


def fetch(url, headers='', body=None, timeout=30):
    h = {}
    for line in headers.split('\r\n'):
        if ':' in line:
            k, v = line.split(':', 1)
            h[k.strip()] = v.strip()
    if not body:
        body = None
    if body is not None and not isinstance(body, bytes):
        body = body.encode('utf-8')
    req = ur.Request(url, body, h)
    r = ur.urlopen(req, timeout=timeout)
    return r.read()
