// aa: see aa.h (from RetroGallery core/aa.cpp)
//
// Each edge adds, to the pixels of every row it crosses, the signed area
// between it and the right end of the row (exact for a straight edge); a
// running sum along the row then gives each pixel's coverage. That is the
// accumulation method of font renderers such as font-rs, here in integers:
// coverage 65536 = a full pixel.
#include <math.h>
#include "aa.h"

namespace yt {

// ------------------------------------------------------------------ helpers
static int s_sinQ[65];
static bool s_sinReady = false;

int aaSin(int k)
{
    if (!s_sinReady)
    {
        for (int i = 0; i <= 64; i++) s_sinQ[i] = (int)floor(sin(i * 3.14159265358979 / 128.0) * 65536.0 + 0.5);
        s_sinReady = true;
    }
    k &= 255;
    if (k <= 64) return s_sinQ[k];
    if (k <= 128) return s_sinQ[128 - k];
    if (k <= 192) return -s_sinQ[k - 128];
    return -s_sinQ[256 - k];
}

aa_u32 aaSqrt(aa_u64 v)
{
    aa_u64 r = 0, bit = (aa_u64)1 << 62;
    while (bit > v) bit >>= 2;
    while (bit)
    {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
        bit >>= 2;
    }
    return (aa_u32)r;
}

static inline int floorDiv256(int v) { return v >= 0 ? v >> 8 : -((-v + 255) >> 8); }

// segments per full turn for a circle of radius r (path units): a power of two
static int circleStep(int r)
{
    int px = r / kAaOne;
    if (px < 3) return 16;      // 16 segments
    if (px < 10) return 8;      // 32
    if (px < 40) return 4;      // 64
    return 2;                   // 128
}

// ------------------------------------------------------------------ path
void AaPath::moveTo(int x, int y)
{
    if (m_open) close(0);
    m_start = m_e.size();
    m_sx = m_px = x;
    m_sy = m_py = y;
    m_open = true;
}

void AaPath::lineTo(int x, int y)
{
    if (!m_open) { moveTo(x, y); return; }
    if (x == m_px && y == m_py) return;
    AaEdge e;
    e.x0 = m_px; e.y0 = m_py; e.x1 = x; e.y1 = y;
    if (!m_e.push(e)) m_ok = false;
    m_px = x;
    m_py = y;
}

void AaPath::close(int wind)
{
    if (!m_open) return;
    lineTo(m_sx, m_sy);
    m_open = false;
    if (!wind) return;
    // signed area (twice); > 0 runs clockwise on screen (y down)
    aa_i64 a = 0;
    for (int i = m_start; i < m_e.size(); i++)
    {
        const AaEdge& e = m_e[i];
        a += (aa_i64)e.x0 * e.y1 - (aa_i64)e.x1 * e.y0;
    }
    if ((wind > 0 && a < 0) || (wind < 0 && a > 0))
        for (int i = m_start; i < m_e.size(); i++)
        {
            AaEdge& e = m_e[i];
            int t = e.x0; e.x0 = e.x1; e.x1 = t;
            t = e.y0; e.y0 = e.y1; e.y1 = t;
        }
}

void AaPath::addRect(int x1, int y1, int x2, int y2, bool hole)
{
    if (x2 <= x1 || y2 <= y1) return;
    moveTo(x1, y1);
    lineTo(x2, y1);
    lineTo(x2, y2);
    lineTo(x1, y2);
    close(hole ? -1 : 1);
}

void AaPath::addArc(int cx, int cy, int r, int fromQuarter, int quarters, bool first)
{
    int step = circleStep(r);
    int k0 = fromQuarter * 64, k1 = (fromQuarter + quarters) * 64;
    for (int k = k0; k <= k1; k += step)
    {
        int x = cx + (int)(((aa_i64)r * aaCos(k) + 32768) >> 16);
        int y = cy + (int)(((aa_i64)r * aaSin(k) + 32768) >> 16);
        if (first && k == k0) moveTo(x, y);
        else lineTo(x, y);
    }
}

void AaPath::addRoundRect(int x1, int y1, int x2, int y2, int r, bool hole)
{
    if (x2 <= x1 || y2 <= y1) return;
    int m = (x2 - x1) < (y2 - y1) ? (x2 - x1) / 2 : (y2 - y1) / 2;
    if (r > m) r = m;
    if (r < kAaOne / 4) { addRect(x1, y1, x2, y2, hole); return; }
    addArc(x1 + r, y1 + r, r, 2, 1, true);      // left -> up
    addArc(x2 - r, y1 + r, r, 3, 1, false);     // up -> right
    addArc(x2 - r, y2 - r, r, 0, 1, false);     // right -> down
    addArc(x1 + r, y2 - r, r, 1, 1, false);     // down -> left
    close(hole ? -1 : 1);
}

void AaPath::addCircle(int cx, int cy, int r, bool hole)
{
    if (r <= 0) return;
    addArc(cx, cy, r, 0, 4, true);
    close(hole ? -1 : 1);
}

void AaPath::addRing(int cx, int cy, int r, int w)
{
    addCircle(cx, cy, r, false);
    if (w < r) addCircle(cx, cy, r - w, true);
}

// One side of a stroke, walked round a cyclic list of points: each segment
// offset to its left by half the width, outer corners rounded, inner
// corners joined through the corner point (stays filled under the non-zero
// rule). A turn back on itself is an outer corner of half a turn, so an
// open line walked there and back gets its round ends from the same code.
void AaPath::strokeLoop(const int* q, int m, int half)
{
    AaVec<double> ang;
    AaVec<int> off;
    if (!ang.resize(m) || !off.resize(2 * m)) { m_ok = false; return; }
    for (int j = 0; j < m; j++)
    {
        int k = (j + 1) % m;
        double dx = q[2 * k] - q[2 * j], dy = q[2 * k + 1] - q[2 * j + 1];
        double len = sqrt(dx * dx + dy * dy);
        ang[j] = atan2(dy, dx);
        off[2 * j] = (int)floor(-dy * half / len + 0.5);
        off[2 * j + 1] = (int)floor(dx * half / len + 0.5);
    }
    const double kTurn = 6.28318530717959;
    moveTo(q[0] + off[0], q[1] + off[1]);
    for (int j = 0; j < m; j++)
    {
        int k = (j + 1) % m;
        int cx = q[2 * k], cy = q[2 * k + 1];
        lineTo(cx + off[2 * j], cy + off[2 * j + 1]);
        double span = ang[j] - ang[k];          // how far the direction turns (decreasing)
        while (span <= 1e-9) span += kTurn;
        while (span > kTurn) span -= kTurn;
        if (span >= kTurn - 1e-6) { }           // straight on
        else if (span > kTurn / 2 + 1e-6)       // turns into the offset side: inner corner
            lineTo(cx, cy);
        else
        {
            // outer corner: arc round the point from this offset to the next
            int steps = (int)(span / kTurn * 256 / circleStep(half)) + 1;
            double a0 = ang[j] + kTurn / 4;
            for (int t = 1; t < steps; t++)
            {
                double a = a0 - span * t / steps;
                lineTo(cx + (int)floor(cos(a) * half + 0.5), cy + (int)floor(sin(a) * half + 0.5));
            }
        }
        lineTo(cx + off[2 * k], cy + off[2 * k + 1]);
    }
    close(0);
}

void AaPath::addStroke(const int* xy, int n, int w, bool closed)
{
    if (n <= 0 || w <= 0) return;
    int half = w / 2;
    if (half < 1) half = 1;
    AaVec<int> p;
    if (!p.reserve(4 * n)) { m_ok = false; return; }
    for (int i = 0; i < n; i++)
    {
        int c = p.size();
        if (c && p[c - 2] == xy[2 * i] && p[c - 1] == xy[2 * i + 1]) continue;
        p.push(xy[2 * i]);
        p.push(xy[2 * i + 1]);
    }
    int m = p.size() / 2;
    if (closed && m > 1 && p[0] == p[2 * m - 2] && p[1] == p[2 * m - 1]) { m--; p.resize(2 * m); }
    if (m == 1) { addCircle(p[0], p[1], half); return; }
    if (closed && m > 2)
    {
        strokeLoop(p.data(), m, half);              // one side ...
        AaVec<int> r;
        if (!r.resize(2 * m)) { m_ok = false; return; }
        for (int i = 0; i < m; i++) { r[2 * i] = p[2 * (m - 1 - i)]; r[2 * i + 1] = p[2 * (m - 1 - i) + 1]; }
        strokeLoop(r.data(), m, half);              // ... and the other: a band with a hole
        return;
    }
    // open: there and back again as one loop
    for (int i = m - 2; i >= 1; i--) { p.push(p[2 * i]); p.push(p[2 * i + 1]); }
    strokeLoop(p.data(), p.size() / 2, half);
}

void AaPath::append(const AaPath& other)
{
    if (m_open) close(0);
    if (!other.m_ok) m_ok = false;
    if (!m_e.reserve(m_e.size() + other.m_e.size())) { m_ok = false; return; }
    for (int i = 0; i < other.m_e.size(); i++) m_e.push(other.m_e[i]);
    m_start = m_e.size();
}

bool AaPath::bounds(int& x1, int& y1, int& x2, int& y2) const
{
    if (!m_e.size()) return false;
    x1 = x2 = m_e[0].x0;
    y1 = y2 = m_e[0].y0;
    for (int i = 0; i < m_e.size(); i++)
    {
        const AaEdge& e = m_e[i];
        if (e.x0 < x1) x1 = e.x0;
        if (e.x0 > x2) x2 = e.x0;
        if (e.x1 < x1) x1 = e.x1;
        if (e.x1 > x2) x2 = e.x1;
        if (e.y0 < y1) y1 = e.y0;
        if (e.y0 > y2) y2 = e.y0;
        if (e.y1 < y1) y1 = e.y1;
        if (e.y1 > y2) y2 = e.y1;
    }
    return true;
}

// ------------------------------------------------------------------ fill
// integral of clamp(t, 0, 1) from 0 to u (u in path units, result in 1/65536 px^2)
static inline aa_i64 coverG(aa_i64 u)
{
    if (u <= 0) return 0;
    if (u < kAaOne) return u * u / 2;
    return u * kAaOne - kAaOne * kAaOne / 2;
}

struct EdgeRef { int top, bot, idx; };
static int cmpTop(const void* a, const void* b)
{
    return ((const EdgeRef*)a)->top - ((const EdgeRef*)b)->top;
}

static inline aa_u32 blendPx(aa_u32 d, aa_u32 s, int a)   // a 0..256
{
    aa_u32 rb = (((s & 0xFF00FF) * a + (d & 0xFF00FF) * (256 - a)) >> 8) & 0xFF00FF;
    aa_u32 g = (((s & 0x00FF00) * a + (d & 0x00FF00) * (256 - a)) >> 8) & 0x00FF00;
    return rb | g;
}

void aaFill(const AaPath& path, AaImage& img, aa_u32 colour, int alpha, const AaClip& clip, int ox, int oy)
{
    if (!img.px || alpha <= 0 || !path.edges()) return;
    if (alpha > 255) alpha = 255;
    int a256 = alpha + (alpha >> 7);
    colour &= 0xFFFFFF;
    int bx1, by1, bx2, by2;
    path.bounds(bx1, by1, bx2, by2);
    // pixel window: clip, image and the shape's box
    int cx1 = clip.x1 > 0 ? clip.x1 : 0, cy1 = clip.y1 > 0 ? clip.y1 : 0;
    int cx2 = clip.x2 < img.w ? clip.x2 : img.w, cy2 = clip.y2 < img.h ? clip.y2 : img.h;
    int sy1 = floorDiv256(by1) + oy, sy2 = floorDiv256(by2 - 1) + 1 + oy;
    int sx1 = floorDiv256(bx1) + ox, sx2 = floorDiv256(bx2 - 1) + 2 + ox;
    if (sy1 > cy1) cy1 = sy1;
    if (sy2 < cy2) cy2 = sy2;
    if (sx1 > cx1) cx1 = sx1;
    if (sx2 < cx2) cx2 = sx2;
    if (cx2 <= cx1 || cy2 <= cy1) return;
    int W = cx2 - cx1;

    AaVec<int> acc;
    AaVec<EdgeRef> order;
    AaVec<int> active;
    if (!acc.resize(W) || !order.reserve(path.edges()) || !active.reserve(path.edges())) return;
    memset(acc.data(), 0, W * sizeof(int));
    // shift the path into the window: column 0 = pixel cx1, row r = pixel r
    int dx = (ox - cx1) * kAaOne, dy = oy * kAaOne;
    for (int i = 0; i < path.edges(); i++)
    {
        const AaEdge& e = path.edge(i);
        if (e.y0 == e.y1) continue;
        EdgeRef r;
        r.top = (e.y0 < e.y1 ? e.y0 : e.y1) + dy;
        r.bot = (e.y0 < e.y1 ? e.y1 : e.y0) + dy;
        r.idx = i;
        order.push(r);
    }
    qsort(order.data(), order.size(), sizeof(EdgeRef), cmpTop);
    int next = 0;

    for (int py = cy1; py < cy2; py++)
    {
        int ry0 = py * kAaOne, ry1 = ry0 + kAaOne;
        while (next < order.size() && order[next].top < ry1)
        {
            if (order[next].bot > ry0) active.push(next);
            next++;
        }
        int lo = W, hi = -1;
        for (int k = 0; k < active.size(); )
        {
            const EdgeRef& r = order[active[k]];
            if (r.bot <= ry0) { active[k] = active[active.size() - 1]; active.resize(active.size() - 1); continue; }
            k++;
            const AaEdge& e = path.edge(r.idx);
            int dir = e.y1 > e.y0 ? 1 : -1;
            int tx = (dir > 0 ? e.x0 : e.x1) + dx, bx = (dir > 0 ? e.x1 : e.x0) + dx;
            int ty = r.top, by = r.bot;
            int ya = ty > ry0 ? ty : ry0, yb = by < ry1 ? by : ry1;
            if (yb <= ya) continue;
            int xa = tx + (int)((aa_i64)(bx - tx) * (ya - ty) / (by - ty));
            int xb = tx + (int)((aa_i64)(bx - tx) * (yb - ty) / (by - ty));
            int xl = xa < xb ? xa : xb, xr = xa < xb ? xb : xa;
            aa_i64 d = (aa_i64)(yb - ya) * dir;      // signed height in path units
            int i0 = floorDiv256(xl), i1 = floorDiv256(xr) + 1;
            if (i0 >= W) continue;              // wholly right of the window
            aa_i64 prev = 0;
            for (int i = i0; i <= i1; i++)
            {
                aa_i64 c;
                aa_i64 edgeX = (aa_i64)(i + 1) * kAaOne;
                if (i == i1) c = d * kAaOne;
                else if (xr - xl < 1)
                {
                    aa_i64 f = edgeX - xl;
                    if (f < 0) f = 0;
                    if (f > kAaOne) f = kAaOne;
                    c = d * f;
                }
                else c = d * (coverG(edgeX - xl) - coverG(edgeX - xr)) / (xr - xl);
                aa_i64 delta = c - prev;
                prev = c;
                if (i >= W) break;
                int idx = i < 0 ? 0 : i;
                acc[idx] += (int)delta;
                if (idx < lo) lo = idx;
                if (idx > hi) hi = idx;
            }
        }
        if (hi < 0) continue;
        aa_u32* row = img.px + py * img.stride + cx1;
        int sum = 0;
        for (int i = lo; i < W; i++)
        {
            if (i <= hi) { sum += acc[i]; acc[i] = 0; }
            else if (sum == 0) break;
            int cov = sum < 0 ? -sum : sum;
            if (cov == 0) continue;
            if (cov > 65536) cov = 65536;
            int a = (int)(((aa_i64)cov * a256) >> 16);
            if (a >= 256) row[i] = colour;
            else if (a > 0) row[i] = blendPx(row[i], colour, a);
        }
    }
}

void aaCoverage(const AaPath& path, int w, int h, aa_u8* out)
{
    AaVec<aa_u32> buf;
    if (!buf.resize(w * h)) return;
    memset(buf.data(), 0, w * h * 4);
    AaImage im;
    im.px = buf.data(); im.w = w; im.h = h; im.stride = w;
    AaClip c = { 0, 0, w, h };
    aaFill(path, im, 0xFFFFFF, 255, c, 0, 0);
    for (int i = 0; i < w * h; i++) out[i] = (aa_u8)(buf[i] & 255);
}

// ------------------------------------------------------------------ artwork
// coverage of the top-left corner square (r x r pixels) of a rounded box
// whose corner circle has radius r: 255 inside, 0 outside, smooth between
static bool cornerTable(int r, AaVec<aa_u8>& out)
{
    if (!out.resize(4 * r * r)) return false;
    AaPath p;
    p.addCircle(r * kAaOne, r * kAaOne, r * kAaOne);
    if (!p.ok()) return false;
    aaCoverage(p, 2 * r, 2 * r, out.data());
    // keep the top-left quarter, row by row, at the front of the buffer
    for (int y = 0; y < r; y++)
        memmove(out.data() + y * r, out.data() + y * 2 * r, r);
    return true;
}

bool aaBlitRound(const AaImage& src, AaImage& dst, int dx, int dy, int r, const AaClip& clip)
{
    if (!src.px || !dst.px) return true;
    int w = src.w, h = src.h;
    int m = (w < h ? w : h) / 2;
    if (r > m) r = m;
    if (r < 0) r = 0;
    AaVec<aa_u8> cov;
    if (r && !cornerTable(r, cov)) return false;
    int x1 = dx, y1 = dy, x2 = dx + w, y2 = dy + h;
    if (clip.x1 > x1) x1 = clip.x1;
    if (clip.y1 > y1) y1 = clip.y1;
    if (clip.x2 < x2) x2 = clip.x2;
    if (clip.y2 < y2) y2 = clip.y2;
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    if (x2 > dst.w) x2 = dst.w;
    if (y2 > dst.h) y2 = dst.h;
    if (x2 <= x1 || y2 <= y1) return true;
    for (int y = y1; y < y2; y++)
    {
        int sy = y - dy;
        const aa_u32* s = src.px + sy * src.stride;
        aa_u32* d = dst.px + y * dst.stride;
        // corner row of the table this source row uses (-1: none)
        int cr = sy < r ? sy : (sy >= h - r ? h - 1 - sy : -1);
        if (cr < 0)
        {
            memcpy(d + x1, s + (x1 - dx), (x2 - x1) * sizeof(aa_u32));
            continue;
        }
        const aa_u8* row = cov.data() + cr * r;
        for (int x = x1; x < x2; x++)
        {
            int sx = x - dx;
            int a = 255;
            if (sx < r) a = row[sx];
            else if (sx >= w - r) a = row[w - 1 - sx];
            if (a >= 255) d[x] = s[sx];
            else if (a > 0)
            {
                int a256 = a + (a >> 7);
                aa_u32 sc = s[sx], dc = d[x];
                aa_u32 rb = (((sc & 0xFF00FF) * a256 + (dc & 0xFF00FF) * (256 - a256)) >> 8) & 0xFF00FF;
                aa_u32 g = (((sc & 0x00FF00) * a256 + (dc & 0x00FF00) * (256 - a256)) >> 8) & 0x00FF00;
                d[x] = rb | g;
            }
        }
    }
    return true;
}

// Area resample along one axis: for output cell i, the source span
// [i*n/m, (i+1)*n/m) in 1/256 steps, each source pixel weighted by how much of
// it falls in the span. Weights are tabled once per axis.
struct AaTap { int first, count; };

static bool areaTaps(int n, int m, AaVec<AaTap>& taps, AaVec<int>& wts)
{
    // n source pixels -> m output pixels (n >= m)
    if (!taps.resize(m)) return false;
    wts.clear();
    for (int i = 0; i < m; i++)
    {
        aa_i64 a = (aa_i64)i * n * 256 / m, b = (aa_i64)(i + 1) * n * 256 / m;   // span, 1/256 px
        int p0 = (int)(a >> 8), p1 = (int)((b + 255) >> 8);
        if (p1 > n) p1 = n;
        if (p1 <= p0) p1 = p0 + 1;
        taps[i].first = p0;
        taps[i].count = p1 - p0;
        int total = (int)(b - a);
        int given = 0;
        for (int p = p0; p < p1; p++)
        {
            aa_i64 lo = (aa_i64)p * 256, hi = lo + 256;
            if (lo < a) lo = a;
            if (hi > b) hi = b;
            int part = hi > lo ? (int)(hi - lo) : 0;
            // weight in 1/256 of the cell; the last one takes the rounding
            int wv = p + 1 < p1 ? (int)((aa_i64)part * 256 / total) : 256 - given;
            given += wv;
            if (!wts.push(wv)) return false;
        }
    }
    return true;
}

static void scaleBilinear(const AaImage& in, int sx, int sy, int sw, int sh, AaImage& out)
{
    aa_i64 stepX = ((aa_i64)sw << 16) / out.w, stepY = ((aa_i64)sh << 16) / out.h;
    for (int oy = 0; oy < out.h; oy++)
    {
        aa_i64 fy = ((aa_i64)sy << 16) + stepY * oy + stepY / 2 - 0x8000;
        if (fy < ((aa_i64)sy << 16)) fy = (aa_i64)sy << 16;
        int y0 = (int)(fy >> 16), wy = (int)(fy & 0xffff) >> 8;
        int y1 = y0 + 1 < sy + sh ? y0 + 1 : y0;
        const aa_u32* r0 = in.px + y0 * in.stride;
        const aa_u32* r1 = in.px + y1 * in.stride;
        aa_u32* o = out.px + oy * out.stride;
        for (int ox = 0; ox < out.w; ox++)
        {
            aa_i64 fx = ((aa_i64)sx << 16) + stepX * ox + stepX / 2 - 0x8000;
            if (fx < ((aa_i64)sx << 16)) fx = (aa_i64)sx << 16;
            int x0 = (int)(fx >> 16), wx = (int)(fx & 0xffff) >> 8;
            int x1 = x0 + 1 < sx + sw ? x0 + 1 : x0;
            aa_u32 a = r0[x0], b = r0[x1], c = r1[x0], d = r1[x1];
            aa_u32 res = 0;
            for (int s8 = 0; s8 <= 16; s8 += 8)
            {
                int ca = (a >> s8) & 255, cb = (b >> s8) & 255, cc = (c >> s8) & 255, cd = (d >> s8) & 255;
                int top = ca * (256 - wx) + cb * wx, bot = cc * (256 - wx) + cd * wx;
                int v = (top * (256 - wy) + bot * wy + 32768) >> 16;
                res |= (aa_u32)v << s8;
            }
            o[ox] = res;
        }
    }
}

void aaScale(const AaImage& src, int sx, int sy, int sw, int sh, AaImage& out)
{
    if (!src.px || !out.px || out.w <= 0 || out.h <= 0) return;
    if (sx < 0) { sw += sx; sx = 0; }
    if (sy < 0) { sh += sy; sy = 0; }
    if (sx + sw > src.w) sw = src.w - sx;
    if (sy + sh > src.h) sh = src.h - sy;
    if (sw <= 0 || sh <= 0) return;
    if (sw < out.w || sh < out.h)
    {
        scaleBilinear(src, sx, sy, sw, sh, out);    // enlarging (rare: tiny pictures)
        return;
    }
    AaVec<AaTap> tx, ty;
    AaVec<int> wx, wy;
    AaVec<aa_u32> acc;          // one output row's sums, 3 channels, 1/256 of a level
    if (!areaTaps(sw, out.w, tx, wx) || !areaTaps(sh, out.h, ty, wy) || !acc.resize(3 * out.w))
    {
        scaleBilinear(src, sx, sy, sw, sh, out);    // short of memory: still smooth enough
        return;
    }
    // first weight of each output column/row in the weight tables
    AaVec<int> ox0, oy0;
    if (!ox0.resize(out.w) || !oy0.resize(out.h)) { scaleBilinear(src, sx, sy, sw, sh, out); return; }
    for (int i = 0, k = 0; i < out.w; i++) { ox0[i] = k; k += tx[i].count; }
    for (int i = 0, k = 0; i < out.h; i++) { oy0[i] = k; k += ty[i].count; }
    for (int oy = 0; oy < out.h; oy++)
    {
        aa_u32* sum = acc.data();
        memset(sum, 0, 3 * out.w * sizeof(aa_u32));
        for (int j = 0; j < ty[oy].count; j++)
        {
            int wv = wy[oy0[oy] + j];               // row weight, 1/256
            if (!wv) continue;
            const aa_u32* row = src.px + (sy + ty[oy].first + j) * src.stride + sx;
            for (int ox = 0; ox < out.w; ox++)
            {
                // horizontal average of this source row under output column ox (0..255 << 8)
                int r = 0, g = 0, b = 0;
                const aa_u32* p = row + tx[ox].first;
                const int* w = wx.data() + ox0[ox];
                for (int k = 0; k < tx[ox].count; k++)
                {
                    aa_u32 c = p[k];
                    int ww = w[k];                   // 1/256
                    r += (int)((c >> 16) & 255) * ww;
                    g += (int)((c >> 8) & 255) * ww;
                    b += (int)(c & 255) * ww;
                }
                // r,g,b in 1/256 of a level; times the row weight in 1/256 -> 1/65536
                int wr = wv;
                sum[3 * ox] += (aa_u32)r * wr >> 8;
                sum[3 * ox + 1] += (aa_u32)g * wr >> 8;
                sum[3 * ox + 2] += (aa_u32)b * wr >> 8;
            }
        }
        aa_u32* o = out.px + oy * out.stride;
        for (int ox = 0; ox < out.w; ox++)
        {
            int r = (int)((sum[3 * ox] + 128) >> 8), g = (int)((sum[3 * ox + 1] + 128) >> 8), b = (int)((sum[3 * ox + 2] + 128) >> 8);
            if (r > 255) r = 255;
            if (g > 255) g = 255;
            if (b > 255) b = 255;
            o[ox] = ((aa_u32)r << 16) | ((aa_u32)g << 8) | (aa_u32)b;
        }
    }
}

} // namespace yt
