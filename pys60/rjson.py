# rjson: small JSON reader/writer for Python for S60 2.0 (Python 2.5, no
# json module). Also runs on Python 2.7 and 3 for the PC tests.
#
# loads(data) takes bytes (UTF-8) or unicode and returns dict / list /
# unicode / int / float / True / False / None. The tokenizer is one compiled
# regular expression (C speed in sre), the tree is built with an explicit
# stack, so deep documents need no recursion.
#
# dumps(obj) writes ASCII-only JSON (non-ASCII as \uXXXX).
import re

try:
    unicode
except NameError:          # Python 3
    unicode = str
    unichr = chr

_TOK = re.compile(
    r'[ \t\r\n]*(?:'
    r'"([^"\\]*(?:\\.[^"\\]*)*)"'                 # 1 string body
    r'|(-?[0-9]+)(\.[0-9]+)?([eE][-+]?[0-9]+)?'   # 2 int, 3 frac, 4 exp
    r'|(true|false|null)'                         # 5
    r'|([\[\]{}:,])'                              # 6
    r')', re.S)

_ESC_RE = re.compile(
    r'\\(?:u([dD][89abAB][0-9a-fA-F]{2})\\u([dD][c-fC-F][0-9a-fA-F]{2})'
    r'|u([0-9a-fA-F]{4})|(.))', re.S)
_SIMPLE = {'"': u'"', '\\': u'\\', '/': u'/', 'b': u'\b', 'f': u'\f',
           'n': u'\n', 'r': u'\r', 't': u'\t'}
_CONST = {'true': True, 'false': False, 'null': None}


class JSONError(ValueError):
    pass


def _esc(m):
    hi = m.group(1)
    if hi is not None:
        a = int(hi, 16)
        b = int(m.group(2), 16)
        cp = 0x10000 + ((a - 0xD800) << 10) + (b - 0xDC00)
        try:
            return unichr(cp)
        except ValueError:       # narrow build: keep the surrogate pair
            return unichr(a) + unichr(b)
    u = m.group(3)
    if u is not None:
        return unichr(int(u, 16))
    c = m.group(4)
    if c in _SIMPLE:
        return _SIMPLE[c]
    raise JSONError('bad escape \\%s' % c)


def _string(s):
    if '\\' in s:
        return _ESC_RE.sub(_esc, s)
    return s


_native = None


def use_native(fn):
    """fn = retrotls.jloads (C reader); None switches back to Python."""
    global _native
    _native = fn


def loads(data):
    if _native is not None:
        try:
            if isinstance(data, unicode):
                data = data.encode('utf-8')
            return _native(data)
        except Exception:
            pass             # fall back to the Python reader below
    if not isinstance(data, unicode):
        data = data.decode('utf-8', 'replace')
    match = _TOK.match
    pos = 0
    end = len(data)
    stack = []           # containers being built
    keys = []            # pending dict key per container (None for lists)
    want_key = False
    result = None
    have = False
    while 1:
        m = match(data, pos)
        if m is None or m.end() == pos:
            # only whitespace left?
            if data[pos:].strip() == u'' and have and not stack:
                return result
            raise JSONError('bad JSON at %d' % pos)
        pos = m.end()
        g = m.group
        p = g(6)
        if p is not None:
            if p == u'{':
                stack.append({})
                keys.append(None)
                want_key = True
                continue
            if p == u'[':
                stack.append([])
                keys.append(None)
                want_key = False
                continue
            if p == u',':
                want_key = isinstance(stack[-1], dict)
                continue
            if p == u':':
                continue
            # } or ]
            if not stack:
                raise JSONError('unexpected %s at %d' % (p, pos))
            val = stack.pop()
            keys.pop()
            want_key = False
        else:
            s = g(1)
            if s is not None:
                val = _string(s)
                if want_key:
                    keys[-1] = val
                    want_key = False
                    continue
            elif g(2) is not None:
                if g(3) is None and g(4) is None:
                    val = int(g(2))
                else:
                    val = float(g(2) + (g(3) or u'') + (g(4) or u''))
            elif g(5) is not None:
                val = _CONST[g(5)]
            else:
                if pos >= end and have and not stack:
                    return result
                raise JSONError('bad JSON at %d' % pos)
        # place val
        if stack:
            top = stack[-1]
            if isinstance(top, list):
                top.append(val)
            else:
                top[keys[-1]] = val
        else:
            result = val
            have = True
            if data[pos:].strip() == u'':
                return result
            raise JSONError('extra data at %d' % pos)


_OUT_ESC = {u'"': u'\\"', u'\\': u'\\\\', u'\n': u'\\n', u'\r': u'\\r',
            u'\t': u'\\t', u'\b': u'\\b', u'\f': u'\\f'}
_NEEDS = re.compile(u'[\x00-\x1f"\\\\\x7f-\uffff]')


def _qrepl(m):
    c = m.group(0)
    r = _OUT_ESC.get(c)
    if r is not None:
        return r
    return u'\\u%04x' % ord(c)


def _quote(s):
    if not isinstance(s, unicode):
        s = s.decode('utf-8', 'replace')
    return u'"' + _NEEDS.sub(_qrepl, s) + u'"'


def dumps(obj):
    """ASCII JSON text (a native str on both Python 2 and 3)."""
    out = []
    _dump(obj, out)
    return str(u''.join(out))


def _dump(obj, out):
    if obj is None:
        out.append(u'null')
    elif obj is True:
        out.append(u'true')
    elif obj is False:
        out.append(u'false')
    elif isinstance(obj, (int, float)) or type(obj).__name__ == 'long':
        out.append(unicode(repr(obj)).rstrip(u'L'))
    elif isinstance(obj, (unicode, str)) or type(obj).__name__ == 'bytes':
        out.append(_quote(obj))
    elif isinstance(obj, (list, tuple)):
        out.append(u'[')
        first = 1
        for v in obj:
            if not first:
                out.append(u',')
            first = 0
            _dump(v, out)
        out.append(u']')
    elif isinstance(obj, dict):
        out.append(u'{')
        first = 1
        for k in obj.keys():
            if not first:
                out.append(u',')
            first = 0
            out.append(_quote(k))
            out.append(u':')
            _dump(obj[k], out)
        out.append(u'}')
    else:
        out.append(_quote(unicode(obj)))
