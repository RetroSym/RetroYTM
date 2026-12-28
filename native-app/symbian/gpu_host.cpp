// gpu_host: see gpu_host.h
#include <e32math.h>
#include <imageconversion.h>
#include <eikenv.h>
#include <aknappui.h>
#include "gpu_host.h"
#include <centralrepository.h>
#include "ui_view.h"
#include "ui_eq.h"
#include "ui_page.h"
#include "ui_log.h"
#include "localscan.h"
#include "thumbs.h"
#include "settings.h"

_LIT(KDll, "retroytmgl.dll");
_LIT(KNoAlbum, "Singles");
_LIT(KVarious, "Various artists");
_LIT(KThisPhone, "This phone");
_LIT(KNoArtist, "Unknown artist");

CGpuHost* CGpuHost::NewL(CUiView& aView, MUiModel& aModel, RFs& aFs)
    {
    CGpuHost* s = new (ELeave) CGpuHost(aView, aModel, aFs);
    CleanupStack::PushL(s);
    s->iLostCb = new (ELeave) CAsyncCallBack(TCallBack(LostCb, s), CActive::EPriorityStandard);
    CleanupStack::Pop(s);
    return s;
    }

static const TUid KSensorSettings = { 0x10282DF0 };

// The phone's own auto-rotate choice (Settings: Sensor settings). The keys are private to the phone's
// software, read off a Nokia 808: 1 = the motion sensor is used at all, 3 = what for, 4 of it: the display.
class CTurnLock : public CActive
    {
public:
    static CTurnLock* NewL(CGpuHost& aHost)
        {
        CTurnLock* l = new (ELeave) CTurnLock(aHost);
        CleanupStack::PushL(l);
        l->iRep = CRepository::NewL(KSensorSettings);
        l->Ask();
        CleanupStack::Pop(l);
        return l;
        }
    ~CTurnLock() { Cancel(); delete iRep; }
    TBool iOn;
private:
    CTurnLock(CGpuHost& aHost) : CActive(EPriorityStandard), iHost(aHost) { CActiveScheduler::Add(this); }
    void Ask()
        {
        iStatus = KRequestPending;
        if (iRep->NotifyRequest(0, 0, iStatus) == KErrNone) SetActive();
        TInt used = 1, what = 4;
        iRep->Get(1, used);
        iRep->Get(3, what);
        iOn = !used || !(what & 4);
        UiLog(_L("auto-rotate of the phone: %d (%d, %d)"), !iOn, used, what);
        }
    void RunL()
        {
        if (iStatus.Int() < 0) return;
        Ask();
        if (iHost.Ui()) iHost.Ui()->TurnLockChanged();
        }
    void DoCancel() { iRep->NotifyCancelAll(); }
    CGpuHost& iHost;
    CRepository* iRep;
    };

TBool CGpuHost::GpuTurnLocked() { return iLock && iLock->iOn; }

CGpuHost::~CGpuHost()
    {
    Stop();
    delete iLock;
    delete iLostCb;
    if (iLoaded) iLib.Close();
    ResetSongs();
    iAlbums.Close();
    iHrAlbums.Close();
    iHome.Close();
    }

void CGpuHost::StartL(const TRect& aRect)
    {
    if (iUi) return;
    // shortcut: laid out for 360 x 640 (and turned by Settings: 640 x 360) only, other screens keep
    // the processor-drawn pages until their layout is made
    TSize s = CCoeEnv::Static()->ScreenDevice()->SizeInPixels();
    if (Min(s.iWidth, s.iHeight) != 360 || Max(s.iWidth, s.iHeight) != 640) User::Leave(KErrNotSupported);
    if (!iLoaded)
        {
        User::LeaveIfError(iLib.Load(KDll));
        iLoaded = ETrue;
        }
    TGpuUiNewL make = (TGpuUiNewL)iLib.Lookup(1);
    if (!make) User::Leave(KErrNotFound);
    if (!iLock) { TRAPD(e, iLock = CTurnLock::NewL(*this)); if (e != KErrNone) UiLog(_L("auto-rotate: no setting %d"), e); }
    iUi = make(*this, aRect);
    }

void CGpuHost::Stop()
    {
    if (iUi) iUi->Release();
    iUi = NULL;
    }

// ------------------------------------------------------------------ albums
// one entry per album name, as the library's albums list counts them (CRealModel::LocGroupsL compares
// the same way); the songs without an album make one entry per artist
TInt CGpuHost::AlbumOrder(const CSong& a, const CSong& b)
    {
    TInt c = (a.iAlbum->Length() == 0) - (b.iAlbum->Length() == 0);
    if (!c) c = a.iAlbum->CompareC(*b.iAlbum);
    if (!c && !a.iAlbum->Length()) c = a.iArtist->CompareC(*b.iArtist);
    return c;
    }

