# adts: turns a fragmented MP4 audio stream (the AAC 'itag 140' files:
# ftyp, moov, sidx, then moof+mdat pairs) into a plain ADTS .aac stream,
# which the phone's audio player plays from the first frame and which can be
# played while the rest is still downloading. Streaming: feed() takes the
# bytes as they arrive and returns the ADTS bytes that are complete so far.
# Python 2.5 compatible (no b'' literals), also Python 2.7 / 3.
import struct

try:
    _PY3 = str is not bytes
except NameError:          # Python 2.5 has no 'bytes'
    _PY3 = False


def B(s):
    if _PY3:
        return s.encode('latin-1')
    return s


EMPTY = B('')
SAMPLE_RATES = (96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050,
                16000, 12000, 11025, 8000, 7350)


class AdtsError(Exception):
    pass


def _descr(data, pos):
    """MPEG-4 descriptor at pos -> (tag, payload start, payload end)."""
    tag = struct.unpack('>B', data[pos:pos + 1])[0]
    pos += 1
    n = 0
    for i in range(4):
        b = struct.unpack('>B', data[pos:pos + 1])[0]
        pos += 1
        n = (n << 7) | (b & 0x7F)
        if not (b & 0x80):
            break
    return tag, pos, pos + n


def parse_asc(esds):
    """esds box payload (after version/flags) -> (object type, sample rate
    index, channels)."""
    tag, s, e = _descr(esds, 0)
    if tag != 3:
        raise AdtsError('no ES descriptor')
    flags = struct.unpack('>B', esds[s + 2:s + 3])[0]
    p = s + 3
    if flags & 0x80:
        p += 2
    if flags & 0x40:
        ln = struct.unpack('>B', esds[p:p + 1])[0]
        p += 1 + ln
    if flags & 0x20:
        p += 2
    tag, s, e = _descr(esds, p)
    if tag != 4:
        raise AdtsError('no decoder config')
    tag, s, e = _descr(esds, s + 13)
    if tag != 5 or e - s < 2:
        raise AdtsError('no AudioSpecificConfig')
    v = struct.unpack('>H', esds[s:s + 2])[0]
    ot = v >> 11
    sfi = (v >> 7) & 15
    ch = (v >> 3) & 15
    if ot == 31 or sfi == 15:
        raise AdtsError('unsupported audio config')
    return ot, sfi, ch


def adts_header(ot, sfi, ch, payload_len):
    n = payload_len + 7
    return struct.pack('>7B', 0xFF, 0xF1,
                       (((ot - 1) & 3) << 6) | (sfi << 2) | ((ch >> 2) & 1),
                       ((ch & 3) << 6) | ((n >> 11) & 3),
                       (n >> 3) & 0xFF,
                       ((n & 7) << 5) | 0x1F,
                       0xFC)


def _boxes(data, start, end):
    """[(type, payload start, end)] of the boxes in data[start:end]."""
    out = []
    p = start
    while p + 8 <= end:
        size, typ = struct.unpack('>I4s', data[p:p + 8])
        hdr = 8
        if size == 1:
            size = struct.unpack('>Q', data[p + 8:p + 16])[0]
            hdr = 16
        elif size == 0:
            size = end - p
        if size < hdr or p + size > end:
            break
        out.append((typ, p + hdr, p + size))
        p += size
    return out


def _find(data, start, end, path):
    """Payload range of the box at path (a list of 4-char types)."""
    for typ, s, e in _boxes(data, start, end):
        if typ == B(path[0]):
            if len(path) == 1:
                return s, e
            return _find(data, s, e, path[1:])
    return None


