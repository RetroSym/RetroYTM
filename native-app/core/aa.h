// aa: anti-aliased (smooth-edged) drawing for the UI: round cards, pills,
// circles, rings, icon shapes and lines, rounded artwork corners, and a
// smooth downscale for artwork. The phone's CFbsBitGc draws shapes with hard,
// stair-stepped edges; this computes the exact area each pixel's square
// shares with the shape and blends by it, so edges look smooth at any size.
// From RetroGallery's core/aa (same author), in namespace yt.
//
// Coordinates are fixed point, 1/256 pixel (x*256). A path is a set of
// closed outlines; overlapping outlines of the same direction merge
// (non-zero rule, coverage clamped), and an outline in the opposite
// direction cuts a hole (rings). Portable C++98, no Symbian types, no STL.
#ifndef YT_AA_H
#define YT_AA_H
#include <stddef.h>
#include <string.h>
#include <stdlib.h>

namespace yt {

typedef unsigned char aa_u8;
typedef unsigned int aa_u32;
typedef long long aa_i64;
typedef unsigned long long aa_u64;

// tiny array that reports running out of memory instead of throwing
template <class T> class AaVec
{
public:
    AaVec() : m_p(0), m_n(0), m_cap(0) {}
    ~AaVec() { free(m_p); }
    int size() const { return m_n; }
    T& operator[](int i) { return m_p[i]; }
    const T& operator[](int i) const { return m_p[i]; }
    T* data() { return m_p; }
    const T* data() const { return m_p; }
    bool reserve(int aCap)
    {
        if (aCap <= m_cap) return true;
        T* p = (T*)malloc(sizeof(T) * aCap);
        if (!p) return false;
        if (m_n) memcpy(p, m_p, sizeof(T) * m_n);
        free(m_p);
        m_p = p;
        m_cap = aCap;
        return true;
    }
    bool push(const T& v)
    {
        if (m_n == m_cap && !reserve(m_cap ? m_cap * 2 : 16)) return false;
        m_p[m_n++] = v;
        return true;
    }
    bool resize(int n) { if (!reserve(n)) return false; m_n = n; return true; }
    void clear() { m_n = 0; }
private:
    AaVec(const AaVec&);
    AaVec& operator=(const AaVec&);
    T* m_p;
    int m_n;
    int m_cap;
};

// a 32-bit 0x00RRGGBB picture (EColor16MU memory layout)
struct AaImage
{
    aa_u32* px;
    int w, h, stride;           // stride in pixels
};

enum { kAaOne = 256 };              // one pixel in path units

struct AaEdge { int x0, y0, x1, y1; };

class AaPath
{
public:
    AaPath() : m_start(0), m_open(false), m_ok(true) {}
    void clear() { m_e.clear(); m_start = 0; m_open = false; m_ok = true; }
    // outlines -----------------------------------------------------------
    void moveTo(int x, int y);
    void lineTo(int x, int y);
    // closes the outline; wind > 0 makes it run one way (solid),
    // wind < 0 the other way (hole), 0 keeps it as drawn
    void close(int wind = 1);
    // shapes (all closed, solid unless hole) -------------------------------
    void addRect(int x1, int y1, int x2, int y2, bool hole = false);
    void addRoundRect(int x1, int y1, int x2, int y2, int r, bool hole = false);
    void addCircle(int cx, int cy, int r, bool hole = false);
    // ring: circle of outer radius r minus inner radius r - w
    void addRing(int cx, int cy, int r, int w);
    // thick line through n points (xy pairs), width w, round ends and joins
    void addStroke(const int* xy, int n, int w, bool closed = false);
    // all of another path's (closed) outlines: one fill of the union has no
    // faint seams where the parts' smooth edges meet
    void append(const AaPath& other);
    // ---------------------------------------------------------------------
    int edges() const { return m_e.size(); }
    const AaEdge& edge(int i) const { return m_e[i]; }
    bool ok() const { return m_ok; }      // false after running out of memory
    bool bounds(int& x1, int& y1, int& x2, int& y2) const;   // in path units
private:
    void addArc(int cx, int cy, int r, int fromQuarter, int quarters, bool first);
    void strokeLoop(const int* q, int m, int half);
    AaVec<AaEdge> m_e;
    int m_start;                    // first edge of the open outline
    int m_sx, m_sy, m_px, m_py;     // outline start, pen
    bool m_open, m_ok;
};

struct AaClip { int x1, y1, x2, y2; };    // pixels, x2/y2 exclusive

// Fill the path into img: colour 0xRRGGBB at opacity alpha (0..255).
// Path coordinates are offset by (ox, oy) pixels and drawing is limited to
// clip (and to the image). Works one row at a time with a small buffer.
void aaFill(const AaPath& path, AaImage& img, aa_u32 colour, int alpha,
            const AaClip& clip, int ox = 0, int oy = 0);

// coverage of each pixel of a w x h area (0..255), for the tests
void aaCoverage(const AaPath& path, int w, int h, aa_u8* out);

// Copy src (all of it) to dst at (dx, dy) with its four corners rounded to
// radius r pixels: the corner pixels blend with what dst already holds, so
// artwork sits on any background with smooth round corners. r <= 0 copies
// square. Limited to clip and dst. False when out of memory (nothing drawn).
bool aaBlitRound(const AaImage& src, AaImage& dst, int dx, int dy, int r, const AaClip& clip);

// Smooth resize of src's region (sx, sy, sw, sh) into all of out: each output
// pixel is the area-weighted average of the source pixels under it (no
// stair steps or shimmer when shrinking); bilinear when enlarging.
void aaScale(const AaImage& src, int sx, int sy, int sw, int sh, AaImage& out);

// 1/65536 fixed sin/cos of k/256 of a turn (k any int)
int aaSin(int k);
inline int aaCos(int k) { return aaSin(k + 64); }
// integer square root
aa_u32 aaSqrt(aa_u64 v);

} // namespace yt
#endif
