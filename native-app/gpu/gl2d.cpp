// gl2d: see gl2d.h
#include "gl2d.h"
#include "gpu_log.h"

static const char KVs[] =
    "attribute vec4 a_pos; attribute vec2 a_uv; attribute vec4 a_col;"
    "uniform float u_alpha;"
    "varying vec2 v_uv; varying vec4 v_col;"
    "void main() { gl_Position = a_pos; v_uv = a_uv; v_col = a_col * u_alpha; }";
// v_uv runs 0..1 across the quad (corners and shadows are measured on it); u_crop (scale, offset)
// picks the part of the texture. u_box: size, corner radius, edge width; the edge lies inside the quad.
static const char KFs[] =
    "precision mediump float;"
    "uniform sampler2D u_tex; uniform vec4 u_box; uniform vec4 u_crop;"
    "varying vec2 v_uv; varying vec4 v_col;"
    "void main() {"
    "  vec2 q = abs(v_uv - 0.5) * u_box.xy - (0.5 * u_box.xy - u_box.z);"
    "  float d = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - u_box.z;"
    "  float c = clamp(-d / u_box.w, 0.0, 1.0);"
    "  c = c * c * (3.0 - 2.0 * c);"
    "  gl_FragColor = texture2D(u_tex, v_uv * u_crop.xy + u_crop.zw) * v_col * c;"
    "}";

CGl2d* CGl2d::NewL(MGpuHost& aHost, RWindow& aWin, const TSize& aPhys)
    {
    CGl2d* s = new (ELeave) CGl2d(aHost, aPhys);
    CleanupStack::PushL(s);
    s->ConstructL(aWin);
    CleanupStack::Pop(s);
    return s;
    }

GLuint CGl2d::ShaderL(GLenum aType, const char* aSrc)
    {
    GLuint sh = glCreateShader(aType);
    glShaderSource(sh, 1, &aSrc, NULL);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok)
        {
        char log[200];
        GLsizei n = 0;
        glGetShaderInfoLog(sh, sizeof(log), &n, log);
        TBuf<200> t;
        t.Copy(TPtrC8((const TUint8*)log, Min((TInt)n, 200)));
        GpuLogF(iHost, _L("gl: shader: %S"), &t);
        User::Leave(KErrGeneral);
        }
    return sh;
    }