// AlbumOrder's keys with the plain compare: the same names end up side by side
TInt CGpuHost::RawOrder(const CSong& a, const CSong& b)
    {
    TInt c = (a.iAlbum->Length() == 0) - (b.iAlbum->Length() == 0);
    if (!c) c = a.iAlbum->Compare(*b.iAlbum);
    if (!c && !a.iAlbum->Length()) c = a.iArtist->Compare(*b.iArtist);
    return c;
    }

// CompareC is slow (sorting 584 songs with it took 0.9 s): it orders one song of each album, the
// others take that place
void CGpuHost::RankL()
    {
    iSongs.Sort(TLinearOrder<CSong>(RawOrder));
    RPointerArray<CSong> heads;             // not owned
    CleanupClosePushL(heads);
    for (TInt i = 0; i < iSongs.Count(); i++)
        if (!i || RawOrder(*iSongs[i - 1], *iSongs[i])) heads.AppendL(iSongs[i]);
    heads.Sort(TLinearOrder<CSong>(AlbumOrder));
    for (TInt i = 0; i < heads.Count(); i++)
        heads[i]->iRank = i && AlbumOrder(*heads[i - 1], *heads[i]) == 0 ? heads[i - 1]->iRank : i;
    CleanupStack::PopAndDestroy(&heads);
    // iSongs is still in RawOrder: an album's head comes before its other songs
    for (TInt i = 1; i < iSongs.Count(); i++)
        if (RawOrder(*iSongs[i - 1], *iSongs[i]) == 0) iSongs[i]->iRank = iSongs[i - 1]->iRank;
    }

TInt CGpuHost::Order(const CSong& a, const CSong& b)
    {
    TInt c = a.iRank - b.iRank;
    return c ? c : a.iTitle->CompareF(*b.iTitle);
    }

TInt CGpuHost::FlowOrder(const TAlbum& a, const TAlbum& b)
    {
    TInt c = (a.iArtist.Length() == 0) - (b.iArtist.Length() == 0);     // no artist: last
    if (!c) c = a.iArtist.CompareF(b.iArtist);
    return c ? c : a.iTitle.CompareF(b.iTitle);
    }

static HBufC* CopyL(const HBufC* aText) { return aText ? aText->AllocL() : HBufC::NewL(0); }

void CGpuHost::ResetSongs()
    {
    iAlbums.Reset();
    iHrAlbums.Reset();
    iHrSongs.Reset();
    iSongs.ResetAndDestroy();
    }

void CGpuHost::GroupL(CLocalScan& aScan)
    {
    ResetSongs();
    for (TInt i = 0; i < aScan.Count(); i++)
        {
        const CLocalSong& l = aScan.At(i);
        CSong* s = new (ELeave) CSong;
        CleanupStack::PushL(s);
        s->iTitle = CopyL(l.iTitle);
        s->iArtist = CopyL(l.iArtist);
        s->iAlbum = CopyL(l.iAlbum);
        s->iId.Copy(l.iId);
        s->iHires = l.HiRes();
        if (l.iKbps > 0) s->iSecs = l.iSize / (l.iKbps * 125);
        iSongs.AppendL(s);
        CleanupStack::Pop(s);
        }
    RankL();
    iSongs.Sort(TLinearOrder<CSong>(Order));
    for (TInt i = 0; i < iSongs.Count(); i++) if (iSongs[i]->iHires) iHrSongs.AppendL(iSongs[i]);
    AlbumsL(iSongs, iAlbums, EFalse);
    AlbumsL(iHrSongs, iHrAlbums, ETrue);
    }

