// gpu_res: see gpu_res.h
#include <imageconversion.h>
#include <coemain.h>
#include "gpu_res.h"
#include "gpu_log.h"

// ------------------------------------------------------------------ worker
CGpuWorker* CGpuWorker::NewL(CGpuJob& aJob, const TDesC& aName)
    {
    CGpuWorker* s = new (ELeave) CGpuWorker(aJob);
    CleanupStack::PushL(s);
    s->ConstructL(aName);
    CleanupStack::Pop(s);
    return s;
    }

void CGpuWorker::ConstructL(const TDesC& aName)
    {
    User::LeaveIfError(iGo.CreateLocal(0));
    User::LeaveIfError(iUi.Open(RThread().Id()));
    TBuf<40> n;
    n.Format(_L("%S%x"), &aName, User::FastCounter());
    User::LeaveIfError(iThread.Create(n, Main, 0x8000, &User::Allocator(), this));
    iThread.SetPriority(EPriorityLess);
    iStarted = ETrue;
    iThread.Resume();
    }

CGpuWorker::~CGpuWorker()
    {
    Cancel();
    if (iStarted)
        {
        TRequestStatus s;
        iThread.Logon(s);
        iQuit = ETrue;
        iGo.Signal();
        User::WaitForRequest(s);
        }
    iThread.Close();
    iUi.Close();
    iGo.Close();
    }

void CGpuWorker::Go()
    {
    iStatus = KRequestPending;
    SetActive();
    iGo.Signal();
    }

TInt CGpuWorker::Main(TAny* aSelf)
    {
    CTrapCleanup* tc = CTrapCleanup::New();
    if (!tc) return KErrNoMemory;
    TRAPD(e, static_cast<CGpuWorker*>(aSelf)->LoopL());
    delete tc;
    return e;
    }

void CGpuWorker::LoopL()
    {
    CActiveScheduler* as = new (ELeave) CActiveScheduler;       // the picture decoder needs one
    CleanupStack::PushL(as);
    CActiveScheduler::Install(as);
    RFs fs;
    TInt ready = fs.Connect();
    CleanupClosePushL(fs);
    if (ready == KErrNone) ready = RFbsSession::Connect(fs);
    for (;;)
        {
        iGo.Wait();
        if (iQuit) break;
        TInt e = ready;                     // even without a server the drawing thread gets its answer
        if (e == KErrNone) { TRAP(e, iJob.WorkL(fs)); }
        TRequestStatus* s = &iStatus;
        iUi.RequestComplete(s, e);
        }
    if (ready == KErrNone) { iJob.EndWork(); RFbsSession::Disconnect(); }
    CleanupStack::PopAndDestroy(2);
    }

// ------------------------------------------------------------------ covers
void CCover::Drop()
    {
    if (iTex) glDeleteTextures(1, &iTex);
    if (iSmall) glDeleteTextures(1, &iSmall);
    if (iBack) glDeleteTextures(1, &iBack);
    iTex = iSmall = iBack = 0;
    }

CCovers* CCovers::NewL(MGpuHost& aHost, MGpuKick& aKick)
    {
    CCovers* s = new (ELeave) CCovers(aHost, aKick);
    CleanupStack::PushL(s);
    s->iWorker = CGpuWorker::NewL(*s, _L("YtmCovers"));
    CleanupStack::Pop(s);
    return s;
    }

CCovers::~CCovers()
    {
    delete iWorker;                         // first: it may still write into this object
    User::Free(iBits);
    iAll.ResetAndDestroy();
    iAll.Close();
    }

CCover* CCovers::Find(const TDesC8& aId)
    {
    for (TInt i = 0; i < iAll.Count(); i++) if (*iAll[i]->iId == aId) return iAll[i];
    return NULL;
    }

CCover* CCovers::Get(const TDesC8& aId, TBool aWant)
    {
    if (!aId.Length()) return NULL;
    CCover* c = Find(aId);
    if (!c)
        {
        if (!aWant) return NULL;
        c = new CCover;
        if (!c) return NULL;
        c->iId = aId.Alloc();
        if (!c->iId || iAll.Append(c) != KErrNone) { delete c; return NULL; }
        c->iTint = 0x2A2A2E;
        }
    c->iUse = ++iClock;
    if (aWant && !iWant && (c->iState == CCover::EIdle || c->iState == CCover::EWaiting)) iWant = c;
    return c;
    }

