// flow: see flow.h
#include <eikstart.h>
#include <eikenv.h>
#include <eikbtgpc.h>
#include <avkon.hrh>
#include <hal.h>
#include <e32math.h>
#include <utf.h>
#include <sensrvchannelfinder.h>
#include <sensrvorientationsensor.h>
#include "flow.h"
#include "flowlog.h"

_LIT(KLog, "E:\\flowtest-log.txt");
_LIT(KList, "E:\\flowtest.txt");
_LIT(KThumbs, "E:\\Data\\RetroYTMN\\thumbs\\");
// Nokia Pure is the owner's private copy on the phone: never put it in the installer or the repo
// (Nokia's copyright). Without these files the phone's own font is used.
_LIT(KFontText, "E:\\Data\\RetroYTMN\\fonts\\text.ttf");
_LIT(KFontBold, "E:\\Data\\RetroYTMN\\fonts\\bold.ttf");
_LIT(KFontName, "OF Pure Text");
const TUid KUidFlow = { 0xE7A3D518 };
const TInt KTouchCompat = 0x00800000;       // full 360x640 on Belle (see the symbian-dev notes)
const TInt KKeep = 14;                      // covers kept on the GPU each side of the centre
const TUint32 KAccent = 0xF0A030;
const TReal32 KStep = 105;                  // finger travel for one cover

// ------------------------------------------------------------------ log, clock
static TInt64 gT0 = 0;
TInt64 NowUs()
    {
    static TUint32 last = 0;
    static TInt64 acc = 0;
    static TInt freq = 0, up = 1;
    TUint32 c = User::FastCounter();
    if (!freq)
        {
        if (HAL::Get(HALData::EFastCounterFrequency, freq) != KErrNone || freq <= 0) freq = 1000000;
        HAL::Get(HALData::EFastCounterCountsUp, up);
        last = c;
        }
    acc += up ? (TUint32)(c - last) : (TUint32)(last - c);
    last = c;
    return acc * 1000000 / freq;
    }

class TCut : public TDes16Overflow { void Overflow(TDes16&) {} };

void FlowLog(TRefByValue<const TDesC> aFmt, ...)
    {
    TBuf<300> t;
    t.Format(_L("%6d ms "), (TInt)((NowUs() - gT0) / 1000));
    VA_LIST l;
    VA_START(l, aFmt);
    TCut cut;
    t.AppendFormatList(aFmt, l, &cut);
    VA_END(l);
    t.Append(_L("\r\n"));
    TBuf8<600> n;
    CnvUtfConverter::ConvertFromUnicodeToUtf8(n, t);
    RFs& fs = CCoeEnv::Static()->FsSession();
    RFile f;
    TInt e = f.Open(fs, KLog, EFileWrite | EFileShareAny);
    if (e == KErrNotFound) e = f.Create(fs, KLog, EFileWrite | EFileShareAny);
    if (e != KErrNone) return;
    TInt p = 0;
    f.Seek(ESeekEnd, p);
    f.Write(n);
    f.Close();
    }

