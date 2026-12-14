// tests for core/aa (from RetroGallery, plus rounded artwork and smooth scaling): anti-aliased coverage against a 16x16 supersampled
// reference, holes, overlaps, clipping, offsets and blending.
#include "check.h"
#include "../core/aa.h"
#include <stdlib.h>
using namespace yt;
typedef aa_u8 u8;
typedef aa_u32 u32;
typedef aa_u64 u64;
typedef AaImage Image;
#define CHECK_INT(a, b) do { g_n++; long long _a = (long long)(a), _b = (long long)(b); if (_a != _b) { g_fail++; \
    printf("FAIL %s:%d: %s == %s (got %lld, want %lld)\n", __FILE__, __LINE__, #a, #b, _a, _b); } } while (0)

// winding number of point (x, y) (path units) around the path
static int winding(const AaPath& p, double x, double y)
{
    int w = 0;
    for (int i = 0; i < p.edges(); i++)
    {
        const AaEdge& e = p.edge(i);
        double y0 = e.y0, y1 = e.y1;
        if ((y0 <= y && y1 > y) || (y1 <= y && y0 > y))
        {
            double t = (y - y0) / (y1 - y0);
            double xi = e.x0 + t * (e.x1 - e.x0);
            if (xi > x) w += y1 > y0 ? 1 : -1;
        }
    }
    return w;
}

// reference coverage by 16x16 samples (non-zero rule)
static void reference(const AaPath& p, int w, int h, u8* out)
{
    for (int py = 0; py < h; py++)
        for (int px = 0; px < w; px++)
        {
            int in = 0;
            for (int sy = 0; sy < 16; sy++)
                for (int sx = 0; sx < 16; sx++)
                    if (winding(p, (px + (sx + 0.5) / 16.0) * 256.0, (py + (sy + 0.5) / 16.0) * 256.0)) in++;
            out[py * w + px] = (u8)(in * 255 / 256);
        }
}

static int maxDiff(const AaPath& p, int w, int h)
{
    u8* a = (u8*)malloc(w * h);
    u8* b = (u8*)malloc(w * h);
    aaCoverage(p, w, h, a);
    reference(p, w, h, b);
    int m = 0;
    for (int i = 0; i < w * h; i++) { int d = a[i] - b[i]; if (d < 0) d = -d; if (d > m) m = d; }
    free(a);
    free(b);
    return m;
}

static long sum(const AaPath& p, int w, int h)
{
    u8* a = (u8*)malloc(w * h);
    aaCoverage(p, w, h, a);
    long s = 0;
    for (int i = 0; i < w * h; i++) s += a[i];
    free(a);
    return s;
}

static int at(const AaPath& p, int w, int h, int x, int y)
{
    u8* a = (u8*)malloc(w * h);
    aaCoverage(p, w, h, a);
    int v = a[y * w + x];
    free(a);
    return v;
}

// reference for a stroke: samples within half the width of any segment
static int strokeDiff(const AaPath& p, int w, int h, const int* xy, int n, int width, bool closed)
{
    u8* a = (u8*)malloc(w * h);
    aaCoverage(p, w, h, a);
    int m = 0, segs = closed ? n : n - 1;
    double r = width / 2.0;
    for (int py = 0; py < h; py++)
        for (int px = 0; px < w; px++)
        {
            int in = 0;
            for (int sy = 0; sy < 16; sy++)
                for (int sx = 0; sx < 16; sx++)
                {
                    double x = (px + (sx + 0.5) / 16.0) * 256.0, y = (py + (sy + 0.5) / 16.0) * 256.0;
                    bool hit = false;
                    for (int s = 0; s < segs && !hit; s++)
                    {
                        double ax = xy[2 * s], ay = xy[2 * s + 1];
                        double bx = xy[2 * ((s + 1) % n)], by = xy[2 * ((s + 1) % n) + 1];
                        double dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
                        double t = l2 > 0 ? ((x - ax) * dx + (y - ay) * dy) / l2 : 0;
                        if (t < 0) t = 0;
                        if (t > 1) t = 1;
                        double ex = ax + t * dx - x, ey = ay + t * dy - y;
                        if (ex * ex + ey * ey <= r * r) hit = true;
                    }
                    if (hit) in++;
                }
            int d = a[py * w + px] - in * 255 / 256;
            if (d < 0) d = -d;
            if (d > m) m = d;
        }
    free(a);
    return m;
}

int main()
{
    // helpers
    CHECK_INT(aaSqrt(0), 0);
    CHECK_INT(aaSqrt(1), 1);
    CHECK_INT(aaSqrt(15), 3);
    CHECK_INT(aaSqrt(16), 4);
    CHECK_INT(aaSqrt(1000000), 1000);
    CHECK_INT(aaSqrt((u64)65536 * 65536 * 4), 131072);
    CHECK_INT(aaSin(0), 0);
    CHECK_INT(aaSin(64), 65536);
    CHECK_INT(aaSin(128), 0);
    CHECK_INT(aaSin(192), -65536);
    CHECK_INT(aaCos(0), 65536);
    CHECK_INT(aaSin(256 + 64), 65536);
    CHECK(aaSin(32) > 46340 && aaSin(32) < 46342);

    // whole-pixel rectangle: exact
    {
        AaPath p;
        p.addRect(2 * 256, 3 * 256, 7 * 256, 6 * 256);
        u8 a[100];
        aaCoverage(p, 10, 10, a);
        bool ok = true;
        for (int y = 0; y < 10; y++)
            for (int x = 0; x < 10; x++)
            {
                int want = (x >= 2 && x < 7 && y >= 3 && y < 6) ? 255 : 0;
                if (a[y * 10 + x] != want) ok = false;
            }
        CHECK(ok);
    }
    // half-pixel rectangle edges: half covered, corner a quarter
    {
        AaPath p;
        p.addRect(2 * 256 + 128, 2 * 256 + 128, 6 * 256 + 128, 5 * 256 + 128);
        CHECK(abs(at(p, 10, 10, 2, 3) - 128) <= 1);
        CHECK(abs(at(p, 10, 10, 6, 3) - 128) <= 1);
        CHECK(abs(at(p, 10, 10, 4, 2) - 128) <= 1);
        CHECK(abs(at(p, 10, 10, 2, 2) - 64) <= 1);
        CHECK_INT(at(p, 10, 10, 4, 3), 255);
        CHECK_INT(at(p, 10, 10, 7, 3), 0);
    }
    // triangle and thin sliver
    {
        AaPath p;
        p.moveTo(300, 200); p.lineTo(4000, 1500); p.lineTo(1200, 5000); p.close();
        CHECK(maxDiff(p, 20, 22) <= 20);
        AaPath q;
        q.moveTo(100, 100); q.lineTo(5000, 300); q.lineTo(5000, 400); q.close();
        CHECK(maxDiff(q, 22, 4) <= 20);
        AaPath v;   // nearly vertical edges
        v.moveTo(1000, 0); v.lineTo(1001, 3000); v.lineTo(1500, 3000); v.lineTo(1501, 0); v.close();
        CHECK(maxDiff(v, 8, 13) <= 20);
    }
    // drawn the other way round: same coverage
    {
        AaPath a, b;
        a.moveTo(300, 200); a.lineTo(4000, 1500); a.lineTo(1200, 5000); a.close(0);
        b.moveTo(300, 200); b.lineTo(1200, 5000); b.lineTo(4000, 1500); b.close(0);
        CHECK_INT(sum(a, 20, 22), sum(b, 20, 22));
    }
    // circle: matches the reference, area close to pi r^2
    {
        AaPath p;
        int r = (int)(10.3 * 256);
        p.addCircle((int)(20.4 * 256), (int)(20.7 * 256), r);
        CHECK(maxDiff(p, 42, 42) <= 22);
        double area = sum(p, 42, 42) / 255.0, want = 3.14159265 * 10.3 * 10.3;
        CHECK(area > want * 0.985 && area < want * 1.01);
        CHECK_INT(at(p, 42, 42, 20, 20), 255);
        CHECK_INT(at(p, 42, 42, 2, 2), 0);
    }
    // tiny dot still shows
    {
        AaPath p;
        p.addCircle(5 * 256 + 128, 5 * 256 + 128, 192);
        CHECK(at(p, 10, 10, 5, 5) > 150);
    }
    // ring: hollow middle, solid band
    {
        AaPath p;
        p.addRing(15 * 256, 15 * 256, 12 * 256, 3 * 256);
        CHECK_INT(at(p, 30, 30, 15, 15), 0);
        CHECK_INT(at(p, 30, 30, 15, 4), 255);
        CHECK_INT(at(p, 30, 30, 25, 15), 255);
        CHECK(maxDiff(p, 30, 30) <= 22);
    }
    // overlaps of the same direction clamp to full, never wrap
    {
        AaPath p;
        p.addRect(256, 256, 6 * 256, 6 * 256);
        p.addRect(3 * 256, 3 * 256, 9 * 256, 9 * 256);
        p.addRect(4 * 256, 4 * 256, 5 * 256, 5 * 256);
        CHECK_INT(at(p, 10, 10, 4, 4), 255);
        CHECK_INT(at(p, 10, 10, 2, 2), 255);
        CHECK_INT(at(p, 10, 10, 8, 8), 255);
        CHECK_INT(at(p, 10, 10, 8, 2), 0);
    }
    // round rectangle: square corners cut, area right
    {
        AaPath p;
        p.addRoundRect(2 * 256, 2 * 256, 32 * 256, 22 * 256, 6 * 256);
        CHECK_INT(at(p, 40, 30, 2, 2), 0);
        CHECK_INT(at(p, 40, 30, 17, 2), 255);
        CHECK_INT(at(p, 40, 30, 2, 12), 255);
        double area = sum(p, 40, 30) / 255.0, want = 30.0 * 20 - (4 - 3.14159265) * 36;
        CHECK(area > want * 0.99 && area < want * 1.01);
        CHECK(maxDiff(p, 40, 30) <= 22);
        AaPath q;    // radius larger than fits: becomes a pill
        q.addRoundRect(0, 0, 20 * 256, 8 * 256, 50 * 256);
        CHECK_INT(at(q, 20, 8, 10, 4), 255);
        CHECK_INT(at(q, 20, 8, 0, 0), 0);
    }
    // stroke: a 2 px line covers its row, round ends, closed outline
    {
        AaPath p;
        int pts[] = { 3 * 256, 5 * 256, 20 * 256, 5 * 256 };
        p.addStroke(pts, 2, 2 * 256);
        CHECK_INT(at(p, 24, 10, 10, 4), 255);
        CHECK_INT(at(p, 24, 10, 10, 5), 255);
        CHECK_INT(at(p, 24, 10, 10, 7), 0);
        CHECK(at(p, 24, 10, 2, 4) > 30);    // round cap reaches past the end
        AaPath z;  // zig-zag: sharp corners both ways, round ends
        int zz[] = { 512, 512, 2560, 4000, 4600, 512, 6600, 4000 };
        z.addStroke(zz, 4, 400);
        CHECK(strokeDiff(z, 28, 18, zz, 4, 400, false) <= 22);
        AaPath zt;  // the same, thick
        zt.addStroke(zz, 4, 1100);
        CHECK(strokeDiff(zt, 30, 20, zz, 4, 1100, false) <= 22);
        AaPath st;  // straight on through a middle point
        int sl[] = { 600, 1500, 3000, 1500, 6000, 1500 };
        st.addStroke(sl, 3, 600);
        CHECK(strokeDiff(st, 28, 12, sl, 3, 600, false) <= 22);
        AaPath ck;  // the check mark icon at 22 px, 2 px wide, odd position
        int cm[] = { 1000 + 77, 2816 + 33, 2280 + 77, 4224 + 33, 4736 + 77, 1408 + 33 };
        ck.addStroke(cm, 3, 512);
        CHECK(strokeDiff(ck, 22, 22, cm, 3, 512, false) <= 22);
        AaPath tri;  // closed triangle outline
        int tr[] = { 1000, 1000, 5000, 1500, 2500, 5000 };
        tri.addStroke(tr, 3, 500, true);
        // (a pixel at a sharp inner corner can come out up to ~10% too strong)
        CHECK(strokeDiff(tri, 24, 24, tr, 3, 500, true) <= 30);
        AaPath sq;
        int box[] = { 1024, 1024, 5120, 1024, 5120, 5120, 1024, 5120 };
        sq.addStroke(box, 4, 512, true);
        CHECK_INT(at(sq, 24, 24, 12, 3), 255);
        CHECK_INT(at(sq, 24, 24, 3, 12), 255);
        CHECK_INT(at(sq, 24, 24, 12, 12), 0);
    }
    // blending, clipping and offset into an image
    {
        u32 px[16 * 16];
        for (int i = 0; i < 256; i++) px[i] = 0x123456;
        Image im = { px, 16, 16, 16 };
        AaPath p;
        p.addRect(0, 0, 16 * 256, 16 * 256);
        AaClip c = { 4, 4, 8, 8 };
        aaFill(p, im, 0xFFFFFF, 255, c, 0, 0);
        CHECK_INT(px[5 * 16 + 5], 0xFFFFFF);
        CHECK_INT(px[3 * 16 + 5], 0x123456);
        CHECK_INT(px[5 * 16 + 8], 0x123456);
        CHECK_INT(px[8 * 16 + 5], 0x123456);
        // half opacity over black
        for (int i = 0; i < 256; i++) px[i] = 0;
        AaClip all = { 0, 0, 16, 16 };
        aaFill(p, im, 0xFF8000, 128, all, 0, 0);
        CHECK(abs((int)((px[0] >> 16) & 255) - 128) <= 1);
        CHECK(abs((int)((px[0] >> 8) & 255) - 64) <= 1);
        CHECK_INT(px[0] & 255, 0);
        // offset: a 2x2 square at (1,1) drawn with offset (5,6)
        for (int i = 0; i < 256; i++) px[i] = 0;
        AaPath s;
        s.addRect(256, 256, 3 * 256, 3 * 256);
        aaFill(s, im, 0x0000FF, 255, all, 5, 6);
        CHECK_INT(px[7 * 16 + 6], 0xFF);
        CHECK_INT(px[8 * 16 + 7], 0xFF);
        CHECK_INT(px[6 * 16 + 6], 0);
        CHECK_INT(px[7 * 16 + 8], 0);
        // shapes hanging off every side: no stray writes (ASan), inside correct
        for (int i = 0; i < 256; i++) px[i] = 0;
        AaPath big;
        big.addCircle(8 * 256, 8 * 256, 14 * 256);
        aaFill(big, im, 0xFFFFFF, 255, all, 0, 0);
        bool full = true;
        for (int i = 0; i < 256; i++) if (px[i] != 0xFFFFFF) full = false;
        CHECK(full);
        AaPath left;
        left.addCircle(-3 * 256, 8 * 256, 6 * 256);
        for (int i = 0; i < 256; i++) px[i] = 0;
        aaFill(left, im, 0xFFFFFF, 255, all, 0, 0);
        CHECK_INT(px[8 * 16 + 0], 0xFFFFFF);
        CHECK_INT(px[8 * 16 + 4], 0);
        AaPath far;
        far.addRect(-90000, -90000, -80000, -80000);
        far.addRect(90000, 90000, 99000, 99000);
        for (int i = 0; i < 256; i++) px[i] = 0;
        aaFill(far, im, 0xFFFFFF, 255, all, 0, 0);
        bool none = true;
        for (int i = 0; i < 256; i++) if (px[i]) none = false;
        CHECK(none);
        // the right part of a shape cut off by the clip still fills to the clip edge
        AaPath wide;
        wide.addRect(2 * 256, 2 * 256, 40 * 256, 4 * 256);
        for (int i = 0; i < 256; i++) px[i] = 0;
        AaClip half = { 0, 0, 10, 16 };
        aaFill(wide, im, 0xFFFFFF, 255, half, 0, 0);
        CHECK_INT(px[3 * 16 + 9], 0xFFFFFF);
        CHECK_INT(px[3 * 16 + 10], 0);
    }
    // rounded artwork: corners blend into the background, middle copied exactly
    {
        u32 src[20 * 20], dst[30 * 30];
        for (int i = 0; i < 400; i++) src[i] = 0xFF0000;
        for (int i = 0; i < 900; i++) dst[i] = 0x0000FF;
        Image s = { src, 20, 20, 20 }, d = { dst, 30, 30, 30 };
        AaClip all = { 0, 0, 30, 30 };
        CHECK(aaBlitRound(s, d, 5, 6, 6, all));
        CHECK_INT(dst[6 * 30 + 5], 0x0000FF);             // the very corner stays background
        CHECK_INT(dst[16 * 30 + 15], 0xFF0000);           // middle copied
        CHECK_INT(dst[6 * 30 + 15], 0xFF0000);            // top edge between the corners
        CHECK_INT(dst[5 * 30 + 15], 0x0000FF);            // nothing above the picture
        CHECK_INT(dst[25 * 30 + 24], 0x0000FF);           // bottom-right corner
        CHECK_INT(dst[25 * 30 + 15], 0xFF0000);
        // a corner's curve has blended pixels (neither colour): smooth, not stepped
        int mixed = 0;
        for (int y = 6; y < 12; y++)
            for (int x = 5; x < 11; x++)
            {
                u32 c = dst[y * 30 + x];
                if (c != 0xFF0000 && c != 0x0000FF) mixed++;
            }
        CHECK(mixed >= 4);
        // the four corners are mirror images
        CHECK_INT(dst[7 * 30 + 6], dst[7 * 30 + 23]);
        CHECK_INT(dst[7 * 30 + 6], dst[24 * 30 + 6]);
        CHECK_INT(dst[7 * 30 + 6], dst[24 * 30 + 23]);
        // clipped and hanging off the image: no stray writes, inside right
        for (int i = 0; i < 900; i++) dst[i] = 0;
        AaClip part = { 0, 0, 12, 30 };
        CHECK(aaBlitRound(s, d, -4, 20, 4, part));
        CHECK_INT(dst[25 * 30 + 5], 0xFF0000);
        CHECK_INT(dst[25 * 30 + 12], 0);
        CHECK_INT(dst[19 * 30 + 5], 0);
        // radius 0: a plain copy
        for (int i = 0; i < 900; i++) dst[i] = 0;
        CHECK(aaBlitRound(s, d, 0, 0, 0, all));
        CHECK_INT(dst[0], 0xFF0000);
        CHECK_INT(dst[19 * 30 + 19], 0xFF0000);
        CHECK_INT(dst[20 * 30 + 20], 0);
    }
    // smooth scaling: flat colour stays exact, stripes average to grey, no shimmer
    {
        u32 src[64 * 64], out[24 * 24];
        for (int i = 0; i < 64 * 64; i++) src[i] = 0xC08040;
        Image s = { src, 64, 64, 64 }, o = { out, 24, 24, 24 };
        aaScale(s, 0, 0, 64, 64, o);
        bool flat = true;
        for (int i = 0; i < 24 * 24; i++) if (out[i] != 0xC08040) flat = false;
        CHECK(flat);
        // one-pixel black/white stripes shrunk by 4: every pixel mid grey
        for (int y = 0; y < 64; y++)
            for (int x = 0; x < 64; x++) src[y * 64 + x] = (x & 1) ? 0xFFFFFF : 0;
        Image o16 = { out, 16, 16, 16 };
        aaScale(s, 0, 0, 64, 64, o16);
        bool grey = true;
        for (int i = 0; i < 16 * 16; i++)
        {
            int g = (int)((out[i] >> 8) & 255);
            if (g < 125 || g > 130) grey = false;
        }
        CHECK(grey);
        // odd ratio (64 -> 24) on the same stripes: still even grey, no bands
        aaScale(s, 0, 0, 64, 64, o);
        int lo = 255, hi = 0;
        for (int i = 0; i < 24 * 24; i++)
        {
            int g = (int)(out[i] & 255);
            if (g < lo) lo = g;
            if (g > hi) hi = g;
        }
        CHECK(lo >= 90 && hi <= 165);
        // a white square in the top-left quarter lands in the top-left quarter
        for (int i = 0; i < 64 * 64; i++) src[i] = 0;
        for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) src[y * 64 + x] = 0xFFFFFF;
        aaScale(s, 0, 0, 64, 64, o16);
        CHECK_INT(out[0], 0xFFFFFF);
        CHECK_INT(out[7 * 16 + 7], 0xFFFFFF);
        CHECK_INT(out[8 * 16 + 8], 0);
        CHECK_INT(out[15 * 16 + 15], 0);
        // a centre crop (the region) and enlarging (bilinear) both stay in range
        aaScale(s, 16, 16, 32, 32, o16);
        CHECK_INT(out[0], 0xFFFFFF);
        CHECK_INT(out[15 * 16 + 15], 0);
        u32 big[40 * 40];
        Image b = { big, 40, 40, 40 };
        for (int i = 0; i < 64 * 64; i++) src[i] = 0x336699;
        aaScale(s, 0, 0, 20, 20, b);
        bool same = true;
        for (int i = 0; i < 1600; i++) if (big[i] != 0x336699) same = false;
        CHECK(same);
    }
    TEST_DONE("aa");
}