void CCovers::Arrived(const TDesC8& aId)
    {
    CCover* c = Find(aId);
    if (c && c->iState == CCover::EWaiting) { c->iState = CCover::EIdle; c->iAsked = 0; }
    }

void CCovers::Pump(TInt64 aNow, TBool aVideo)
    {
    CCover* w = iWant;
    iWant = NULL;
    TUint32 shown = iFrame;
    iFrame = iClock;
    if (iWorker->IsActive()) return;
    while (iAll.Count() > (aVideo ? KKeepVideo : KKeep))
        {
        // the one not used for longest; never one that was drawn or wanted in this frame
        TInt old = 0;
        for (TInt i = 1; i < iAll.Count(); i++) if (iAll[i]->iUse < iAll[old]->iUse) old = i;
        if (iAll[old]->iUse > shown) break;
        delete iAll[old];
        iAll.Remove(old);
        }
    if (!w || (w->iState == CCover::EWaiting && aNow - w->iAsked < 3000000)) return;
    TInt e = iHost.GpuCoverSrc(*w->iId, iFile, iSong);
    if (e == KErrNotReady) { w->iState = CCover::EWaiting; w->iAsked = aNow; return; }
    if (e != KErrNone) { w->iState = CCover::EFailed; return; }
    iLoading = w;
    iWorker->Go();
    }

TBool CCovers::Step(TReal32 aDt)
    {
    TBool m = EFalse;
    for (TInt i = 0; i < iAll.Count(); i++)
        {
        CCover& c = *iAll[i];
        if (c.iState == CCover::EReady && c.iFade < 1) { c.iFade = Min((TReal32)1, c.iFade + aDt * 5); m = ETrue; }
        }
    return m;
    }

class CDecodeWait : public CActive
    {
public:
    CDecodeWait() : CActive(EPriorityStandard) { CActiveScheduler::Add(this); }
    ~CDecodeWait() { Cancel(); }
    void Go() { SetActive(); CActiveScheduler::Start(); }
private:
    void RunL() { CActiveScheduler::Stop(); }
    void DoCancel() {}
    };

void CCovers::WorkL(RFs& aFs)
    {
    if (iSong.Length() && !iHost.GpuCutCover(aFs, iSong, iFile)) User::Leave(KErrNotFound);
    DecodeL(aFs);
    }

// a square of a 565 picture to aN x aN, each pixel the average of what lies under it
static void Shrink(const TUint16* aSrc, TInt aStride, TInt aX, TInt aY, TInt aSide, TUint16* aOut, TInt aN)
    {
    for (TInt y = 0; y < aN; y++)
        {
        TInt ya = aY + y * aSide / aN, yb = Max(ya + 1, aY + (y + 1) * aSide / aN);
        for (TInt x = 0; x < aN; x++)
            {
            TInt xa = aX + x * aSide / aN, xb = Max(xa + 1, aX + (x + 1) * aSide / aN);
            TInt r = 0, g = 0, b = 0, c = (yb - ya) * (xb - xa);
            for (TInt v = ya; v < yb; v++)
                for (TInt u = xa; u < xb; u++)
                    {
                    TUint16 p = aSrc[v * aStride + u];
                    r += p >> 11; g += (p >> 5) & 63; b += p & 31;
                    }
            *aOut++ = (TUint16)((r / c) << 11 | (g / c) << 5 | (b / c));
            }
        }
    }