void CGl2d::ConstructL(RWindow& aWin)
    {
    iDpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (iDpy == EGL_NO_DISPLAY || !eglInitialize(iDpy, NULL, NULL)) User::Leave(KErrNotSupported);
    eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint attr[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE };
    EGLConfig cfg = 0;
    EGLint n = 0;
    if (!eglChooseConfig(iDpy, attr, &cfg, 1, &n) || n < 1) User::Leave(KErrNotSupported);
    iCfg = cfg;
    iSurf = eglCreateWindowSurface(iDpy, cfg, &aWin, NULL);
    const EGLint ca[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    iCtx = eglCreateContext(iDpy, cfg, EGL_NO_CONTEXT, ca);
    if (iSurf == EGL_NO_SURFACE || iCtx == EGL_NO_CONTEXT || !eglMakeCurrent(iDpy, iSurf, iSurf, iCtx))
        {
        GpuLogF(iHost, _L("gl: no surface or context, 0x%x"), eglGetError());
        User::Leave(KErrNotSupported);
        }
    eglSwapInterval(iDpy, 1);
    // The alpha of this surface lets what is behind the window show: the video plays there (Cut).
    // RWindowBase::SetSurfaceTransparency is Symbian^3, the 3.2 SDK's ws32.lib has no name for it.
    if (iWs.Load(_L("ws32.dll")) != KErrNone) User::Leave(KErrNotSupported);
    typedef void (*TSeeThrough)(RWindowBase*, TBool);
    TSeeThrough f = (TSeeThrough)iWs.Lookup(650);
    if (!f) User::Leave(KErrNotSupported);
    f(&aWin, ETrue);
    GLuint vs = ShaderL(GL_VERTEX_SHADER, KVs), fs = ShaderL(GL_FRAGMENT_SHADER, KFs);
    iProg = glCreateProgram();
    glAttachShader(iProg, vs);
    glAttachShader(iProg, fs);
    glBindAttribLocation(iProg, 0, "a_pos");
    glBindAttribLocation(iProg, 1, "a_uv");
    glBindAttribLocation(iProg, 2, "a_col");
    glLinkProgram(iProg);
    GLint ok = 0;
    glGetProgramiv(iProg, GL_LINK_STATUS, &ok);
    if (!ok) User::Leave(KErrGeneral);
    glUseProgram(iProg);
    iUBox = glGetUniformLocation(iProg, "u_box");
    iUCrop = glGetUniformLocation(iProg, "u_crop");
    iUAlpha = glGetUniformLocation(iProg, "u_alpha");
    for (TInt i = 0; i < 3; i++) glEnableVertexAttribArray(i);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    const TUint16 white = 0xFFFF;
    iWhite = Texture565(&white, 1, 1);
    glViewport(0, 0, iPhys.iWidth, iPhys.iHeight);
    }

// the window has another size: a new surface; the textures belong to the context and stay
void CGl2d::ResizeL(RWindow& aWin, const TSize& aPhys)
    {
    eglMakeCurrent(iDpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(iDpy, iSurf);
    iSurf = eglCreateWindowSurface(iDpy, iCfg, &aWin, NULL);
    if (iSurf == EGL_NO_SURFACE || !eglMakeCurrent(iDpy, iSurf, iSurf, iCtx)) User::Leave(KErrNoMemory);
    eglSwapInterval(iDpy, 1);
    iPhys = aPhys;
    glViewport(0, 0, iPhys.iWidth, iPhys.iHeight);
    }

CGl2d::~CGl2d()
    {
    iWs.Close();
    if (iDpy != EGL_NO_DISPLAY)
        {
        eglMakeCurrent(iDpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
        if (iCtx != EGL_NO_CONTEXT) eglDestroyContext(iDpy, iCtx);
        if (iSurf != EGL_NO_SURFACE) eglDestroySurface(iDpy, iSurf);
        eglTerminate(iDpy);
        }
    }

TPoint CGl2d::ToLayout(const TPoint& aPt) const
    {
    if (iTurn == 1) return TPoint(aPt.iY, iPhys.iWidth - 1 - aPt.iX);
    if (iTurn == 2) return TPoint(iPhys.iHeight - 1 - aPt.iY, aPt.iX);
    return aPt;
    }

void CGl2d::Begin()
    {
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    SetShift(0);
    }

void CGl2d::SetShift(TReal32 aDx, TReal32 aAlpha)
    {
    iDx = aDx;
    glUniform1f(iUAlpha, aAlpha);
    }

TInt CGl2d::End()
    {
    return eglSwapBuffers(iDpy, iSurf) ? KErrNone : eglGetError();
    }

// layout pixels to the screen, turned with the phone
void CGl2d::Place(const TGlVtx* aV, TInt aN)
    {
    TReal32 pw = iPhys.iWidth, ph = iPhys.iHeight;
    for (TInt i = 0; i < aN; i++)
        {
        TReal32 x = aV[i].x + iDx, y = aV[i].y, w = aV[i].w;
        TReal32 px = x, py = y;
        if (iTurn == 1) { px = pw - y; py = x; }
        else if (iTurn == 2) { px = y; py = ph - x; }
        iPosBuf[i * 4] = (px * 2 / pw - 1) * w;
        iPosBuf[i * 4 + 1] = (1 - py * 2 / ph) * w;
        iPosBuf[i * 4 + 2] = 0;
        iPosBuf[i * 4 + 3] = w;             // keeps the picture straight on a turned cover
        }
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 0, iPosBuf);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(TGlVtx), &aV[0].u);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(TGlVtx), &aV[0].r);
    }

