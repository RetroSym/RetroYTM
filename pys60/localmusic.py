# localmusic: the music files already on the phone (F:\Music and so on), as
# song items the player can queue, plus a tiny ID3v2 writer for the songs
# RetroYTM saves to a folder. Python 2.5 compatible (PyS60 2.0); also runs
# on Python 2.7 and 3 for the PC tests.
import os

try:
    unicode
except NameError:          # Python 3
    unicode = str
try:
    bytes
except NameError:          # Python 2.5 has no bytes type: str is the byte string
    bytes = str

EXTS = ('.mp3', '.aac', '.m4a', '.mp4', '.wma', '.amr', '.wav', '.mid')
SKIP_DIRS = ('private', 'sys', 'system', 'resource', 'data', 'predefgallery',
             'attachments', 'cities', 'lifeblog', 'symbigram')
MAX_FILES = 4000


def _byte(x):
    return x if isinstance(x, int) else ord(x)


def _is(data, tag):
    """data (bytes or str) starts with ASCII tag."""
    head = data[:len(tag)]
    if not isinstance(head, str):
        head = head.decode('latin-1')
    return head == tag


def _text(data):
    """An ID3 text frame body (encoding byte + text) -> unicode."""
    if not data:
        return u''
    enc = _byte(data[0])
    body = data[1:]
    try:
        if enc == 1:
            s = body.decode('utf-16')
        elif enc == 2:
            s = body.decode('utf-16-be')
        elif enc == 3:
            s = body.decode('utf-8')
        else:
            s = body.decode('latin-1')
    except Exception:
        s = body.decode('latin-1', 'ignore')
    return s.replace(u'\x00', u' ').strip()


def _synchsafe(b):
    return (_byte(b[0]) << 21) | (_byte(b[1]) << 14) | (_byte(b[2]) << 7) | _byte(b[3])


def read_tags(path):
    """{'title','artist','album'} from ID3v2 (or v1) at the file's ends;
    missing fields are left out. Never raises."""
    out = {}
    try:
        f = open(path, 'rb')
    except Exception:
        return out
    try:
        head = f.read(10)
        if len(head) == 10 and _is(head, 'ID3'):
            ver = _byte(head[3])
            size = _synchsafe(head[6:10])
            data = f.read(min(size, 65536))
            pos = 0
            while pos + 10 <= len(data):
                if ver == 2:
                    fid = data[pos:pos + 3]
                    n = (_byte(data[pos + 3]) << 16) | (_byte(data[pos + 4]) << 8) | _byte(data[pos + 5])
                    pos += 6
                else:
                    fid = data[pos:pos + 4]
                    if ver == 4:
                        n = _synchsafe(data[pos + 4:pos + 8])
                    else:
                        n = ((_byte(data[pos + 4]) << 24) | (_byte(data[pos + 5]) << 16)
                             | (_byte(data[pos + 6]) << 8) | _byte(data[pos + 7]))
                    pos += 10
                if n <= 0 or not _byte(fid[0]):
                    break
                body = data[pos:pos + n]
                pos += n
                if not isinstance(fid, str):
                    fid = fid.decode('latin-1')
                key = {'TIT2': 'title', 'TT2': 'title', 'TPE1': 'artist', 'TP1': 'artist',
                       'TALB': 'album', 'TAL': 'album'}.get(fid)
                if key and key not in out:
                    t = _text(body)
                    if t:
                        out[key] = t
        if not out:
            try:
                f.seek(-128, 2)
                v1 = f.read(128)
            except Exception:
                v1 = ''
            if len(v1) == 128 and _is(v1, 'TAG'):
                for key, a, b in (('title', 3, 33), ('artist', 33, 63), ('album', 63, 93)):
                    t = v1[a:b].decode('latin-1').replace(u'\x00', u' ').strip()
                    if t:
                        out[key] = t
    except Exception:
        pass
    try:
        f.close()
    except Exception:
        pass
    return out


def name_parts(fname):
    """'Artist - Title.mp3' -> (artist, title); no dash -> ('', stem)."""
    stem = fname
    i = stem.rfind('.')
    if i > 0:
        stem = stem[:i]
    stem = stem.replace('_', ' ').strip()
    # leading track number: "03 - Title", "03. Title"
    j = 0
    while j < len(stem) and stem[j].isdigit():
        j += 1
    if 0 < j <= 3 and j < len(stem) and stem[j] in ' .-':
        rest = stem[j:].lstrip(' .-')
        if rest:
            stem = rest
    if ' - ' in stem:
        a, t = stem.split(' - ', 1)
        if a.strip() and t.strip():
            return a.strip(), t.strip()
    return u'', stem