void CCovers::DecodeL(RFs& aFs)
    {
    CImageDecoder* dec = iHost.GpuDecoderL(aFs, iFile);
    CleanupStack::PushL(dec);
    // the player draws up to 300 px: half or quarter size is enough for pictures far above that
    TSize s = dec->FrameInfo().iOverallSizeInPixels;
    if (s.iWidth < 8 || s.iHeight < 8 || s.iWidth > 4000 || s.iHeight > 4000) User::Leave(KErrNotSupported);
    while (Min(s.iWidth, s.iHeight) / 2 >= 280) { s.iWidth = (s.iWidth + 1) / 2; s.iHeight = (s.iHeight + 1) / 2; }
    if (Max(s.iWidth, s.iHeight) > 2048) User::Leave(KErrNotSupported);      // the largest texture
    CFbsBitmap* bmp = new (ELeave) CFbsBitmap;
    CleanupStack::PushL(bmp);
    User::LeaveIfError(bmp->Create(s, EColor64K));
    CDecodeWait* w = new (ELeave) CDecodeWait;
    CleanupStack::PushL(w);
    dec->Convert(&w->iStatus, *bmp);
    w->Go();
    User::LeaveIfError(w->iStatus.Int());
    User::Free(iBits);
    iBits = NULL;
    iBits = (TUint16*)User::AllocL(s.iWidth * s.iHeight * 2);
    TInt stride = bmp->ScanLineLength(s.iWidth, EColor64K);
    bmp->LockHeap();
    const TUint8* src = (const TUint8*)bmp->DataAddress();
    for (TInt y = 0; y < s.iHeight; y++) Mem::Copy(iBits + y * s.iWidth, src + y * stride, s.iWidth * 2);
    bmp->UnlockHeap();
    CleanupStack::PopAndDestroy(3);
    const TUint16* d = iBits;
    // video pictures: black bars above and below, the square cover in the middle of the band
    TInt bar = 0, side = Min(s.iWidth, s.iHeight);
    if (s.iWidth == s.iHeight)
        for (; bar < s.iHeight / 3; bar++)
            {
            TInt top = 0;
            for (TInt x = 0; x < s.iWidth; x += 6)
                top = Max(top, (TInt)Max((d[bar * s.iWidth + x] >> 5) & 63, (d[(s.iHeight - 1 - bar) * s.iWidth + x] >> 5) & 63));
            if (top > 6) break;
            }
    if (bar > s.iHeight / 12) side = s.iHeight - 2 * bar - 2;
    // the square to show, at most 300 px: the copy to the GPU then takes a few ms whatever came in
    TInt n0 = Min(side, 300);
    TUint16* sq = (TUint16*)User::AllocL(n0 * n0 * 2);
    Shrink(d, s.iWidth, (s.iWidth - side) / 2, (s.iHeight - side) / 2, side, sq, n0);
    User::Free(iBits);
    iBits = sq;
    d = sq;
    side = iSide = n0;
    Shrink(d, n0, 0, 0, n0, iSmall, 48);
    // 16 x 16 for the player's page
    TInt sum[3] = { 0, 0, 0 };
    TInt pal[2][16 * 16][3];
    TUint16 tiny[16 * 16];
    Shrink(iSmall, 48, 0, 0, 48, tiny, 16);
    for (TInt i = 0; i < 256; i++)
        {
        TInt* q = pal[0][i];
        q[0] = (tiny[i] >> 8) & 0xF8; q[1] = (tiny[i] >> 3) & 0xFC; q[2] = (tiny[i] << 3) & 0xF8;
        for (TInt c = 0; c < 3; c++) sum[c] += q[c];
        }
    // the page colour: the cover's average, with a floor and a ceiling so white text stays readable
    TInt r = sum[0] / 256, g = sum[1] / 256, b = sum[2] / 256;
    TInt m = Max(Max(r, g), Max(b, 1));
    TInt k = m > 110 ? 110 * 256 / m : (m < 46 ? 46 * 256 / m : 256);
    if (k > 512) k = 512;
    iTint = ((r * k >> 8) << 16) | ((g * k >> 8) << 8) | (b * k >> 8);
    // the player's page: blurred until no shape is left, same brightness rule
    for (TInt pass = 0; pass < 6; pass++)
        for (TInt y = 0; y < 16; y++)
            for (TInt x = 0; x < 16; x++)
                for (TInt c = 0; c < 3; c++)
                    {
                    TInt (*f)[3] = pal[pass & 1];
                    TInt l = pass & 2 ? y * 16 + Max(0, x - 1) : Max(0, y - 1) * 16 + x;
                    TInt h = pass & 2 ? y * 16 + Min(15, x + 1) : Min(15, y + 1) * 16 + x;
                    pal[(pass & 1) ^ 1][y * 16 + x][c] = (f[l][c] + 2 * f[y * 16 + x][c] + f[h][c] + 2) / 4;
                    }
    for (TInt i = 0; i < 256; i++)
        for (TInt c = 0; c < 3; c++) iBack[i * 3 + c] = (TUint8)Min(130, pal[0][i][c] * k >> 8);
    }