void CGl2d::Quad(GLuint aTex, const TGlVtx* aV, TReal32 aBw, TReal32 aBh, TReal32 aR, TReal32 aSoft)
    {
    glBindTexture(GL_TEXTURE_2D, aTex);
    glUniform4f(iUBox, aBw, aBh, aR, aSoft);
    Place(aV, 4);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

void CGl2d::Tris(GLuint aTex, const TGlVtx* aV, TInt aN)
    {
    glBindTexture(GL_TEXTURE_2D, aTex);
    glUniform4f(iUBox, 8, 8, 0, 0.001f);    // no corners, no soft edge
    Crop(1, 1, 0, 0);
    for (TInt i = 0; i < aN; i += KMaxVtx)
        {
        TInt n = Min((TInt)KMaxVtx, aN - i);
        Place(aV + i, n);
        glDrawArrays(GL_TRIANGLES, 0, n);
        }
    }

void CGl2d::Clip(TReal32 x, TReal32 y, TReal32 w, TReal32 h)
    {
    x += iDx;
    if (x < 0) { w += x; x = 0; }
    TReal32 px = x, py = y, pw = w, ph = h;
    if (iTurn == 1) { px = iPhys.iWidth - y - h; py = x; pw = h; ph = w; }
    else if (iTurn == 2) { px = y; py = iPhys.iHeight - x - w; pw = h; ph = w; }
    glEnable(GL_SCISSOR_TEST);
    glScissor((TInt)px, (TInt)(iPhys.iHeight - py - ph), Max(0, (TInt)pw), Max(0, (TInt)ph));
    }

void CGl2d::Cut(TReal32 x, TReal32 y, TReal32 w, TReal32 h)
    {
    glDisable(GL_BLEND);
    Rect(iWhite, x, y, w, h, 0, 0, 0, 0, 0.01f);
    glEnable(GL_BLEND);
    }

void CGl2d::Crop(TReal32 su, TReal32 sv, TReal32 ou, TReal32 ov) { glUniform4f(iUCrop, su, sv, ou, ov); }

void CGl2d::Rect(GLuint aTex, TReal32 x, TReal32 y, TReal32 w, TReal32 h, TUint32 aTop, TUint32 aBottom,
                 TReal32 aAlpha, TReal32 aR, TReal32 aSoft, const TReal32* aUv, TBool aAdd)
    {
    if (aUv) Crop(aUv[0], aUv[1], aUv[2], aUv[3]);
    else Crop(1, 1, 0, 0);
    TGlVtx v[4];
    for (TInt i = 0; i < 4; i++)
        {
        TInt rx = i & 1, by = i >> 1;
        TUint32 c = by ? aBottom : aTop;
        v[i].x = x + rx * w; v[i].y = y + by * h; v[i].w = 1;
        v[i].u = rx; v[i].v = by;
        v[i].r = ((c >> 16) & 255) * aAlpha / 255; v[i].g = ((c >> 8) & 255) * aAlpha / 255;
        v[i].b = (c & 255) * aAlpha / 255; v[i].a = aAdd ? 0 : aAlpha;
        }
    Quad(aTex, v, w, h, aR, aSoft);
    }

void CGl2d::Shadow(TReal32 x, TReal32 y, TReal32 w, TReal32 h, TReal32 aSpread, TReal32 aAlpha)
    {
    TReal32 s = aSpread;
    Crop(1, 1, 0, 0);
    TGlVtx v[4];
    for (TInt i = 0; i < 4; i++)
        {
        TInt rx = i & 1, by = i >> 1;
        v[i].x = x - s + rx * (w + 2 * s); v[i].y = y - s + by * (h + 2 * s); v[i].w = 1;
        v[i].u = rx; v[i].v = by; v[i].r = v[i].g = v[i].b = 0; v[i].a = aAlpha;
        }
    Quad(iWhite, v, w + 2 * s, h + 2 * s, s, 2 * s);   // zero at the quad's edge, full s inside the picture
    }

GLuint CGl2d::Texture(GLenum aFmt, GLenum aType, const TAny* aBits, TInt aW, TInt aH)
    {
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, aFmt, aW, aH, 0, aFmt, aType, aBits);
    return t;
    }

GLuint CGl2d::Texture565(const TUint16* aBits, TInt aW, TInt aH)
    {
    return Texture(GL_RGB, GL_UNSIGNED_SHORT_5_6_5, aBits, aW, aH);
    }

// Who holds the graphics chip's own memory (the 808 has 128 MB of it, apart from the RAM). The video
// decoder needs some: without it CVideoPlayerUtility prepares with -12017 (sound only).
void GpuMemLog(MGpuHost& aHost)
    {
    typedef EGLBoolean (*TQuery)(EGLDisplay, EGLint, EGLint*, EGLint, EGLint*);
    TQuery q = (TQuery)eglGetProcAddress("eglQueryProfilingDataNOK");
    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (!q || dpy == EGL_NO_DISPLAY) { GpuLogF(aHost, _L("gpu mem: not known")); return; }
    const TInt KMaxInts = 1024;
    EGLint* d = new EGLint[KMaxInts];
    if (!d) return;
    EGLint n = 0;
    if (!q(dpy, 3, d, KMaxInts, &n)) { GpuLogF(aHost, _L("gpu mem: 0x%x"), eglGetError()); n = 0; }
    TUint64 pid = 0;
    TInt own = 0;
    for (TInt i = 0; i + 1 < Min((TInt)n, KMaxInts); i += 2)
        {
        TInt v = d[i + 1];
        switch (d[i])
            {
        case 0x3070: GpuLogF(aHost, _L("gpu mem: total %d KB"), v / 1024); break;
        case 0x3071: GpuLogF(aHost, _L("gpu mem: used %d KB"), v / 1024); break;
        case 0x3072:                        // a 64-bit id: one more number
            pid = (TUint32)v;
            if (i + 2 < n) pid |= (TUint64)(TUint32)d[i + 2] << 32;
            i++;
            break;
        case 0x3073: own = v; break;
        case 0x3074:
            if (own + v >= 512 * 1024)
                {
                RProcess p;
                TFullName name(_L("?"));
                if (p.Open(TProcessId(pid)) == KErrNone) { name = p.FullName(); p.Close(); }
                TPtrC nm(name.Left(60));
                GpuLogF(aHost, _L("gpu mem: %S own %d KB shared %d KB"), &nm, own / 1024, v / 1024);
                }
            break;
        default: GpuLogF(aHost, _L("gpu mem: 0x%x %d"), d[i], v);
            }
        }
    delete[] d;
    }