// aSongs: in Order. aSplit: a mix (one album name, many artists) makes one entry per song
void CGpuHost::AlbumsL(const RPointerArray<CSong>& aSongs, RArray<TAlbum>& aOut, TBool aSplit)
    {
    for (TInt i = 0; i < aSongs.Count(); i++)
        {
        if (i && aSongs[i - 1]->iRank == aSongs[i]->iRank) { aOut[aOut.Count() - 1].iCount++; continue; }
        TAlbum a;
        a.iFirst = i; a.iCount = 1;
        a.iTitle.Set(*aSongs[i]->iAlbum);
        aOut.AppendL(a);
        }
    // whose album: the artist of at least half of its songs
    for (TInt k = 0; k < aOut.Count(); k++)
        {
        TAlbum& a = aOut[k];
        TInt best = 0, at = a.iFirst;
        for (TInt i = a.iFirst; i < a.iFirst + a.iCount && best * 2 < a.iCount; i++)
            {
            TInt n = 0;
            for (TInt j = i; j < a.iFirst + a.iCount; j++) if (aSongs[i]->iArtist->CompareF(*aSongs[j]->iArtist) == 0) n++;
            if (n > best) { best = n; at = i; }
            }
        a.iArtist.Set(best * 2 >= a.iCount ? TPtrC(*aSongs[at]->iArtist) : TPtrC(KVarious));
        }
    for (TInt k = aSplit ? aOut.Count() - 1 : -1; k >= 0; k--)
        {
        TAlbum a = aOut[k];
        if (a.iCount < 2 || a.iArtist != KVarious) continue;
        aOut.Remove(k);
        for (TInt i = a.iFirst; i < a.iFirst + a.iCount; i++)
            {
            TAlbum s;
            s.iFirst = i; s.iCount = 1;
            s.iTitle.Set(*aSongs[i]->iTitle);
            s.iArtist.Set(*aSongs[i]->iArtist);
            aOut.AppendL(s);
            }
        }
    aOut.Sort(TLinearOrder<TAlbum>(FlowOrder));
    }

TBool CGpuHost::LibraryChanged()
    {
    CLocalScan* ls = iModel.LocalMusic();
    if (!ls || ls->Scanning() || ls->Gen() == iGen) return EFalse;
    TUiPerf perf("album groups", ls->Count());
    iGen = ls->Gen();
    TRAPD(e, GroupL(*ls));
    if (e != KErrNone) ResetSongs();
    if (!iHrSongs.Count()) iHiresOn = EFalse;
    UiLog(_L("gpu: %d albums of %d songs, hi-res %d of %d (%d)"), iAlbums.Count(), iSongs.Count(),
          iHrAlbums.Count(), iHrSongs.Count(), e);
    if (iUi) iUi->AlbumsChanged();
    return ETrue;
    }

void CGpuHost::HomeChanged()
    {
    const CUiShelf* was = iSource ? iHome[iSource - 1] : NULL;
    iHome.Reset();
    iSource = 0;
    const RPointerArray<CUiShelf>* sh = NULL;
    iOnline = !iModel.Setting(ESetOfflineMode);
    if (iOnline && iModel.Feed(EFeedHome, sh) == ELoadOk && sh)
        for (TInt i = 0; i < sh->Count(); i++)
            {
            CUiShelf* s = (*sh)[i];
            if (s->iItems.Count() < 3 || s->iItems[0]->iKind == EKindMood || !s->iTitle->Length()) continue;
            if (iHome.Append(s) == KErrNone && s == was) iSource = iHome.Count();
            }
    if (!iSource && iHome.Count()) iSource = 1;
    if (iUi) iUi->AlbumsChanged();
    }

const TDesC& CGpuHost::GpuSourceName(TInt aSource)
    {
    return aSource > 0 && aSource <= iHome.Count() ? *iHome[aSource - 1]->iTitle : KThisPhone();
    }

void CGpuHost::GpuSetSource(TInt aSource)
    {
    if (aSource < 1 || aSource > iHome.Count() || aSource == iSource) return;
    iSource = aSource;
    if (iUi) iUi->AlbumsChanged();
    }

void CGpuHost::GpuAlbum(TInt aAlbum, TGpuAlbum& aOut)
    {
    aOut.iSongs = 0;
    aOut.iItem = NULL;
    aOut.iTitle.Set(KNullDesC);
    aOut.iArtist.Set(KNullDesC);
    if (aAlbum < 0 || aAlbum >= GpuAlbums()) return;
    if (iSource)
        {
        const CUiItem* it = iHome[iSource - 1]->iItems[aAlbum];
        aOut.iItem = it;
        aOut.iTitle.Set(*it->iTitle);
        aOut.iArtist.Set(it->iSub->Length() ? *it->iSub : *it->iArtist);
        return;
        }
    const TAlbum& a = Albums()[aAlbum];
    aOut.iTitle.Set(a.iTitle.Length() ? a.iTitle : TPtrC(KNoAlbum));
    aOut.iArtist.Set(a.iArtist.Length() ? a.iArtist : TPtrC(KNoArtist));
    aOut.iSongs = a.iCount;
    }