void CCovers::Done(TInt aErr)
    {
    CCover* c = iLoading;
    iLoading = NULL;
    if (c)
        {
        if (aErr != KErrNone) c->iState = CCover::EFailed;
        else
            {
            c->iTex = CGl2d::Texture565(iBits, iSide, iSide);
            c->iSmall = CGl2d::Texture565(iSmall, 48, 48);
            c->iBack = CGl2d::Texture(GL_RGB, GL_UNSIGNED_BYTE, iBack, 16, 16);
            c->iTint = iTint;
            c->iFade = 0;
            c->iState = CCover::EReady;
            }
        }
    User::Free(iBits);
    iBits = NULL;
    iKick.Kick();
    }

// ------------------------------------------------------------------ text
struct TFontDef { TInt8 iPx; TInt8 iBold; };
static const TFontDef KFonts[EFontCount] = { { 19, 1 }, { 14, 0 }, { 16, 0 }, { 16, 1 }, { 12, 0 }, { 23, 1 }, { 28, 0 } };
const TInt KPad = 3;                        // free pixels left of a letter's origin
const TUint32 KLine = 0x80000000;           // key: a whole line in one picture
const TUint32 KIcon = 0x40000000;           // key: an icon
const TInt KStripW = 640, KStripH = 48;
const TUint32 KDiskMagic = 0x31475952;      // "RYG1"
_LIT(KPureName, "OF Pure Text");

static TInt CellH(TInt aFont) { return KFonts[aFont].iPx * 3 / 2 + 2; }
static TInt Base(TInt aFont) { return KFonts[aFont].iPx * 11 / 10 + 1; }

CGpuText* CGpuText::NewL(MGpuHost& aHost, MGpuKick& aKick, CGl2d& aGl)
    {
    CGpuText* s = new (ELeave) CGpuText(aHost, aKick, aGl);
    CleanupStack::PushL(s);
    TUint8* blank = (TUint8*)User::AllocZL(KAtlas * KAtlas * 2);
    s->iTex = CGl2d::Texture(GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, blank, KAtlas, KAtlas);
    User::Free(blank);
    s->iFirst = ETrue;
    s->iWorker = CGpuWorker::NewL(*s, _L("YtmText"));
    s->iWorker->Go();
    CleanupStack::Pop(s);
    return s;
    }

CGpuText::~CGpuText()
    {
    delete iWorker;
    delete iOut;
    for (TInt i = 0; i < iWantN; i++) delete iWantText[i];
    for (TInt i = 0; i < iJobN; i++) delete iJobText[i];
    if (iTex) glDeleteTextures(1, &iTex);
    }

// ---- on the worker
static TInt FindFonts(RFs& aFs, const TDesC& aDir, TFileName* aOut)
    {
    // the owner's own copy, else the ones an installed Overflow keeps. Nokia Pure is Nokia's font:
    // it is only ever read from the phone, never shipped with this app
    TEntry e;
    aOut[0].Copy(aDir); aOut[0].Append(_L("fonts\\text.ttf"));
    aOut[1].Copy(aDir); aOut[1].Append(_L("fonts\\bold.ttf"));
    if (aFs.Entry(aOut[0], e) == KErrNone && aFs.Entry(aOut[1], e) == KErrNone) return KErrNone;
    const TText KDrives[3] = { 'C', 'E', 'F' };
    for (TInt i = 0; i < 3; i++)
        {
        aOut[0].Format(_L("%c:\\Data\\Overflow\\fonts2\\overflow_text.ttf"), KDrives[i]);
        aOut[1].Format(_L("%c:\\Data\\Overflow\\fonts2\\overflow_textbold.ttf"), KDrives[i]);
        if (aFs.Entry(aOut[0], e) == KErrNone && aFs.Entry(aOut[1], e) == KErrNone) return KErrNone;
        }
    return KErrNotFound;
    }