class Converter(object):
    """feed(bytes) -> ADTS bytes. Attributes after the header is seen:
    rate (Hz), channels; samples = AAC frames written so far."""

    def __init__(self):
        self.buf = EMPTY
        self.cfg = None          # (ot, sfi, ch)
        self.rate = 0
        self.channels = 0
        self.trex_size = 0
        self.trex_dur = 1024
        self.sizes = []          # sample sizes of the current fragment
        self.skip = 0            # bytes to skip at the start of mdat payload
        self.mdat_left = 0       # payload bytes of the current mdat still to come
        self.samples = 0
        self.ticks = 0           # in media timescale units
        self.timescale = 0
        self.in_bytes = 0
        self.out_bytes = 0

    def seconds(self):
        if self.timescale:
            return self.ticks / float(self.timescale)
        if self.rate:
            return self.samples * 1024 / float(self.rate)
        return 0.0

    def feed(self, data):
        self.in_bytes += len(data)
        if data:
            self.buf = self.buf + data
        out = []
        while 1:
            if self.mdat_left > 0:
                if not self._mdat(out):
                    break
                continue
            if len(self.buf) < 8:
                break
            size, typ = struct.unpack('>I4s', self.buf[:8])
            hdr = 8
            if size == 1:
                if len(self.buf) < 16:
                    break
                size = struct.unpack('>Q', self.buf[8:16])[0]
                hdr = 16
            if size != 0 and size < hdr:
                raise AdtsError('bad box size')
            if typ == B('mdat'):
                self.buf = self.buf[hdr:]
                if size == 0:
                    self.mdat_left = 1 << 62
                else:
                    self.mdat_left = size - hdr
                continue
            if size == 0 or len(self.buf) < size:
                break
            box = self.buf[:size]
            self.buf = self.buf[size:]
            if typ == B('moov'):
                self._moov(box, hdr)
            elif typ == B('moof'):
                self._moof(box, hdr)
        res = EMPTY.join(out)
        self.out_bytes += len(res)
        return res

    def _moov(self, box, hdr):
        n = len(box)
        r = _find(box, hdr, n, ['trak', 'mdia', 'mdhd'])
        if r:
            ver = struct.unpack('>B', box[r[0]:r[0] + 1])[0]
            if ver == 1:
                self.timescale = struct.unpack('>I', box[r[0] + 20:r[0] + 24])[0]
            else:
                self.timescale = struct.unpack('>I', box[r[0] + 12:r[0] + 16])[0]
        i = box.find(B('esds'))
        if i < 4:
            raise AdtsError('no esds box (not AAC?)')
        size = struct.unpack('>I', box[i - 4:i])[0]
        self.cfg = parse_asc(box[i + 8:i - 4 + size])
        ot, sfi, ch = self.cfg
        if ot not in (1, 2, 3, 4):
            # HE-AAC (5/29) signalled explicitly needs the base type in ADTS
            if ot in (5, 29):
                ot = 2
                self.cfg = (ot, sfi, ch)
            else:
                raise AdtsError('audio object type %d not supported' % ot)
        self.rate = SAMPLE_RATES[sfi]
        self.channels = ch
        t = box.find(B('trex'))
        if t > 0:
            v = struct.unpack('>IIIIII', box[t + 4:t + 28])
            self.trex_dur = v[3]
            self.trex_size = v[4]

    def _moof(self, box, hdr):
        n = len(box)
        traf = _find(box, hdr, n, ['traf'])
        if not traf:
            return
        def_size = self.trex_size
        def_dur = self.trex_dur
        sizes = []
        data_off = None
        for typ, s, e in _boxes(box, traf[0], traf[1]):
            if typ == B('tfhd'):
                fl = struct.unpack('>I', box[s:s + 4])[0] & 0xFFFFFF
                p = s + 8
                if fl & 0x1:
                    p += 8
                if fl & 0x2:
                    p += 4
                if fl & 0x8:
                    def_dur = struct.unpack('>I', box[p:p + 4])[0]
                    p += 4
                if fl & 0x10:
                    def_size = struct.unpack('>I', box[p:p + 4])[0]
                    p += 4
            elif typ == B('trun'):
                fl = struct.unpack('>I', box[s:s + 4])[0] & 0xFFFFFF
                count = struct.unpack('>I', box[s + 4:s + 8])[0]
                p = s + 8
                if fl & 0x1:
                    data_off = struct.unpack('>i', box[p:p + 4])[0]
                    p += 4
                if fl & 0x4:
                    p += 4
                step = 0
                for bit in (0x100, 0x200, 0x400, 0x800):
                    if fl & bit:
                        step += 4
                for k in range(count):
                    q = p
                    dur = def_dur
                    size = def_size
                    if fl & 0x100:
                        dur = struct.unpack('>I', box[q:q + 4])[0]
                        q += 4
                    if fl & 0x200:
                        size = struct.unpack('>I', box[q:q + 4])[0]
                    sizes.append((size, dur))
                    p += step
        self.sizes = sizes
        # data offset is from the start of the moof; the mdat payload starts
        # right after this moof and the 8-byte mdat header
        self.skip = 0
        if data_off is not None and data_off > n + 8:
            self.skip = data_off - n - 8

    def _mdat(self, out):
        """Emits whole samples from the mdat payload. 0 = need more data."""
        if self.skip:
            k = min(self.skip, len(self.buf))
            self.buf = self.buf[k:]
            self.skip -= k
            self.mdat_left -= k
            if self.skip:
                return 0
        if self.cfg is None:
            raise AdtsError('audio data before the header')
        ot, sfi, ch = self.cfg
        progressed = 0
        i = 0
        pos = 0
        buf = self.buf
        while i < len(self.sizes):
            size, dur = self.sizes[i]
            if pos + size > len(buf):
                break
            out.append(adts_header(ot, sfi, ch, size))
            out.append(buf[pos:pos + size])
            pos += size
            i += 1
            self.samples += 1
            self.ticks += dur
            progressed = 1
        if pos:
            self.buf = buf[pos:]
            self.mdat_left -= pos
        self.sizes = self.sizes[i:]
        if not self.sizes:
            # anything else in this mdat is not ours: drop it
            k = min(self.mdat_left, len(self.buf))
            self.buf = self.buf[k:]
            self.mdat_left -= k
            if self.mdat_left > 0:
                return 0
            return 1
        return progressed and 1 or 0


