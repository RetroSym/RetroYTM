# auth: sign-in with a browser cookie (cookie.txt on the memory card).
# The cookie is read from the file, kept in memory, sent only to
# music.youtube.com, and never written to a log. Requests are signed with
# SAPISIDHASH (SHA-1 of "time SAPISID origin"), as web clients do.
# Python 2.5 compatible.
import sys
import time

ORIGIN = 'https://music.youtube.com'
NEEDED = ('__Secure-3PAPISID', 'SAPISID')

try:
    import hashlib
    _sha1 = hashlib.sha1
except Exception:          # PyS60 builds without _hashlib / _sha
    _sha1 = None


def _rol(v, n):
    return ((v << n) | (v >> (32 - n))) & 0xFFFFFFFF


def sha1_hex_pure(data):
    """SHA-1 of a byte string in plain Python (a few short strings per
    request, so speed does not matter)."""
    h = [0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0]
    b = [ord(c) for c in data] if isinstance(data, str) else list(data)
    n = len(b) * 8
    b.append(0x80)
    while len(b) % 64 != 56:
        b.append(0)
    for i in range(7, -1, -1):
        b.append((n >> (i * 8)) & 0xFF)
    for off in range(0, len(b), 64):
        w = []
        for i in range(16):
            j = off + i * 4
            w.append((b[j] << 24) | (b[j + 1] << 16) | (b[j + 2] << 8) | b[j + 3])
        for i in range(16, 80):
            w.append(_rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1))
        a, bb, c, d, e = h
        for i in range(80):
            if i < 20:
                f = (bb & c) | ((~bb) & d)
                k = 0x5A827999
            elif i < 40:
                f = bb ^ c ^ d
                k = 0x6ED9EBA1
            elif i < 60:
                f = (bb & c) | (bb & d) | (c & d)
                k = 0x8F1BBCDC
            else:
                f = bb ^ c ^ d
                k = 0xCA62C1D6
            t = (_rol(a, 5) + (f & 0xFFFFFFFF) + e + k + w[i]) & 0xFFFFFFFF
            e = d
            d = c
            c = _rol(bb, 30)
            bb = a
            a = t
        h = [(x + y) & 0xFFFFFFFF for x, y in zip(h, [a, bb, c, d, e])]
    return ''.join(['%08x' % x for x in h])


def sha1_hex(data):
    if _sha1 is not None:
        try:
            return _sha1(data).hexdigest()
        except Exception:
            pass
    return sha1_hex_pure(data)


def parse_cookie(text):
    """cookie.txt -> 'name=value; ...' for youtube.com, or '' when it has
    no SAPISID. Takes a Netscape cookies.txt export (browser add-ons), or
    the Cookie header copied from the browser (with or without 'Cookie:')."""
    if not isinstance(text, str):
        # unicode on Python 2, bytes on Python 3: ASCII str either way
        text = text.decode('latin-1').encode('ascii', 'ignore')
        if not isinstance(text, str):
            text = text.decode('ascii')
    pairs = []
    seen = {}
    lines = text.replace('\r', '\n').split('\n')
    for line in lines:
        s = line.strip()
        if s.startswith('#HttpOnly_'):
            s = s[len('#HttpOnly_'):]
        elif not s or s.startswith('#'):
            continue
        parts = s.split('\t')
        if len(parts) >= 7:
            dom = parts[0].lstrip('.').lower()
            if dom == 'youtube.com' or dom.endswith('.youtube.com'):
                name, value = parts[5].strip(), parts[6].strip()
                if name and name not in seen:
                    seen[name] = 1
                    pairs.append((name, value))
            continue
        if s.lower().startswith('cookie:'):
            s = s[7:]
        for p in s.split(';'):
            if '=' in p:
                name, value = p.split('=', 1)
                name = name.strip()
                if name and name not in seen:
                    seen[name] = 1
                    pairs.append((name, value.strip()))
    if not sapisid_of(pairs):
        return ''
    return '; '.join(['%s=%s' % kv for kv in pairs])


def sapisid_of(pairs):
    d = dict(pairs)
    for k in NEEDED:
        if d.get(k):
            return d[k]
    return ''


def sapisid(cookie):
    pairs = []
    for p in cookie.split(';'):
        if '=' in p:
            k, v = p.split('=', 1)
            pairs.append((k.strip(), v.strip()))
    return sapisid_of(pairs)


def headers(cookie, now=None):
    """Extra request headers for a signed-in call ([] when signed out)."""
    sid = cookie and sapisid(cookie)
    if not sid:
        return []
    ts = int(now or time.time())
    msg = '%d %s %s' % (ts, sid, ORIGIN)
    if sys.version_info[0] >= 3:
        msg = msg.encode('ascii')          # PC tests
    digest = sha1_hex(msg)
    return [('Cookie', cookie + '; SOCS=CAI'),
            ('Authorization', 'SAPISIDHASH %d_%s' % (ts, digest)),
            ('X-Goog-AuthUser', '0'), ('X-Origin', ORIGIN)]


def read_file(path):
    """The cookie from a file on the card, or ''."""
    try:
        f = open(path, 'rb')
        raw = f.read()
        f.close()
    except Exception:
        return ''
    return parse_cookie(raw)