static TReal32 Mix(TReal32 a, TReal32 b, TReal32 t) { return a + (b - a) * t; }
static TReal32 Clamp01(TReal32 v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

// critically damped spring: exact for any frame time, so a slow frame never makes it jump about
static TBool Spring(TReal32& aX, TReal32& aV, TReal32 aTo, TReal32 aSpeed, TReal32 aDt, TReal32 aDone)
    {
    TReal32 y = aX - aTo;
    TReal e;
    Math::Exp(e, -aSpeed * aDt);
    TReal32 c = aV + aSpeed * y;
    aX = aTo + (y + c * aDt) * (TReal32)e;
    aV = (aV - aSpeed * c * aDt) * (TReal32)e;
    if (Abs(aX - aTo) < aDone && Abs(aV) < aDone * 10) { aX = aTo; aV = 0; return EFalse; }
    return ETrue;
    }

// ------------------------------------------------------------------ covers
// Everything slow (opening the file, decoding, looking for bars, the page colour) runs on the
// worker thread. The drawing thread only copies the finished pixels to the GPU.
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

static void DecodeL(RFs& aFs, TCoverJob& aJob, TUint32 aHash)
    {
    TFileName p(KThumbs);
    p.AppendNumFixedWidth(aHash, EHex, 8);
    p.Append(_L(".tmb"));
    CImageDecoder* dec = CImageDecoder::FileNewL(aFs, p);
    CleanupStack::PushL(dec);
    // half or quarter size is enough for pictures far above the drawn 220 px
    TSize s = dec->FrameInfo().iOverallSizeInPixels;
    while (Min(s.iWidth, s.iHeight) / 2 >= 200) { s.iWidth = (s.iWidth + 1) / 2; s.iHeight = (s.iHeight + 1) / 2; }
    CFbsBitmap* bmp = new (ELeave) CFbsBitmap;
    CleanupStack::PushL(bmp);
    User::LeaveIfError(bmp->Create(s, EColor64K));
    CDecodeWait* w = new (ELeave) CDecodeWait;
    CleanupStack::PushL(w);
    dec->Convert(&w->iStatus, *bmp);
    w->Go();
    User::LeaveIfError(w->iStatus.Int());
    aJob.iBits = (TUint16*)User::AllocL(s.iWidth * s.iHeight * 2);
    TInt stride = bmp->ScanLineLength(s.iWidth, EColor64K);
    bmp->LockHeap();
    const TUint8* src = (const TUint8*)bmp->DataAddress();
    for (TInt y = 0; y < s.iHeight; y++) Mem::Copy(aJob.iBits + y * s.iWidth, src + y * stride, s.iWidth * 2);
    bmp->UnlockHeap();
    CleanupStack::PopAndDestroy(3);
    const TUint16* d = aJob.iBits;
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
    TInt r = 0, g = 0, b = 0, n = 0;
    for (TInt y = (s.iHeight - side) / 2; y < (s.iHeight + side) / 2; y += 8)
        for (TInt x = (s.iWidth - side) / 2; x < (s.iWidth + side) / 2; x += 8, n++)
            {
            TUint16 c = d[y * s.iWidth + x];
            r += (c >> 8) & 0xF8; g += (c >> 3) & 0xFC; b += (c << 3) & 0xF8;
            }
    r /= n; g /= n; b /= n;
    // the page colour: the cover's average, with a floor and a ceiling so white text stays readable
    TInt m = Max(Max(r, g), Max(b, 1));
    TInt k = m > 110 ? 110 * 256 / m : (m < 46 ? 46 * 256 / m : 256);
    if (k > 512) k = 512;
    aJob.iTint = ((r * k >> 8) << 16) | ((g * k >> 8) << 8) | (b * k >> 8);
    aJob.iSize = s;
    aJob.iSide = side;
    }

static void WorkL(TCoverJob& aJob)
    {
    CActiveScheduler* as = new (ELeave) CActiveScheduler;
    CleanupStack::PushL(as);
    CActiveScheduler::Install(as);
    RFs fs;
    User::LeaveIfError(fs.Connect());
    CleanupClosePushL(fs);
    User::LeaveIfError(RFbsSession::Connect(fs));
    for (;;)
        {
        aJob.iGo.Wait();
        if (aJob.iQuit) break;
        TInt e = KErrNotFound;
        for (TInt i = 0; i < aJob.iHashes && e != KErrNone; i++)
            {
            TRAP(e, DecodeL(fs, aJob, aJob.iHash[i]));
            if (e != KErrNone) { User::Free(aJob.iBits); aJob.iBits = NULL; }
            }
        aJob.iUi.RequestComplete(aJob.iDone, e);
        }
    RFbsSession::Disconnect();
    CleanupStack::PopAndDestroy(2);
    }

static TInt CoverThread(TAny* aJob)
    {
    CTrapCleanup* tc = CTrapCleanup::New();
    if (!tc) return KErrNoMemory;
    TRAPD(e, WorkL(*(TCoverJob*)aJob));
    delete tc;
    return e;
    }

void CCoverLoader::StartL()
    {
    User::LeaveIfError(iJob.iGo.CreateLocal(0));
    User::LeaveIfError(iJob.iUi.Open(RThread().Id()));
    User::LeaveIfError(iThread.Create(_L("FlowCovers"), CoverThread, 0x8000, &User::Allocator(), &iJob));
    iThread.SetPriority(EPriorityLess);
    iStarted = ETrue;
    iThread.Resume();
    }

CCoverLoader::~CCoverLoader()
    {
    Cancel();                               // waits for a decode that is running
    if (iStarted)
        {
        TRequestStatus s;
        iThread.Logon(s);
        iJob.iQuit = ETrue;
        iJob.iGo.Signal();
        User::WaitForRequest(s);
        }
    iThread.Close();
    iJob.iUi.Close();
    iJob.iGo.Close();
    User::Free(iJob.iBits);
    }

void CCoverLoader::Load(CAlbum* aAlbum)
    {
    if (IsActive()) return;
    iAlbum = aAlbum;
    iJob.iHashes = aAlbum->iHashes;
    for (TInt i = 0; i < 3; i++) iJob.iHash[i] = aAlbum->iHash[i];
    iStatus = KRequestPending;
    iJob.iDone = &iStatus;
    SetActive();
    iJob.iGo.Signal();
    }

void CCoverLoader::RunL()
    {
    CAlbum& a = *iAlbum;
    if (iStatus.Int() != KErrNone) a.iFailed = ETrue;
    else
        {
        TInt64 t = NowUs();
        a.iTex = CGl2d::Texture565(iJob.iBits, iJob.iSize.iWidth, iJob.iSize.iHeight);
        a.iTw = iJob.iSize.iWidth;
        a.iTh = iJob.iSize.iHeight;
        a.iSide = iJob.iSide;
        a.iTint = iJob.iTint;
        a.iFade = 0;
        User::Free(iJob.iBits);
        iJob.iBits = NULL;
        TInt us = (TInt)(NowUs() - t);
        if (us > 8000) FlowLog(_L("slow: cover to GPU %d us"), us);
        }
    iView.CoverLoaded();
    }

// ------------------------------------------------------------------ frames
void CFrames::Kick()
    {
    if (IsActive()) return;
    iStatus = KRequestPending;
    SetActive();
    TRequestStatus* s = &iStatus;
    User::RequestComplete(s, KErrNone);
    }

void CFrames::RunL()
    {
    if (iView.Frame()) Kick();              // the buffer swap waits for the screen: this is the frame clock
    }

// ------------------------------------------------------------------ view
CFlowView* CFlowView::NewL()
    {
    CFlowView* s = new (ELeave) CFlowView;
    CleanupStack::PushL(s);
    s->ConstructL();
    CleanupStack::Pop(s);
    return s;
    }

void CFlowView::ConstructL()
    {
    CreateWindowL();
    Window().SetRequiredDisplayMode(EColor16MU);
    EnableDragEvents();
    SetExtentToWholeScreen();
    ActivateL();
    TInt64 t = NowUs();
    iGl = CGl2d::NewL(Window(), Size());
    FlowLog(_L("gl started in %d ms, %dx%d"), (TInt)((NowUs() - t) / 1000), Size().iWidth, Size().iHeight);
    iFrames = new (ELeave) CFrames(*this);
    RFs& fs = iCoeEnv->FsSession();
    iLoader = new (ELeave) CCoverLoader(*this);
    iLoader->StartL();
    TRAPD(e, ReadAlbumsL(fs));
    FlowLog(_L("albums: %d (err %d)"), iAlbums.Count(), e);
    iTextBmp = new (ELeave) CFbsBitmap;
    User::LeaveIfError(iTextBmp->Create(TSize(340, 60 + KSongs * 46), EColor64K));
    iTextDev = CFbsBitmapDevice::NewL(iTextBmp);
    User::LeaveIfError(iTextDev->CreateContext(iTextGc));
    TInt e1 = iCoeEnv->ScreenDevice()->AddFile(KFontText, iFontId[0]);
    TInt e2 = iCoeEnv->ScreenDevice()->AddFile(KFontBold, iFontId[1]);
    FlowLog(_L("Pure font: %d %d"), e1, e2);
    const TInt px[4] = { 19, 14, 16, 16 };
    for (TInt i = 0; i < 4; i++)
        {
        TFontSpec f = iCoeEnv->NormalFont()->FontSpecInTwips();
        if (e1 == KErrNone && e2 == KErrNone) f.iTypeface.iName = KFontName;
        f.iHeight = px[i];
        f.iFontStyle.SetBitmapType(EAntiAliasedGlyphBitmap);
        f.iFontStyle.SetStrokeWeight(i == 0 || i == 3 ? EStrokeWeightBold : EStrokeWeightNormal);
        User::LeaveIfError(iTextDev->GetNearestFontToDesignHeightInPixels(iFont[i], f));
        TFontSpec got = iFont[i]->FontSpecInTwips();
        FlowLog(_L("font %d: %S"), i, &got.iTypeface.iName);
        }
    iFg = ETrue;
    iTurnFade = 0;
    iPos = iTarget = iAlbums.Count() > 6 ? 5 : 0;
    Layout();
    TRAP(e, StartSensorL());
    FlowLog(_L("orientation sensor err %d"), e);
    iFrames->Kick();
    }

CFlowView::~CFlowView()
    {
    if (iSensor) { iSensor->StopDataListening(); iSensor->CloseChannel(); delete iSensor; }
    delete iFrames;
    delete iLoader;
    if (iTextDev) for (TInt i = 0; i < 4; i++) if (iFont[i]) iTextDev->ReleaseFont(iFont[i]);
    for (TInt i = 0; i < 2; i++) if (iFontId[i]) iCoeEnv->ScreenDevice()->RemoveFile(iFontId[i]);
    delete iTextGc;
    delete iTextDev;
    delete iTextBmp;
    delete iGl;                             // the textures go with the context
    iAlbums.ResetAndDestroy();
    iAlbums.Close();
    }

static HBufC* Utf16L(const TDesC8& a)
    {
    HBufC* h = HBufC::NewL(a.Length() + 1);
    TPtr p = h->Des();
    CnvUtfConverter::ConvertToUnicodeFromUtf8(p, a);
    return h;
    }

void CFlowView::ReadAlbumsL(RFs& aFs)
    {
    RFile f;
    User::LeaveIfError(f.Open(aFs, KList, EFileRead | EFileShareAny));
    CleanupClosePushL(f);
    TInt size = 0;
    User::LeaveIfError(f.Size(size));
    HBufC8* h = HBufC8::NewLC(size);
    TPtr8 all = h->Des();
    User::LeaveIfError(f.Read(all));
    TPtrC8 rest(all);
    while (rest.Length())
        {
        TInt nl = rest.Locate('\n');
        TPtrC8 line = nl < 0 ? rest : rest.Left(nl);
        rest.Set(nl < 0 ? TPtrC8() : rest.Mid(nl + 1));
        CAlbum* a = new (ELeave) CAlbum;
        CleanupStack::PushL(a);
        a->iTint = 0x2A2A2E;
        for (TInt col = 0; line.Length() && col < 3 + KSongs; col++)
            {
            TInt tab = line.Locate('\t');
            TPtrC8 v = tab < 0 ? line : line.Left(tab);
            line.Set(tab < 0 ? TPtrC8() : line.Mid(tab + 1));
            if (col == 0)
                for (; v.Length() >= 8 && a->iHashes < 3; v.Set(v.Length() > 9 ? v.Mid(9) : TPtrC8()))
                    {
                    TLex8 lex(v.Left(8));
                    if (lex.Val(a->iHash[a->iHashes], EHex) == KErrNone) a->iHashes++;
                    }
            else if (col == 1) a->iTitle = Utf16L(v);
            else if (col == 2) a->iArtist = Utf16L(v);
            else a->iSong[col - 3] = Utf16L(v);
            }
        if (a->iTitle && a->iArtist) { iAlbums.AppendL(a); CleanupStack::Pop(a); }
        else CleanupStack::PopAndDestroy(a);
        }
    CleanupStack::PopAndDestroy(2);
    }

void CFlowView::Layout()
    {
    TReal32 w = iGl->W(), h = iGl->H();
    if (h > w) { iCx = w / 2; iCy = 181; iSize = 180; iAs = 225; iAx = (w - iAs) / 2; iAy = 21; }
    else { iCx = w / 2; iCy = 166; iSize = 188; iAs = 218; iAx = 40; iAy = 21; }
    }

// ---- drawing
// one cover face (or its reflection) as a quad whose left and right edges have their own depth
void CFlowView::Face(CAlbum& aA, const TReal32* aX, const TReal32* aSc, TReal32 aTop, TReal32 aBottom, TReal32 aLight, TBool aMirror)
    {
    TReal32 fade = aA.iTex ? aA.iFade : 0;
    for (TInt pass = fade >= 1 ? 1 : 0; pass < 2; pass++)
        {
        // pass 0: the grey card under a picture that is still fading in
        if (pass == 1 && !aA.iTex) break;
        TReal32 lum = pass ? aLight * fade : aLight * 0.21f, al = pass ? fade : 1;
        if (pass)
            {
            TReal32 su, sv, ou;
            aA.CropOf(su, sv, ou);
            iGl->Crop(su, aMirror ? -sv : sv, ou, aMirror ? (1 + sv) / 2 : (1 - sv) / 2);
            }
        else iGl->Crop(1, 1, 0, 0);
        TGlVtx v[4];
        for (TInt i = 0; i < 4; i++)
            {
            TInt rx = i & 1, by = i >> 1;
            TReal32 c = aMirror ? (by ? 0 : lum * 0.34f) : lum;
            v[i].x = aX[rx];
            v[i].y = iCy + (by ? aBottom : aTop) * aSc[rx];
            v[i].w = 1 / aSc[rx];
            v[i].u = rx; v[i].v = by;
            v[i].r = v[i].g = v[i].b = c;
            v[i].a = al;
            }
        iGl->Quad(pass ? aA.iTex : iGl->White(), v, iSize, aBottom - aTop, 0, 1.4f);
        }
    }

// a cover aD places from the centre. The numbers are read off Overflow: side covers turn 65 degrees,
// their inner edge meets the centre cover, the next ones follow 42 px apart (for a 180 px cover).
void CFlowView::Cover(TInt aI, TReal32 aD, TReal32 aOpen)
    {
    CAlbum& a = *iAlbums[aI];
    TReal32 k = iSize / 180, t = aD < -1 ? -1 : (aD > 1 ? 1 : aD), at = Abs(t);
    TReal32 xc = (t * 142 + (aD - t) * 42) * k, zc = at * 136 * k;
    TReal sn, cs;
    Math::Sin(sn, t * 1.134);
    Math::Cos(cs, t * 1.134);
    TReal32 half = iSize / 2, x[2], sc[2];
    for (TInt i = 0; i < 2; i++)
        {
        TReal32 u = i ? half : -half;
        sc[i] = 1356 * k / (1356 * k + zc - u * (TReal32)sn);
        x[i] = iCx + (xc + u * (TReal32)cs) * sc[i];
        }
    if (x[1] < -4 || x[0] > iGl->W() + 4) return;
    TReal32 far = Abs(aD) - 1;
    TReal32 light = 1 - 0.42f * at - (far > 0 ? Min(far * 0.05f, (TReal32)0.35) : 0);
    light *= (1 - aOpen) * iTurnFade;
    if (at < 0.5f) light *= 1 - 0.18f * iPress;
    Face(a, x, sc, half + 1, half + 1 + iSize * 0.42f, light, ETrue);
    Face(a, x, sc, -half, half, light, EFalse);
    }

void CFlowView::FlatCover(CAlbum& aA, TReal32 x, TReal32 y, TReal32 s, TReal32 aR)
    {
    if (!aA.iTex || aA.iFade < 1) iGl->Rect(iGl->White(), x, y, s, s, 0x36363A, 0x36363A, iTurnFade, aR, 1.4f);
    if (aA.iTex)
        {
        TReal32 uv[4];
        aA.CropOf(uv[0], uv[1], uv[2]);
        uv[3] = (1 - uv[1]) / 2;
        iGl->Rect(aA.iTex, x, y, s, s, 0xFFFFFF, 0xFFFFFF, aA.iFade * iTurnFade, aR, 1.4f, uv);
        }
    }

void CFlowView::MakeTextL(CAlbum& aA, TInt aKind)
    {
    TBool land = iGl->W() > iGl->H();
    CFbsBitGc& gc = *iTextGc;
    gc.SetPenStyle(CGraphicsContext::ENullPen);
    gc.SetBrushStyle(CGraphicsContext::ESolidBrush);
    gc.SetBrushColor(KRgbBlack);
    TInt w = iTextBmp->SizeInPixels().iWidth;
    gc.DrawRect(TRect(iTextBmp->SizeInPixels()));
    gc.SetBrushStyle(CGraphicsContext::ENullBrush);
    gc.SetPenStyle(CGraphicsContext::ESolidPen);
    TBool centre = aKind == 1 || land;
    const TDesC* line[2] = { aA.iTitle, aA.iArtist };
    TInt y = 20, tw = centre ? w : 285;
    for (TInt i = 0; i < 2; i++)
        {
        TBuf<128> t(line[i]->Left(120));
        if (iFont[i]->TextWidthInPixels(t) > tw)
            {
            t.SetLength(Max(0, iFont[i]->TextCount(t, tw - 14)));
            t.TrimRight();
            t.Append(TChar(0x2026));
            }
        gc.UseFont(iFont[i]);
        gc.SetPenColor(i == 0 ? KRgbWhite : (aKind == 1 ? TRgb(0xF0, 0xA0, 0x30) : TRgb(0x9C, 0x9C, 0x9C)));
        gc.DrawText(t, TPoint(centre ? (w - iFont[i]->TextWidthInPixels(t)) / 2 : 3, y));
        y += 21;
        }
    // songs from y = 60
    if (aKind == 1 || !land)
        for (TInt i = 0; i < KSongs && aA.iSong[i]; i++)
            {
            TInt by = 60 + i * 46;
            TBuf<8> num;
            num.Num(i + 1);
            gc.UseFont(iFont[1]);
            gc.SetPenColor(TRgb(0x78, 0x78, 0x78));
            gc.DrawText(num, TPoint(3, by + 28));
            TBuf<128> t(aA.iSong[i]->Left(120));
            TInt room = w - 36;
            if (iFont[2]->TextWidthInPixels(t) > room)
                {
                t.SetLength(Max(0, iFont[2]->TextCount(t, room - 14)));
                t.TrimRight();
                t.Append(TChar(0x2026));
                }
            gc.UseFont(iFont[2]);
            gc.SetPenColor(TRgb(0xF2, 0xF2, 0xF2));
            gc.DrawText(t, TPoint(32, by + 28));
            gc.SetPenColor(TRgb(0x2A, 0x2A, 0x2A));
            gc.DrawLine(TPoint(0, by + 45), TPoint(w, by + 45));
            }
    gc.DiscardFont();
    TInt rows = 0;
    if (aKind == 1 || !land) while (rows < KSongs && aA.iSong[rows]) rows++;
    aA.iTextH = 60 + rows * 46;
    iTextBmp->LockHeap();
    aA.iText[aKind] = CGl2d::Texture565((const TUint16*)iTextBmp->DataAddress(), w, aA.iTextH);
    iTextBmp->UnlockHeap();
    }

void CFlowView::TextBlock(CAlbum& aA, TInt aKind, TReal32 aAlpha, TReal32 aDy)
    {
    if (!aA.iText[aKind] || aAlpha <= 0.004f) return;
    TBool land = iGl->W() > iGl->H();
    TReal32 bw = 340, bh = land && aKind == 0 ? 60 : aA.iTextH, x, y, sy, sx;
    // the picture holds two parts: names (0..56) and songs (below)
    if (aKind == 0) { x = land ? (iGl->W() - bw) / 2 : 15; y = land ? 288 : 14; sx = x; sy = 318; }
    else if (land) { x = iAx + iAs / 2 - bw / 2; y = 252; sx = 300; sy = 14; }
    else { x = 10; y = 262; sx = 10; sy = 324; }
    aAlpha *= iTurnFade;
    // a long name would run into the songs beside it: cut to the column
    TReal32 cut = aKind == 1 && land ? (bw - 260) / 2 : 0;
    TReal32 uv[4];
    uv[0] = (bw - 2 * cut) / bw; uv[1] = 56 / bh; uv[2] = cut / bw; uv[3] = 0;
    iGl->Rect(aA.iText[aKind], x + cut, y + aDy, bw - 2 * cut, 56, 0xFFFFFF, 0xFFFFFF, aAlpha, 0, 0.01f, uv, ETrue);
    if ((aKind == 0 && land) || bh <= 60) return;
    uv[0] = 1; uv[1] = (bh - 56) / bh; uv[2] = 0; uv[3] = 56 / bh;
    iGl->Rect(aA.iText[aKind], sx, sy + aDy, bw, bh - 56, 0xFFFFFF, 0xFFFFFF, aAlpha, 0, 0.01f, uv, ETrue);
    }

TInt CFlowView::Near() const
    {
    TInt n = (TInt)(iPos + 0.5f);
    return Max(0, Min(iAlbums.Count() - 1, n));
    }

TBool CFlowView::Frame()
    {
    if (!iFg || !iGl || !iAlbums.Count()) { iLast = 0; return EFalse; }
    TInt64 now = NowUs();
    TReal32 dt = iLast ? (TReal32)(TInt)(now - iLast) / 1000000 : 0.016f;
    if (dt > 0.05f) dt = 0.05f;             // after a pause: no leap
    iLast = now;
    TBool moving = EFalse;
    if (!iDrag && Spring(iPos, iVel, iTarget, 9.5f, dt, 0.0008f)) moving = ETrue;
    if (Spring(iOpen, iOpenVel, iOpenTo, 13, dt, 0.0015f)) moving = ETrue;
    TReal32 pt = iPressed ? 1 : 0;
    if (iPress != pt) { iPress += (pt - iPress) * Min((TReal32)1, dt * 18); if (Abs(iPress - pt) < 0.02f) iPress = pt; moving = ETrue; }
    if (iWantTurn != iTurn)
        {
        iTurnFade -= dt * 9;                // out, turn, in
        if (iTurnFade <= 0) { iTurnFade = 0; iTurn = iWantTurn; iGl->SetTurn(iTurn); Layout(); }
        moving = ETrue;
        }
    else if (iTurnFade < 1) { iTurnFade = Min((TReal32)1, iTurnFade + dt * 5); moving = ETrue; }

    TInt n = iAlbums.Count(), mid = Near();
    TReal32 open = Clamp01(iOpen);
    iGl->Begin();
    // back to front: the far covers first, the centre one last
    for (TInt r = 9; r >= 0; r--)
        for (TInt s = -1; s <= 1; s += 2)
            {
            TInt i = mid + r * s;
            if ((r == 0 && s > 0) || i < 0 || i >= n) continue;
            CAlbum& a = *iAlbums[i];
            if (a.iTex && a.iFade < 1) { a.iFade = Min((TReal32)1, a.iFade + dt * 5); moving = ETrue; }
            if (r == 0 && open > 0) continue;           // drawn below, on its way to the album page
            Cover(i, i - iPos, open);
            }
    CAlbum& a = *iAlbums[mid];
    if (open > 0)
        {
        // the cover's own colour from the top, fading to black
        iGl->Rect(iGl->White(), 0, 0, iGl->W(), iGl->H() * 0.72f, a.iTint, 0, open * iTurnFade, 0, 0.01f);
        TReal32 s = Mix(iSize, iAs, open), x = Mix(iCx - iSize / 2, iAx, open), y = Mix(iCy - iSize / 2, iAy, open);
        iGl->Shadow(x, y + 5 * open, s, s, 22, 0.62f * open * iTurnFade);
        FlatCover(a, x, y, s, 9 * open);
        }
    TReal32 off = Abs(iPos - mid);
    TReal32 show = Clamp01(1 - off * 2.4f);     // names and songs fade out between two covers
    TextBlock(a, 0, show * Clamp01(1 - open * 2.2f), 0);
    TextBlock(a, 1, Clamp01(open * 1.8f - 0.8f), 18 * (1 - open));
    TInt64 drawn = NowUs() - now;
    TInt e = iGl->End();
    if (e != KErrNone) { FlowLog(_L("swap failed 0x%x"), e); return EFalse; }
    Upkeep();
    TBool more = moving || iDrag;
    Stats(now, drawn, more);
    if (!more) iLast = 0;
    return more;
    }

// at most one slow job a frame, the nearest covers first, so it never piles up in one frame
void CFlowView::Upkeep()
    {
    // text while moving only for the cover it is heading to; covers while moving only when the
    // screen would show empty ones
    TInt n = iAlbums.Count();
    TBool fast = iDrag || Abs(iVel) > 0.6f;
    TInt mid = fast && !iDrag ? (TInt)(iTarget + 0.5f) : Near();
    for (TInt r = 0; r <= (fast ? 0 : 2); r++)
        for (TInt s = -1; s <= 1; s += 2)
            {
            TInt i = mid + r * s;
            if (i < 0 || i >= n || (r == 0 && s > 0)) continue;
            CAlbum& a = *iAlbums[i];
            TInt land = iTurn ? 1 : 0;
            if (a.iTextTurn != land)
                {
                for (TInt k = 0; k < 2; k++) if (a.iText[k]) { glDeleteTextures(1, &a.iText[k]); a.iText[k] = 0; }
                a.iTextTurn = land;
                }
            TInt kind = !a.iText[0] ? 0 : (r == 0 && !a.iText[1] ? 1 : -1);
            if (kind >= 0)
                {
                TInt64 t = NowUs();
                TRAP_IGNORE(MakeTextL(a, kind));
                TInt us = (TInt)(NowUs() - t);
                if (us > 8000) FlowLog(_L("slow: text %d us"), us);
                iFrames->Kick();
                return;
                }
            }
    for (TInt i = 0; i < n; i++)
        {
        CAlbum& a = *iAlbums[i];
        TInt d = Abs(i - mid);
        if (d > KKeep && a.iTex) { glDeleteTextures(1, &a.iTex); a.iTex = 0; return; }
        if (d > 4)
            for (TInt k = 0; k < 2; k++) if (a.iText[k]) { glDeleteTextures(1, &a.iText[k]); a.iText[k] = 0; }
        }
    if (iLoader->IsActive()) return;
    for (TInt r = 0; r <= (fast ? 3 : KKeep - 2); r++)
        for (TInt s = -1; s <= 1; s += 2)
            {
            TInt i = mid + r * s;
            if (i < 0 || i >= n) continue;
            CAlbum& a = *iAlbums[i];
            if (!a.iTex && !a.iFailed) { iLoader->Load(&a); return; }
            }
    }

void CFlowView::CoverLoaded() { iFrames->Kick(); }

void CFlowView::Stats(TInt64 aNow, TInt64 aDrawUs, TBool aMoving)
    {
    static TInt64 last = 0;
    if (iStN) { TInt64 gap = aNow - last; if (gap > iStWorst) iStWorst = gap; if (gap > 25000) iStSlow++; }
    else { iStStart = aNow; iStWorst = iStDraw = iStDrawWorst = 0; iStSlow = 0; }
    last = aNow;
    iStN++;
    iStDraw += aDrawUs;
    if (aDrawUs > iStDrawWorst) iStDrawWorst = aDrawUs;
    if (aMoving && iStN < 600) return;
    if (iStN > 10)
        {
        TInt ms = (TInt)((aNow - iStStart) / 1000);
        FlowLog(_L("move: %d frames in %d ms = %d fps, worst gap %d ms, over 25 ms %d, draw avg %d us worst %d us, at %d"),
            iStN, ms, ms ? (iStN - 1) * 1000 / ms : 0, (TInt)(iStWorst / 1000), iStSlow, (TInt)(iStDraw / iStN),
            (TInt)iStDrawWorst, Near());
        }
    iStN = 0;
    }

// ---- touch
void CFlowView::HandlePointerEventL(const TPointerEvent& aEvent)
    {
    if (!iGl) return;
    TPoint p = iGl->ToLayout(aEvent.iPosition);
    TInt64 now = NowUs();
    switch (aEvent.iType)
        {
    case TPointerEvent::EButton1Down:
        iDown = ETrue;
        iDrag = EFalse;
        iDownPt = p;
        iDownPos = iPos;
        iTrail = 0;
        iVel = 0;
        if (iOpenTo == 0) iTarget = iPos;       // a finger stops a moving flow at once
        iPressed = iOpenTo == 0 && Abs(p.iX - (TInt)iCx) < iSize / 2 && Abs(p.iY - (TInt)iCy) < iSize / 2;
        break;
    case TPointerEvent::EDrag:
        if (!iDown || iOpenTo != 0) break;
        if (!iDrag && Abs(p.iX - iDownPt.iX) > 8)
            {
            iDrag = ETrue;
            iPressed = EFalse;
            iDownPt = p;                        // no jump when the drag starts
            iDownPos = iPos;
            }
        if (iDrag)
            {
            TReal32 v = iDownPos - (p.iX - iDownPt.iX) / KStep, mx = iAlbums.Count() - 1;
            if (v < 0) v *= 0.35f;              // rubber band at the ends
            if (v > mx) v = mx + (v - mx) * 0.35f;
            iPos = v;
            if (iTrail == 6) { for (TInt i = 1; i < 6; i++) { iTrailT[i - 1] = iTrailT[i]; iTrailX[i - 1] = iTrailX[i]; } iTrail = 5; }
            iTrailT[iTrail] = now;
            iTrailX[iTrail++] = p.iX;
            }
        break;
    case TPointerEvent::EButton1Up:
        if (!iDown) break;
        iDown = EFalse;
        iPressed = EFalse;
        if (iDrag)
            {
            iDrag = EFalse;
            TReal32 v = 0;
            // speed over the last 120 ms; a finger that rested before lifting throws nothing
            TInt i = 0;
            while (i < iTrail && now - iTrailT[i] > 120000) i++;
            if (i < iTrail - 1 && iTrailT[iTrail - 1] > iTrailT[i])
                v = -(iTrailX[iTrail - 1] - iTrailX[i]) / KStep * 1000000 / (TInt)(iTrailT[iTrail - 1] - iTrailT[i]);
            iVel = v;
            TReal32 to = iPos + v * 0.30f;
            to = to < 0 ? 0 : to;
            iTarget = Min((TReal32)(iAlbums.Count() - 1), (TReal32)(TInt)(to + 0.5f));
            }
        else if (iOpenTo != 0) { if (p.iX < 70 && p.iY < 70) Back(); }
        else
            {
            TInt mid = Near();
            iTarget = mid;
            TReal32 dx = p.iX - iCx;
            if (Abs(p.iY - (TInt)iCy) < iSize / 2)
                {
                if (Abs(dx) < iSize / 2) iOpenTo = 1;
                else
                    {
                    TInt k = 1 + (TInt)((Abs(dx) - iSize / 2 - 80) / 39 + 0.99f);
                    iTarget = Max(0, Min(iAlbums.Count() - 1, mid + (dx > 0 ? Max(k, 1) : -Max(k, 1))));
                    }
                }
            }
        break;
    default:
        break;
        }
    iFrames->Kick();
    }

TBool CFlowView::Back()
    {
    if (iOpenTo == 0) return EFalse;
    iOpenTo = 0;
    iFrames->Kick();
    return ETrue;
    }

void CFlowView::SetForeground(TBool aOn)
    {
    iFg = aOn;
    iLast = 0;
    if (aOn) iFrames->Kick();
    }

// ---- turning
void CFlowView::StartSensorL()
    {
    CSensrvChannelFinder* f = CSensrvChannelFinder::NewLC();
    RSensrvChannelInfoList list;
    CleanupClosePushL(list);
    TSensrvChannelInfo want;
    want.iChannelType = KSensrvChannelTypeIdOrientationData;
    f->FindChannelsL(list, want);
    if (!list.Count()) User::Leave(KErrNotFound);
    iSensor = CSensrvChannel::NewL(list[0]);
    iSensor->OpenChannelL();
    iSensor->StartDataListeningL(this, 1, 1, 0);
    CleanupStack::PopAndDestroy(2);
    }

void CFlowView::DataReceived(CSensrvChannel& aChannel, TInt aCount, TInt)
    {
    TInt turn = iWantTurn;
    for (TInt i = 0; i < aCount; i++)
        {
        TSensrvOrientationData d;
        TPckg<TSensrvOrientationData> p(d);
        if (aChannel.GetData(p) != KErrNone) break;
        // lying flat says nothing about how it is held: the screen stays as it is
        if (d.iDeviceOrientation == TSensrvOrientationData::EOrientationDisplayUp) turn = 0;
        else if (d.iDeviceOrientation == TSensrvOrientationData::EOrientationDisplayRightUp) turn = 1;
        else if (d.iDeviceOrientation == TSensrvOrientationData::EOrientationDisplayLeftUp) turn = 2;
        }
    if (turn == iWantTurn) return;
    FlowLog(_L("turned to %d"), turn);
    iWantTurn = turn;
    iDown = iDrag = iPressed = EFalse;
    iFrames->Kick();
    }

// ------------------------------------------------------------------ app
class CFlowUi : public CAknAppUi
    {
public:
    void ConstructL()
        {
        BaseConstructL(EAknEnableSkin | EAppOrientationPortrait | KTouchCompat);
        gT0 = NowUs();
        iEikonEnv->FsSession().Delete(KLog);
        FlowLog(_L("flow test 0.1.3"));
        if (Cba()) Cba()->MakeVisible(EFalse);
        TRAPD(e, iView = CFlowView::NewL());
        if (e != KErrNone) { FlowLog(_L("start failed %d"), e); User::Leave(e); }
        AddToStackL(iView);
        }
    ~CFlowUi() { if (iView) RemoveFromStack(iView); delete iView; }
private:
    void HandleCommandL(TInt aC) { if (aC == EEikCmdExit || aC == EAknSoftkeyExit) Exit(); }
    void HandleForegroundEventL(TBool aFg)
        {
        CAknAppUi::HandleForegroundEventL(aFg);
        if (iView) iView->SetForeground(aFg);
        }
    CFlowView* iView;
    };
class CFlowDoc : public CAknDocument
    {
public:
    CFlowDoc(CEikApplication& a) : CAknDocument(a) {}
    CEikAppUi* CreateAppUiL() { return new (ELeave) CFlowUi; }
    };
class CFlowApp : public CAknApplication
    {
    CApaDocument* CreateDocumentL() { return new (ELeave) CFlowDoc(*this); }
    TUid AppDllUid() const { return KUidFlow; }
    };
LOCAL_C CApaApplication* NewApplication() { return new CFlowApp; }
GLDEF_C TInt E32Main() { return EikStart::RunApplication(NewApplication); }