// the first songs' pictures, one after another: not every file has one inside
TBool CGpuHost::GpuAlbumCover(TInt aAlbum, TInt aTry, TPtrC8& aId)
    {
    if (aAlbum < 0 || aAlbum >= GpuAlbums()) return EFalse;
    if (iSource)
        {
        aId.Set(*iHome[iSource - 1]->iItems[aAlbum]->iThumb);
        return aTry == 0 && aId.Length();
        }
    if (aTry >= Min(3, Albums()[aAlbum].iCount)) return EFalse;
    aId.Set(Songs()[Albums()[aAlbum].iFirst + aTry]->iId);
    return ETrue;
    }

void CGpuHost::GpuSong(TInt aAlbum, TInt aSong, TPtrC& aTitle, TDes8& aId, TInt& aSecs, TBool& aHires)
    {
    aId.Zero();
    aHires = EFalse;
    aSecs = 0;
    if (iSource || aAlbum < 0 || aAlbum >= Albums().Count() || aSong < 0 || aSong >= Albums()[aAlbum].iCount) return;
    const CSong& s = *Songs()[Albums()[aAlbum].iFirst + aSong];
    aTitle.Set(*s.iTitle);
    aId.Copy(s.iId);
    aSecs = s.iSecs;
    aHires = s.iHires;
    }

void CGpuHost::AlbumItemsL(TInt aAlbum, RPointerArray<CUiItem>& aOut)
    {
    for (TInt i = 0; aAlbum >= 0 && aAlbum < Albums().Count() && i < Albums()[aAlbum].iCount; i++)
        {
        CUiItem* it = iModel.LocalSongL(Songs()[Albums()[aAlbum].iFirst + i]->iId);
        if (!it) continue;                  // the file went away since
        CleanupStack::PushL(it);
        aOut.AppendL(it);
        CleanupStack::Pop(it);
        }
    }

void CGpuHost::GpuPlayAlbum(TInt aAlbum, TInt aSong, TBool aShuffle)
    {
    RPointerArray<CUiItem> items;
    TRAPD(e, AlbumItemsL(aAlbum, items);
             if (items.Count()) iModel.PlayItemsL(items, Min(aSong, items.Count() - 1), aShuffle));
    items.ResetAndDestroy();
    if (e != KErrNone) UiLog(_L("gpu: play album failed %d"), e);
    }

void CGpuHost::GpuSongMenu(TInt aAlbum, TInt aSong)
    {
    if (iSource || aAlbum < 0 || aAlbum >= Albums().Count() || aSong >= Albums()[aAlbum].iCount) return;
    CUiItem* it = NULL;
    TRAPD(e, it = iModel.LocalSongL(Songs()[Albums()[aAlbum].iFirst + aSong]->iId));
    if (e == KErrNone && it) iModel.Command(ECmdItemMenu, it, 0);
    delete it;
    }

// ------------------------------------------------------------------ covers and icons
TInt CGpuHost::GpuCoverSrc(const TDesC8& aId, TDes& aFile, TDes& aSong) { return iModel.CoverSrc(aId, aFile, aSong); }

// On the cover thread. The cut picture is kept while it is newer than its song; so is the note
// that a song has none (same files as CRealModel::ThumbPump)
TBool CGpuHost::GpuCutCover(RFs& aFs, const TDesC& aSong, const TDesC& aFile)
    {
    TTime song(0), kept(0);
    if (aFs.Modified(aSong, song) != KErrNone) return EFalse;
    TEntry e;
    if (aFs.Entry(aFile, e) == KErrNone && e.iSize > 0 && e.iModified >= song) return ETrue;
    TFileName none(aFile);
    none.Append(_L(".no"));
    if (aFs.Modified(none, kept) == KErrNone && kept >= song) return EFalse;
    if (CLocalScan::ExtractCover(aFs, aSong, aFile)) return ETrue;
    RFile f;
    if (f.Replace(aFs, none, EFileWrite) == KErrNone) f.Close();
    return EFalse;
    }

CImageDecoder* CGpuHost::GpuDecoderL(RFs& aFs, const TDesC& aFile)
    {
    return YtNewImageDecoderL(aFs, aFile, CImageDecoder::EOptionNone);
    }

static void IconL(CUiFonts& aFonts, TInt aIcon, TInt aSize, TUint8* aOut)
    {
    CUiCanvas* c = CUiCanvas::NewL(TSize(aSize, aSize), KUiMode);
    c->Gc().SetBrushColor(KRgbBlack);
    c->Gc().Clear();
    TUiPainter p(c->Gc(), aFonts, aSize);
    if (aIcon == EIcEq) UiEqIcon(p, aSize / 2, aSize / 2, aSize * 9 / 10, 0xFFFFFF);
    else p.Icon(aIcon, aSize / 2, aSize / 2, aSize * 9 / 10, 0xFFFFFF);
    CFbsBitmap* b = c->Bitmap();
    b->LockHeap();
    const TUint32* px = (const TUint32*)b->DataAddress();
    TInt stride = b->DataStride() / 4;
    for (TInt y = 0; y < aSize; y++)
        for (TInt x = 0; x < aSize; x++) aOut[y * aSize + x] = (TUint8)((px[y * stride + x] >> 8) & 255);
    b->UnlockHeap();
    delete c;
    }