void CGpuText::StartWorkL(RFs& aFs)
    {
    iBmp = new (ELeave) CFbsBitmap;
    User::LeaveIfError(iBmp->Create(TSize(KStripW, KStripH), EColor16MU));
    iDev = CFbsBitmapDevice::NewL(iBmp);
    User::LeaveIfError(iDev->CreateContext(iGc));
    iStore = CFbsTypefaceStore::NewL(iDev);
    TFileName* f = new (ELeave) TFileName[2];
    iPure = FindFonts(aFs, iHost.GpuDataDir(), f) == KErrNone &&
            iStore->AddFile(f[0], iFontId[0]) == KErrNone && iStore->AddFile(f[1], iFontId[1]) == KErrNone;
    // the letters drawn before: one record after another behind the header
    f[0].Copy(iHost.GpuDataDir());
    f[0].Append(_L("glyphs.bin"));
    TInt e = iDisk.Open(aFs, f[0], EFileWrite | EFileShareReadersOnly);
    if (e != KErrNone) e = iDisk.Replace(aFs, f[0], EFileWrite | EFileShareReadersOnly);
    delete[] f;
    if (e != KErrNone) return;
    TInt size = 0;
    iDisk.Size(size);
    TBuf8<8> h;
    iDisk.Read(0, h, 8);
    TUint32 want[2] = { KDiskMagic, iPure ? 1 : 0 };
    TPtrC8 wh((const TUint8*)want, 8);
    if (h != wh || size > 1500000) { iDisk.SetSize(0); iDisk.Write(0, wh); size = 8; }
    iDiskOk = ETrue;
    if (size <= 8) return;
    iOut = HBufC8::NewL(size - 8);
    TPtr8 p = iOut->Des();
    User::LeaveIfError(iDisk.Read(8, p, size - 8));
    }

void CGpuText::RenderL(TUint32 aKey, const TDesC& aText, TInt aFont, TBool aPhone)
    {
    CFont*& font = iFonts[aFont][aPhone ? 1 : 0];
    if (!font)
        {
        TFontSpec s(aPhone ? KNullDesC() : KPureName(), KFonts[aFont].iPx);
        s.iFontStyle.SetBitmapType(EAntiAliasedGlyphBitmap);
        s.iFontStyle.SetStrokeWeight(KFonts[aFont].iBold ? EStrokeWeightBold : EStrokeWeightNormal);
        User::LeaveIfError(iStore->GetNearestFontToDesignHeightInPixels(font, s));
        }
    TInt adv = font->TextWidthInPixels(aText), w = Min(KStripW, adv + 2 * KPad), h = CellH(aFont);
    iGc->SetPenStyle(CGraphicsContext::ENullPen);
    iGc->SetBrushStyle(CGraphicsContext::ESolidBrush);
    iGc->SetBrushColor(KRgbBlack);
    iGc->DrawRect(TRect(0, 0, w + 1, h));
    iGc->SetBrushStyle(CGraphicsContext::ENullBrush);
    iGc->SetPenStyle(CGraphicsContext::ESolidPen);
    iGc->SetPenColor(KRgbWhite);
    iGc->UseFont(font);
    iGc->DrawText(aText, TPoint(KPad, Base(aFont)));
    iGc->DiscardFont();
    TRec r;
    r.iKey = aKey; r.iW = (TInt16)w; r.iH = (TInt16)h; r.iAdv = (TInt16)adv; r.iPad = 0;
    TInt len = sizeof(TRec) + ((w * h + 3) & ~3);
    if (!iOut) iOut = HBufC8::NewL(4096 + len);
    else if (iOut->Des().MaxLength() - iOut->Length() < len) iOut = iOut->ReAllocL(iOut->Length() + len + 8192);
    TPtr8 o = iOut->Des();
    TInt at = o.Length();
    o.Append((const TUint8*)&r, sizeof(r));
    iBmp->LockHeap();
    const TUint32* px = (const TUint32*)iBmp->DataAddress();
    TInt stride = iBmp->DataStride() / 4;
    for (TInt y = 0; y < h; y++)
        for (TInt x = 0; x < w; x++) o.Append((TUint8)((px[y * stride + x] >> 8) & 255));
    iBmp->UnlockHeap();
    while (o.Length() & 3) o.Append(0);
    if (iDiskOk && !(aKey & KLine))
        {
        TInt end = 0;
        iDisk.Size(end);
        if (iDisk.Write(end, o.Mid(at)) != KErrNone) { iDisk.SetSize(end); iDiskOk = EFalse; }
        }
    }