def make_id(path):
    """Stable id for a file path."""
    h = 5381
    for ch in path.lower():
        h = ((h * 33) ^ ord(ch)) & 0xffffffff
    return 'loc:%08x' % h


def is_local(vid):
    return vid is not None and vid[:4] == 'loc:'


def scan(roots, old=None, listdir=os.listdir, isdir=os.path.isdir, stat=os.stat,
         tags=read_tags, tick=None):
    """Walks the folders and returns song items sorted by title. old = a
    previous result: files with the same size and time reuse their tags."""
    known = {}
    for it in old or []:
        known[it.get('path')] = it
    out = []
    seen = {}
    todo = list(roots)
    while todo and len(out) < MAX_FILES:
        d = todo.pop(0)
        if d in seen:
            continue
        seen[d] = 1
        try:
            names = listdir(d)
        except Exception:
            continue
        names.sort()
        if tick:
            tick(len(out))
        for n in names:
            if n[:1] == '.':
                continue
            p = os.path.join(d, n)
            low = n.lower()
            if isdir(p):
                if low not in SKIP_DIRS:
                    todo.append(p)
                continue
            dot = low.rfind('.')
            if dot < 0 or low[dot:] not in EXTS:
                continue
            try:
                st = stat(p)
                sz, mt = int(st[6]), int(st[8])
            except Exception:
                sz, mt = 0, 0
            k = known.get(p)
            if k is not None and k.get('sz') == sz and k.get('mt') == mt:
                out.append(k)
                continue
            tg = tags(p) if low.endswith('.mp3') else {}
            na, nt = name_parts(n)
            title = tg.get('title') or nt
            artist = tg.get('artist') or na
            if not artist:
                parent = d.replace('/', '\\').rstrip('\\').split('\\')[-1]
                if len(parent) > 2 and parent.lower() not in ('music', 'sounds', 'digital', 'songs'):
                    artist = parent
            out.append({'id': make_id(p), 'kind': 'song', 'title': title,
                        'artist': artist or u'Unknown artist', 'album': tg.get('album') or u'',
                        'sub': artist or u'Unknown artist', 'thumb': u'', 'path': p, 'dur': u'', 'sz': sz, 'mt': mt})
    out.sort(key=lambda it: (it['title'].lower(), it['artist'].lower()))
    return out


# ---------------------------------------------------------------- writing
def _sstr(n):
    return ''.join([chr((n >> s) & 127) for s in (21, 14, 7, 0)])


def _s(b):
    """bytes -> str with one char per byte (Python 3); unchanged on Python 2."""
    return b if isinstance(b, str) else b.decode('latin-1')


def to_bytes(s):
    """The str built by id3_header -> bytes to write."""
    return s if bytes is str else s.encode('latin-1')


def _frame(fid, text):
    body = '\x01' + _s((u'\ufeff' + text).encode('utf-16-le'))
    n = len(body)
    return fid + chr((n >> 24) & 255) + chr((n >> 16) & 255) + chr((n >> 8) & 255) + chr(n & 255) \
        + '\x00\x00' + body


def id3_header(title, artist, album=u''):
    """An ID3v2.3 tag (as str/bytes) for title, artist, album."""
    frames = _frame('TIT2', title) + _frame('TPE1', artist)
    if album:
        frames += _frame('TALB', album)
    return 'ID3\x03\x00\x00' + _sstr(len(frames)) + frames


_BAD = u'\\/:*?"<>|\r\n\t'


def safe_name(s):
    out = u''.join([c in _BAD and u' ' or c for c in s]).strip(u' .')
    while u'  ' in out:
        out = out.replace(u'  ', u' ')
    return out[:60]


def song_filename(item):
    """'Artist - Title.aac' (safe for FAT)."""
    t = safe_name(item.get('title') or u'')
    a = safe_name(item.get('artist') or u'')
    if t and a:
        return u'%s - %s.aac' % (a, t)
    return u'%s.aac' % (t or item.get('id') or u'song')