# ---------------------------------------------------------------- HLS audio
# The HLS audio renditions are 'packed audio': each segment is an ID3 tag
# (the segment's timestamp) followed by plain ADTS frames.

_ID3 = B('ID3')


def _u8(data, i):
    return struct.unpack('>B', data[i:i + 1])[0]


def strip_id3(data):
    """A packed-audio segment without its leading ID3 tags."""
    while len(data) >= 10 and data[:3] == _ID3:
        n = ((_u8(data, 6) & 0x7f) << 21 | (_u8(data, 7) & 0x7f) << 14 |
             (_u8(data, 8) & 0x7f) << 7 | (_u8(data, 9) & 0x7f))
        if _u8(data, 5) & 0x10:
            n += 10              # footer
        data = data[10 + n:]
    return data


def count_frames(data):
    """-> (frames, sample rate) of a run of ADTS frames. Raises AdtsError
    when data is not ADTS."""
    pos = 0
    frames = 0
    rate = 0
    n = len(data)
    while pos + 7 <= n:
        b0, b1, b2, b3, b4, b5 = struct.unpack('>6B', data[pos:pos + 6])
        if b0 != 0xFF or (b1 & 0xF6) != 0xF0:
            raise AdtsError('not an ADTS frame at %d' % pos)
        if not rate:
            sfi = (b2 >> 2) & 0x0F
            if sfi >= len(SAMPLE_RATES):
                raise AdtsError('bad sample rate')
            rate = SAMPLE_RATES[sfi]
        flen = ((b3 & 0x03) << 11) | (b4 << 3) | (b5 >> 5)
        if flen < 7:
            raise AdtsError('bad frame length')
        frames += (_u8(data, pos + 6) & 0x03) + 1
        pos += flen
    return frames, rate