void CGpuText::WorkL(RFs& aFs)
    {
    if (!iBmp) { StartWorkL(aFs); if (iOut) return; }
    for (TInt i = 0; i < iJobN; i++)
        {
        TUint32 k = iJobKey[i];
        TInt font = (k >> 24) & 15;
        TUint c = k & 0xFFFF;
        // Pure is used for Latin letters and common signs, the phone's own font for the rest
        TBool phone = !iPure || (k & KLine) || (c >= 0x250 && (c < 0x2010 || c > 0x20CF));
        RenderL(k, *iJobText[i], font, phone);
        }
    }

void CGpuText::EndWork()
    {
    for (TInt i = 0; i < EFontCount; i++)
        for (TInt k = 0; k < 2; k++) if (iFonts[i][k]) iStore->ReleaseFont(iFonts[i][k]);
    if (iStore) for (TInt i = 0; i < 2; i++) if (iFontId[i]) iStore->RemoveFile(iFontId[i]);
    delete iStore;
    delete iGc;
    delete iDev;
    delete iBmp;
    iDisk.Close();
    }

// ---- on the drawing thread
void CGpuText::Done(TInt aErr)
    {
    if (iFirst) { GpuLogF(iHost, _L("gpu: text: Pure %d, %d bytes kept, err %d"), iPure, iOut ? iOut->Length() : 0, aErr); }
    TInt at = 0, n = iOut ? iOut->Length() : 0;
    while (at + (TInt)sizeof(TRec) <= n)
        {
        TRec r;
        Mem::Copy(&r, iOut->Ptr() + at, sizeof(r));
        at += sizeof(r);
        if (r.iW <= 0 || r.iH <= 0 || r.iW > KStripW || r.iH > KStripH || at + r.iW * r.iH > n) break;    // cut off while writing
        if (!Put(r.iKey, iOut->Ptr() + at, r.iW, r.iH, r.iAdv)) break;
        at += (r.iW * r.iH + 3) & ~3;
        }
    delete iOut;
    iOut = NULL;
    // what was asked for with the first job is still to be drawn: the load came first
    for (TInt i = 0; i < iJobN; i++)
        {
        TGlyph* g = Slot(iJobKey[i]);
        if (g && g->iState == 1) g->iState = 0;
        delete iJobText[i];
        }
    iJobN = 0;
    iFirst = EFalse;
    iGen++;
    iKick.Kick();
    }

CGpuText::TGlyph* CGpuText::Slot(TUint32 aKey)
    {
    TUint32 h = aKey * 2654435761u;
    for (TInt i = 0; i < 64; i++)
        {
        TGlyph& g = iTab[((h >> 18) + i) & (KSlots - 1)];
        if (g.iKey == aKey || g.iKey == 0) return &g;
        }
    return NULL;
    }

void CGpuText::Clear()
    {
    GpuLogF(iHost, _L("gpu: text atlas full with %d, cleared"), iUsed);
    Mem::FillZ(iTab, sizeof(iTab));
    iUsed = iPenX = iPenY = iRowH = 0;
    iGen++;
    }

TBool CGpuText::Put(TUint32 aKey, const TUint8* aBits, TInt aW, TInt aH, TInt aAdv)
    {
    TGlyph* g = Slot(aKey);
    if (g && g->iState == 2) return ETrue;
    if (iPenX + aW > KAtlas) { iPenX = 0; iPenY += iRowH + 1; iRowH = 0; }
    if (!g || iPenY + aH > KAtlas || iUsed > KSlots * 3 / 4) { Clear(); g = Slot(aKey); }
    TUint8* la = (TUint8*)User::Alloc(aW * aH * 2);
    if (!la) return EFalse;
    for (TInt i = 0; i < aW * aH; i++) la[i * 2] = la[i * 2 + 1] = aBits[i];
    glBindTexture(GL_TEXTURE_2D, iTex);
    glTexSubImage2D(GL_TEXTURE_2D, 0, iPenX, iPenY, aW, aH, GL_LUMINANCE_ALPHA, GL_UNSIGNED_BYTE, la);
    User::Free(la);
    if (g->iKey == 0) iUsed++;
    g->iKey = aKey;
    g->iX = (TInt16)iPenX; g->iY = (TInt16)iPenY; g->iW = (TInt16)aW; g->iH = (TInt16)aH;
    g->iAdv = (TInt16)aAdv;
    g->iState = 2;
    iPenX += aW + 1;
    iRowH = Max(iRowH, aH);
    return ETrue;
    }

