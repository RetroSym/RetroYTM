# translit: the 808's fonts draw Devanagari (Hindi) but have no glyphs for
# Telugu, Tamil, Kannada, Malayalam, Bengali, Gujarati, Gurmukhi or Oriya,
# which show as empty boxes. This turns those scripts into Latin letters
# so titles and lyrics stay readable. Python 2.5 compatible.
import re

try:
    unichr
except NameError:          # Python 3
    unichr = chr

# Unicode lays these scripts out in the same order (ISCII), so one table
# indexed by the offset inside the block serves all of them.
BLOCKS = (0x0980, 0x0A00, 0x0A80, 0x0B00, 0x0B80, 0x0C00, 0x0C80, 0x0D00)
NEEDS = re.compile(u'[\u0980-\u0DFF]')

_IND = {0x05: u'a', 0x06: u'aa', 0x07: u'i', 0x08: u'ee', 0x09: u'u', 0x0A: u'oo',
        0x0B: u'ru', 0x0C: u'lu', 0x0E: u'e', 0x0F: u'ee', 0x10: u'ai',
        0x12: u'o', 0x13: u'oo', 0x14: u'au'}
_CON = {0x15: u'k', 0x16: u'kh', 0x17: u'g', 0x18: u'gh', 0x19: u'n',
        0x1A: u'ch', 0x1B: u'chh', 0x1C: u'j', 0x1D: u'jh', 0x1E: u'n',
        0x1F: u't', 0x20: u'th', 0x21: u'd', 0x22: u'dh', 0x23: u'n',
        0x24: u't', 0x25: u'th', 0x26: u'd', 0x27: u'dh', 0x28: u'n', 0x29: u'n',
        0x2A: u'p', 0x2B: u'ph', 0x2C: u'b', 0x2D: u'bh', 0x2E: u'm',
        0x2F: u'y', 0x30: u'r', 0x31: u'r', 0x32: u'l', 0x33: u'l', 0x34: u'zh',
        0x35: u'v', 0x36: u'sh', 0x37: u'sh', 0x38: u's', 0x39: u'h'}
_SIGN = {0x3E: u'aa', 0x3F: u'i', 0x40: u'ee', 0x41: u'u', 0x42: u'oo', 0x43: u'ru',
         0x44: u'ruu', 0x46: u'e', 0x47: u'ee', 0x48: u'ai', 0x4A: u'o', 0x4B: u'oo',
         0x4C: u'au', 0x57: u'au'}
_MISC = {0x01: u'n', 0x02: u'm', 0x03: u'h'}

_cache = {}


def _block(o):
    for b in BLOCKS:
        if b <= o < b + 0x80:
            return b
    return None


def romanize(s):
    """Latin spelling of the Indic text in s that the phone cannot draw;
    everything else (Latin, Hindi, digits, punctuation) is left alone."""
    if not s or NEEDS.search(s) is None:
        return s
    r = _cache.get(s)
    if r is not None:
        return r
    out = []
    pending = 0                 # a consonant was written, its 'a' may follow
    for ch in s:
        o = ord(ch)
        b = _block(o)
        if b is None:
            if pending:
                out.append(u'a')
                pending = 0
            out.append(ch)
            continue
        k = o - b
        if k in _CON:
            if pending:
                out.append(u'a')
            out.append(_CON[k])
            pending = 1
        elif k in _SIGN:
            out.append(_SIGN[k])
            pending = 0
        elif k == 0x4D:          # virama: no vowel after this consonant
            pending = 0
        elif k in _IND:
            if pending:
                out.append(u'a')
                pending = 0
            out.append(_IND[k])
        elif k in _MISC:
            if pending:
                out.append(u'a')
                pending = 0
            out.append(_MISC[k])
        elif 0x66 <= k <= 0x6F:
            if pending:
                out.append(u'a')
                pending = 0
            out.append(unichr(48 + k - 0x66))
        else:
            pass                 # nukta, tone and length marks, rare letters
    if pending:
        out.append(u'a')
    r = u''.join(out)
    if len(_cache) > 800:
        _cache.clear()
    _cache[s] = r
    return r
