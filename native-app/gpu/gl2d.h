// gl2d: a small OpenGL ES 2.0 painter for the UI. One shader draws everything: pictures,
// flat and gradient fills, text (from bitmaps) and soft shadows. Colours are premultiplied.
#ifndef GL2D_H
#define GL2D_H
#include <e32base.h>
#include <w32std.h>
#include <fbs.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>

class MGpuHost;

struct TGlVtx { GLfloat x, y, w, u, v, r, g, b, a; };   // x, y in layout pixels (before the perspective divide)

class CGl2d : public CBase
    {
public:
    static CGl2d* NewL(MGpuHost& aHost, RWindow& aWin, const TSize& aPhys);
    ~CGl2d();
    // 0 portrait, 1 turned left side up, 2 turned right side up (layout is then height x width)
    void SetTurn(TInt aTurn) { iTurn = aTurn; }
    TInt Turn() const { return iTurn; }
    void ResizeL(RWindow& aWin, const TSize& aPhys);
    TInt W() const { return iTurn ? iPhys.iHeight : iPhys.iWidth; }
    TInt H() const { return iTurn ? iPhys.iWidth : iPhys.iHeight - iBelow; }
    void SetBelow(TInt aPx) { iBelow = aPx; }            // upright: rows of the surface that lie below the screen
    TPoint ToLayout(const TPoint& aPt) const;
    void Begin();
    // everything until the next call moves sideways by aDx and shows at aAlpha
    void SetShift(TReal32 aDx, TReal32 aAlpha = 1);
    TReal32 Shift() const { return iDx; }
    TInt End();                                          // swap; KErrNone or the EGL error
    // aBw x aBh: the size the corners are measured in, aR: corner radius, aSoft: edge width in pixels
    void Quad(GLuint aTex, const TGlVtx* aV, TReal32 aBw, TReal32 aBh, TReal32 aR, TReal32 aSoft);
    void Rect(GLuint aTex, TReal32 x, TReal32 y, TReal32 w, TReal32 h, TUint32 aRgbTop, TUint32 aRgbBottom,
              TReal32 aAlpha, TReal32 aR = 0, TReal32 aSoft = 1, const TReal32* aUv = NULL, TBool aAdd = EFalse);   // aAdd: light text on black, added to the page
    void Crop(TReal32 aSu, TReal32 aSv, TReal32 aOu, TReal32 aOv);
    void Shadow(TReal32 x, TReal32 y, TReal32 w, TReal32 h, TReal32 aSpread, TReal32 aAlpha);
    GLuint White() const { return iWhite; }
    // many triangles at once from one texture whose u, v are used as they are (the glyph atlas)
    void Tris(GLuint aTex, const TGlVtx* aV, TInt aN);
    // only inside this box (layout pixels) until NoClip
    void Clip(TReal32 x, TReal32 y, TReal32 w, TReal32 h);
    void Cut(TReal32 x, TReal32 y, TReal32 w, TReal32 h);   // a hole: the window behind shows
    void NoClip() { glDisable(GL_SCISSOR_TEST); }
    static GLuint Texture(GLenum aFmt, GLenum aType, const TAny* aBits, TInt aW, TInt aH);
    static GLuint Texture565(const TUint16* aBits, TInt aW, TInt aH);
private:
    CGl2d(MGpuHost& aHost, const TSize& aPhys) : iHost(aHost), iPhys(aPhys) {}
    void Place(const TGlVtx* aV, TInt aN);
    void ConstructL(RWindow& aWin);
    GLuint ShaderL(GLenum aType, const char* aSrc);
    enum { KMaxVtx = 6 * 96 };
    MGpuHost& iHost;
    TSize iPhys;
    TInt iTurn, iBelow;
    EGLConfig iCfg;
    RLibrary iWs;
    EGLDisplay iDpy;
    EGLSurface iSurf;
    EGLContext iCtx;
    GLuint iProg, iWhite;
    GLint iUBox, iUCrop, iUAlpha;
    TReal32 iDx;
    GLfloat iPosBuf[KMaxVtx * 4];
    };
void GpuMemLog(MGpuHost& aHost);     // to the log: how much graphics memory is used, and by whom
#endif