CGpuText::TGlyph* CGpuText::Want(TUint32 aKey, const TDesC& aText)
    {
    TGlyph* g = Slot(aKey);
    if (!g || g->iState == 2) return g;
    if (g->iState == 0 && iWantN < KWants)
        {
        HBufC* t = aText.Left(400).Alloc();
        if (!t) return NULL;
        if (g->iKey == 0) iUsed++;
        g->iKey = aKey;
        g->iState = 1;
        iWantKey[iWantN] = aKey;
        iWantText[iWantN++] = t;
        }
    return NULL;
    }

CGpuText::TGlyph* CGpuText::Letter(TInt aFont, TUint aChar)
    {
    if (aChar < 32) aChar = 32;
    TBuf<1> c;
    c.Append((TText)aChar);
    return Want((TUint32)aFont << 24 | 0x10000 | aChar, c);
    }

void CGpuText::Pump()
    {
    if (iWorker->IsActive()) return;
    // nothing missing: draw the plain letters of every size ahead of need, a few at a time
    for (; !iWantN && iWarm < EFontCount * 95; )
        for (TInt i = 0; i < 6 && iWarm < EFontCount * 95; i++, iWarm++) Letter(iWarm / 95, 32 + iWarm % 95);
    if (!iWantN) return;
    for (TInt i = 0; i < iWantN; i++) { iJobKey[i] = iWantKey[i]; iJobText[i] = iWantText[i]; }
    iJobN = iWantN;
    iWantN = 0;
    iWorker->Go();
    }

// scripts whose letters join or move (Hebrew to Myanmar, Khmer): the phone's font draws the whole line
TBool CGpuText::Shaped(const TDesC& aText)
    {
    for (TInt i = 0; i < aText.Length(); i++)
        {
        TUint c = aText[i];
        if ((c >= 0x590 && c < 0x10A0) || (c >= 0x1780 && c < 0x1800) || (c >= 0xD800 && c < 0xE000)) return ETrue;
        }
    return EFalse;
    }

TUint32 CGpuText::LineKey(TInt aFont, const TDesC& aText)
    {
    TUint32 h = 5381;
    for (TInt i = 0; i < aText.Length(); i++) h = ((h << 5) + h) ^ aText[i];
    return KLine | (TUint32)aFont << 24 | ((h ^ (h >> 24)) & 0xFFFFFF);
    }

static TReal32 Guess(TInt aFont) { return KFonts[aFont].iPx * 0.55f; }      // a letter that is not there yet

TReal32 CGpuText::Width(TInt aFont, const TDesC& aText)
    {
    if (Shaped(aText))
        {
        TGlyph* g = Want(LineKey(aFont, aText), aText);
        return g ? Min((TInt)g->iAdv, KStripW) : aText.Length() * Guess(aFont);
        }
    TReal32 w = 0;
    for (TInt i = 0; i < aText.Length(); i++)
        {
        TGlyph* g = Letter(aFont, aText[i]);
        w += g ? g->iAdv : Guess(aFont);
        }
    return w;
    }

TInt CGpuText::Break(TInt aFont, const TDesC& aText, TReal32 aMaxW)
    {
    TBool shaped = Shaped(aText);           // no letter widths there: a fair guess per character
    TReal32 w = 0;
    TInt space = 0;
    for (TInt i = 0; i < aText.Length(); i++)
        {
        TGlyph* g = shaped ? NULL : Letter(aFont, aText[i]);
        w += g ? g->iAdv : Guess(aFont) * (shaped ? 1.1f : 1);
        if (w > aMaxW) return space ? space : Max(1, i);
        if (aText[i] == ' ') space = i + 1;
        }
    return aText.Length();
    }