void CGpuHost::GpuIcon(TInt aIcon, TInt aSize, TUint8* aOut)
    {
    TRAPD(e, IconL(iView.Fonts(), aIcon, aSize, aOut));
    if (e != KErrNone) Mem::FillZ(aOut, aSize * aSize);
    }

// ------------------------------------------------------------------ back into the app
void CGpuHost::GpuDo(TInt aWhat, TInt aArg, const CUiItem* aItem)
    {
    if (aWhat == EGpuOpenAlbum)
        {
        TGpuAlbum a;
        GpuAlbum(aArg, a);
        if (a.iItem) iView.GpuDo(EGpuOpen, 0, a.iItem);
        return;
        }
    if (aWhat == EGpuHires)
        {
        iHiresOn = !iHiresOn;
        if (iUi) iUi->AlbumsChanged();
        return;
        }
    iView.GpuDo(aWhat, aArg, aItem);
    }

void CGpuHost::GpuPivotName(TInt aI, TDes& aOut)
    {
    _LIT(K0, "songs"); _LIT(K1, "albums"); _LIT(K2, "artists"); _LIT(K3, "playlists"); _LIT(K4, "folders");
    _LIT(K5, "languages"); _LIT(K6, "youtube"); _LIT(K7, "hi-res");
    switch (aI)
        {
        case EPvSongs: aOut.Copy(K0); break;
        case EPvHires: aOut.Copy(K7); break;
        case EPvAlbums: aOut.Copy(K1); break;
        case EPvArtists: aOut.Copy(K2); break;
        case EPvPlaylists: aOut.Copy(K3); break;
        case EPvFolders: aOut.Copy(K4); break;
        case EPvLangs: aOut.Copy(K5); break;
        default: aOut.Copy(K6); break;
        }
    }
MGpuPage* CGpuHost::GpuPivotPage(TInt aI) { return iView.PivotPage(aI); }
void CGpuHost::GpuPivotOn(TInt aI) { iView.PivotOn(aI); }
TBool CGpuHost::GpuIdle() { return iView.GpuIdle(); }
void CGpuHost::GpuGone(MGpuPage* aPage) { iView.GpuGone(aPage); }
void CGpuHost::GpuSheetDone(TInt aRow) { iView.GpuSheetDone(aRow); }
void CGpuHost::GpuLog(const TDesC& aText) { UiLog(_L("%S"), &aText); }
const TDesC& CGpuHost::GpuDataDir() { return KDataDirDefault; }
void PcmUiActive();
void CGpuHost::GpuMoving() { PcmUiActive(); }

void CGpuHost::GpuScreen(TBool aLandscape)
    {
    iTurned = ETrue;                        // while it turns back too
    CAknAppUi* ui = static_cast<CAknAppUi*>(CEikonEnv::Static()->EikAppUi());
    TRAPD(e, ui->SetOrientationL(aLandscape ? CAknAppUiBase::EAppUiOrientationLandscape : CAknAppUiBase::EAppUiOrientationPortrait));
    TSize s = CCoeEnv::Static()->ScreenDevice()->SizeInPixels();
    UiLog(_L("gpu: screen now %dx%d (%d)"), s.iWidth, s.iHeight, e);
    iTurned = aLandscape;
    }

TBool CGpuHost::GpuTurns()
    {
    // Settings > Rotation not chosen or automatic: these screens turn with the phone by themselves
    TSize s = CCoeEnv::Static()->ScreenDevice()->SizeInPixels();
    return s.iWidth < s.iHeight && iModel.Setting(ESetRotation) <= 0;
    }

void CGpuHost::GpuTyped(const TDesC& aText) { iView.GpuTyped(aText); }
void CGpuHost::GpuTextDone(TBool aOk, const TDesC& aText) { iView.GpuTextDone(aOk, aText); }

void CGpuHost::GpuLost() { if (!iLostCb->IsActive()) iLostCb->CallBack(); }

TInt CGpuHost::LostCb(TAny* aSelf)
    {
    CGpuHost* h = static_cast<CGpuHost*>(aSelf);
    h->iView.GpuRestart(++h->iFails <= 5);      // it keeps failing: back to the processor
    return 0;
    }