void CGpuText::Add(const TGlyph& g, TReal32 aX, TReal32 aY, TReal32 aW, TReal32 aH, TReal32 aShow, const TReal32* c)
    {
    static const TInt KRx[6] = { 0, 1, 0, 1, 1, 0 }, KBy[6] = { 0, 0, 1, 0, 1, 1 };
    if (iVn + 6 > KVtx) Flush();
    for (TInt i = 0; i < 6; i++)
        {
        TGlVtx& v = iVtx[iVn++];
        v.x = aX + KRx[i] * aW; v.y = aY + KBy[i] * aH; v.w = 1;
        v.u = (g.iX + KRx[i] * aShow) / KAtlas;
        v.v = (TReal32)(g.iY + KBy[i] * g.iH) / KAtlas;
        v.r = c[0]; v.g = c[1]; v.b = c[2]; v.a = c[3];
        }
    }

void CGpuText::Flush()
    {
    if (iVn) iGl.Tris(iTex, iVtx, iVn);
    iVn = 0;
    }

void CGpuText::Draw(TInt aFont, const TDesC& aText, TReal32 aX, TReal32 aCy, TUint32 aRgb, TReal32 aAlpha,
                    TReal32 aMaxW, TInt aAlign)
    {
    if (aAlpha <= 0.004f || !aText.Length()) return;
    TReal32 c[4] = { ((aRgb >> 16) & 255) * aAlpha / 255, ((aRgb >> 8) & 255) * aAlpha / 255, (aRgb & 255) * aAlpha / 255, aAlpha };
    // whole pixels: letters stay sharp
    TReal32 y = (TReal32)(TInt)(aCy + KFonts[aFont].iPx * 0.36f + 0.5f) - Base(aFont);
    TReal32 full = Width(aFont, aText), w = aMaxW > 0 ? Min(full, aMaxW) : full;
    TReal32 x = aX - (aAlign == ECentre ? w / 2 : (aAlign == ERight ? w : 0));
    x = (TReal32)(TInt)(x + 0.5f);
    if (Shaped(aText))
        {
        TGlyph* g = Want(LineKey(aFont, aText), aText);
        if (!g) return;
        TReal32 show = Min((TReal32)g->iW, w + KPad);
        Add(*g, x - KPad, y, show, g->iH, show, c);
        Flush();
        return;
        }
    TInt n = aText.Length();
    TGlyph* dots = NULL;
    if (full > w + 0.5f)
        {
        dots = Letter(aFont, 0x2026);
        TReal32 room = w - (dots ? dots->iAdv : KFonts[aFont].iPx), t = 0;
        for (n = 0; n < aText.Length(); n++)
            {
            TGlyph* g = Letter(aFont, aText[n]);
            t += g ? g->iAdv : Guess(aFont);
            if (t > room) break;
            }
        while (n > 0 && aText[n - 1] == ' ') n--;
        }
    for (TInt i = 0; i < n; i++)
        {
        TGlyph* g = Letter(aFont, aText[i]);
        if (g && aText[i] != ' ') Add(*g, x - KPad, y, g->iW, g->iH, g->iW, c);
        x += g ? g->iAdv : Guess(aFont);
        }
    if (dots) Add(*dots, x - KPad, y, dots->iW, dots->iH, dots->iW, c);
    Flush();
    }

void CGpuText::Icon(TInt aIcon, TInt aSize, TReal32 aCx, TReal32 aCy, TUint32 aRgb, TReal32 aAlpha, TReal32 aScale)
    {
    if (aAlpha <= 0.004f) return;
    TUint32 key = KIcon | aIcon << 8 | aSize;
    TGlyph* g = Slot(key);
    if (!g || g->iState != 2)
        {
        TUint8* b = (TUint8*)User::Alloc(aSize * aSize);
        if (!b) return;
        iHost.GpuIcon(aIcon, aSize, b);
        TBool ok = Put(key, b, aSize, aSize, aSize);
        User::Free(b);
        g = Slot(key);
        if (!ok || !g) return;
        }
    TReal32 c[4] = { ((aRgb >> 16) & 255) * aAlpha / 255, ((aRgb >> 8) & 255) * aAlpha / 255, (aRgb & 255) * aAlpha / 255, aAlpha };
    TReal32 s = aSize * aScale, x = aCx - s / 2, y = aCy - s / 2;
    if (aScale == 1) { x = (TReal32)(TInt)(x + 0.5f); y = (TReal32)(TInt)(y + 0.5f); }
    Add(*g, x, y, s, s, aSize, c);
    Flush();
    }
