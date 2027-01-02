// real_model: see real_model.h
#include <aknlistquerydialog.h>
#include <aknmessagequerydialog.h>
#include <aknquerydialog.h>
#include <aknpopupheadingpane.h>
#include <commdb.h>
#include <e32math.h>
#include <retroytmn.rsg>
#include <avkon.rsg>
#include "real_model.h"
#include "ui_page.h"
#include "ui_thumbs.h"
#include "ui_text.h"
#include "app.hrh"
#include "textconv.h"
#include "id3.h"
#include "flac.h"
#include "flac_file.h"
#include "log.h"
#include "ui_log.h"
#include "auth.h"
#include "app.h"
#include "uistyle.h"
#include "eq.h"
#include "aprobe.h"
#include "lrc.h"
#include "m3u.h"
#include "backup.h"

// list page keys (MUiHost::HostListL)
enum TListKey
    {
    EKeyLiked = KListKeyLiked, EKeyHistory, EKeyLocal, EKeyDownloads, EKeyCached,
    EKeyYtPlaylists, EKeyYtAlbums, EKeyYtArtists, EKeyYtSongs,
    EKeyLocalHub, EKeyLocalSel, EKeyHires, EKeyHiresHub, EKeyLocalFind, EKeyMostPlayed
    };
// extra library rows (beside TUiLibKey)
enum { ELibYtLiked = 20, ELibYtAlbums, ELibYtArtists, ELibYtSongs, ELibSignIn = KLibSignIn };
_LIT(KCookieHint, "Put cookie.txt in E:\\Data\\RetroYTM, then tap");
_LIT(KTechSep, " \x2022 ");

// a video in the lists: "vd:" and its song's id
static TBool IsVd(const TDesC8& aId) { return aId.Left(3) == _L8("vd:"); }

// "44.1 kHz" / "96 kHz"
static void KHzText(TInt aRate, TDes& aOut)
    {
    if (aRate <= 0) return;
    aOut.AppendNum(aRate / 1000);
    if (aRate % 1000 >= 100) { aOut.Append('.'); aOut.AppendNum((aRate % 1000) / 100); }
    aOut.Append(_L(" kHz"));
    }

// The quality label of a song on the phone, the same on every list and on Now Playing:
// "FLAC 24-bit / 96 kHz", "ALAC 16-bit / 44.1 kHz", "MP3 320 kbps / 44.1 kHz", "AAC 256 kbps / 44.1 kHz",
// "OPUS 128 kbps / 48 kHz", or the file type alone when nothing else is known ("WMA").
static void QualityText(const CLocalSong& aS, TDes& aOut)
    {
    aOut.Zero();
    TPtrC name;
    switch (aS.iCodec)
        {
    case yt::CodecFlac: name.Set(_L("FLAC")); break;
    case yt::CodecMp3: name.Set(_L("MP3")); break;
    case yt::CodecAac: name.Set(_L("AAC")); break;
    case yt::CodecAlac: name.Set(_L("ALAC")); break;
    case yt::CodecVorbis: name.Set(_L("OGG")); break;
    case yt::CodecOpus: name.Set(_L("OPUS")); break;
    case yt::CodecWav: name.Set(_L("WAV")); break;
    default: break;
        }
    TBuf<8> ext;
    if (name.Length() == 0 && aS.iPath)
        {
        TInt dot = aS.iPath->LocateReverse('.');
        if (dot >= 0) ext.Copy(aS.iPath->Mid(dot + 1).Left(ext.MaxLength()));
        ext.UpperCase();
        if (ext == _L("OGA")) ext.Copy(_L("OGG"));
        if (ext == _L("M4A") || ext == _L("MP4")) ext.Copy(_L("AAC"));
        name.Set(ext);
        }
    aOut.Append(name.Left(aOut.MaxLength()));
    TBool lossless = aS.iCodec == yt::CodecFlac || aS.iCodec == yt::CodecAlac || aS.iCodec == yt::CodecWav ||
                     (aS.iCodec == 0 && name == _L("FLAC"));
    TBool more = EFalse;
    if (lossless && aS.iBits > 0)
        { aOut.Append(' '); aOut.AppendNum(aS.iBits); aOut.Append(_L("-bit")); more = ETrue; }
    else if (!lossless && aS.iKbps > 0)
        { aOut.Append(' '); aOut.AppendNum(aS.iKbps); aOut.Append(_L(" kbps")); more = ETrue; }
    if (aS.iRate > 0 && aOut.Length() + 12 <= aOut.MaxLength())
        {
        aOut.Append(more ? _L(" / ") : _L(" "));
        KHzText(aS.iRate, aOut);
        }
    }

// A YouTube song kept on the phone (a download, or a played song in the cache): AAC, its average
// bitrate from the file's size over the song's length
static void KeptQualityText(TInt aBytes, TInt aSecs, TDes& aOut)
    {
    aOut.Copy(_L("AAC"));
    TInt k = aSecs > 0 ? yt::AvgKbps((unsigned long long)Max(0, aBytes), (unsigned long long)aSecs * 1000ULL) : 0;
    if (k > 0) { aOut.Append(' '); aOut.AppendNum(k); aOut.Append(_L(" kbps")); }
    }

static void ResetShelves(TAny* aPtr) { static_cast<RPointerArray<CUiShelf>*>(aPtr)->ResetAndDestroy(); }
static void ResetItems(TAny* aPtr) { static_cast<RPointerArray<CUiItem>*>(aPtr)->ResetAndDestroy(); }

static const char* FilterKey(TInt aFilter)
    {
    static const char* const K[] = { "songs", "videos", "albums", "artists", "playlists" };
    return K[aFilter < 0 || aFilter > 4 ? 0 : aFilter];
    }

static TInt UiKind(yt::Kind aKind)
    {
    switch (aKind)
        {
        case yt::KSong: return EKindSong;
        case yt::KVideo: return EKindVideo;
        case yt::KAlbum: return EKindAlbum;
        case yt::KPlaylist: return EKindPlaylist;
        case yt::KArtist: return EKindArtist;
        case yt::KMood: return EKindMood;
        default: return -1;
        }
    }

static TBool SameId(const TDesC8& a8, const TDesC& a16)
    {
    if (a8.Length() != a16.Length()) return EFalse;
    for (TInt i = 0; i < a8.Length(); i++) if (a8[i] != a16[i]) return EFalse;
    return ETrue;
    }

// ------------------------------------------------------------------ life
CRealModel* CRealModel::NewL(RFs& aFs)
    {
    CRealModel* self = new (ELeave) CRealModel(aFs);
    CleanupStack::PushL(self);
    self->ConstructL();
    CleanupStack::Pop(self);
    return self;
    }

CRealModel::CRealModel(RFs& aFs) : iFs(aFs), iFg(ETrue), iChip(-1), iLastSec(-1), iScrobbleSec(-1),
    iSleepEnd(0)
    {
    }

void CRealModel::ConstructL()
    {
    LogLine("boot: model service");
    TFileName dataDir;
    TBool onC = YtPickDataDir(iFs, dataDir);
    LogF("boot: data dir on %s", onC ? "C: (small caches)" : "card");
    YtBackup::FinishRestore(iFs, dataDir);      // a restore asked for last time: before anything loads
    iSvc = CService::NewL(iFs, dataDir, *this, _L8(RYTMN_VERSION));
    iSvc->Hub().Net().SetOfflineMode(iSvc->Settings().iOfflineMode);
    iSvc->SetThumbObserver(this);
    if (iSvc->HasLocal()) iSvc->Local().SetObserver(this);
    LogLine("boot: model player");
    iPlayer = CPlayer::NewL(*this, iFs, iSvc->DataDir(), &iSvc->Streams(), &iSvc->Segments());
    iPlayer->SetOffline(iSvc->Settings().iOfflineMode);
    LogLine("boot: model callbacks");
    iDefer = new (ELeave) CAsyncCallBack(TCallBack(DeferCb, this), CActive::EPriorityStandard);
    iSoon = new (ELeave) CAsyncCallBack(TCallBack(SoonCb, this), CActive::EPriorityLow);
    iThumbCb = new (ELeave) CAsyncCallBack(TCallBack(ThumbCb, this), CActive::EPriorityLow);
    iSheetCb = new (ELeave) CAsyncCallBack(TCallBack(SheetCb, this), CActive::EPriorityStandard);
    iNextVidCb = new (ELeave) CAsyncCallBack(TCallBack(NextVideoCb, this), CActive::EPriorityStandard);
    iVidDl = CVideoDl::NewL(iSvc->Hub(), iSvc->Session(), iFs, iSvc->DataDir(), *this);
    {   // the home screen widget: only when its helper is installed (Belle)
        CHsCard* card = NULL;
        TRAPD(ce, card = CHsCard::NewL(iFs));
        if (ce == KErrNone && card->On()) iCard = card;
        else { delete card; if (ce != KErrNone) LogF("boot: widget card %d", ce); }
    }
    iEqHas = -1;
    for (TInt i = 0; i < yt::EqPresetCount(); i++)
        {
        TPtrC8 n((const TUint8*)yt::EqPresetName(i));
        HBufC* b = HBufC::NewLC(n.Length());
        b->Des().Copy(n);
        iEqNames.AppendL(b);
        CleanupStack::Pop(b);
        }
    }

CRealModel::~CRealModel()
    {
    delete iKaraoke;
    iKaraoke = NULL;
    PcmSetVocalCut(0);
    delete iAlarmRamp;
    delete iAlarm;
    delete iMarks;
    if (iCard) iCard->Closing();
    delete iCard;
    iCard = NULL;
    delete iAlbumTimer;
    iAlbumSuspects.Close();
    delete iAlbumIds;
    delete iAlbumNames;
    delete iAbout;
    iAbout = NULL;
    iHiresIds.Close();
    delete iVideoMode;          // before the player and the service it uses
    iVideoMode = NULL;
    delete iVidDl;
    delete iSheetCb;
    delete iNextVidCb;
    delete iDlItem;
    delete iLocalSel;
    for (TInt i = 0; i < 10; i++) iLocG[i].Close();
    if (iPlayer && iSvc) SaveResume();
    if (iPlayer) iPlayer->Stop();
    delete iPlayer;
    delete iSvc;
    delete iDefer;
    delete iSoon;
    delete iThumbCb;
    iThumbQ.ResetAndDestroy();
    for (TInt f = 0; f < EFeedCount; f++) { iShelves[f].ResetAndDestroy(); delete iErr[f]; }
    iChipParams.ResetAndDestroy();
    iChipNames.ResetAndDestroy();
    iSuggest.ResetAndDestroy();
    iEqNames.ResetAndDestroy();
    delete iQuery;
    delete iDetailId;
    delete iCurrent;
    iQueue.ResetAndDestroy();
    delete iLyrics;
    delete iAddVid;
    }

void CRealModel::StartL()
    {
    LogLine("boot: model start settings");
    CSettings& st = iSvc->Settings();
    if (st.iRotation >= 0) YtmApplyRotation(st.iRotation);   // the default was set at app start
    if (!st.iStatusBar && iHost) iHost->HostStatusBar(EFalse);
    if (st.iUiScale > 0 && iHost)
        {
        gUiScalePct = st.iUiScale == 1 ? 115 : 130;
        iHost->HostScaleChanged();
        }
    UiSetRomanize(st.iRomanize);
    PcmSetOmtpFix(st.iOmtpFix);
    iPlayer->SetHoldSkip(st.iHoldSkip != 0);
    iPlayer->SetMultiPress(st.iMultiPress != 0);
    iPlayer->SetLevelling(st.iLevel != 0, &CLocalScan::FileGainCb);
    iPlayer->SetXfade(st.iXfadeSecs);
    TRAPD(ae, iAlarm = CWakeAlarm::NewL(*this));
    if (ae == KErrNone && st.iAlarmOn) iAlarm->Arm(st.iAlarmMin);
    iSvc->SetLyricsEvenOffline(st.iLyricsOffline != 0);
    iPlayer->SetVolume(st.iVolumeStep);
    iPlayer->SetRepeat(st.iRepeat);
    if (st.iShuffle) TRAP_IGNORE(iPlayer->SetShuffleL(ETrue));
    iPlayer->SetAutoplay(st.iAutoplay);
    {
    yt::EqConfig eq;
    yt::EqDefaults(eq);
    if (st.iEq.Length()) yt::EqParse((const char*)st.iEq.Ptr(), st.iEq.Length(), eq);
    iPlayer->SoundFx().SetConfig(eq);
    LoadEqProfile();
    ApplySoftEq();
    }
    iPlayer->SetTagger(this);
    iPlayer->SetExportDir(st.iDownloadDir);
    if (st.iDownloadDir.Length()) LogF("boot: exported %d pending downloads", iPlayer->ExportSaved());
    LogLine("boot: model start volkeys");
    TInt err = iPlayer->StartVolumeKeys();
    if (err != KErrNone) LogF("boot: model start volkeys failed %d", err);
    LogF("model: start, volume keys %d, %d local songs", err, iSvc->HasLocal() ? iSvc->Local().Count() : -1);
    TEntry e;
    if (iFs.Entry(KCookieFile, e) == KErrNone && !st.iOfflineMode)
        {
        LogLine("boot: model start sign-in");
        SignIn(ETrue);
        }
    iStarted = ETrue;
    RestoreResume();
    iVidDl->SetOffline(st.iOfflineMode);        // else goes on with what was waiting
    // start page: the phone's music when chosen, or when the last session had no network
    if (st.iOfflineMode && iHost)
        {
        LogLine("boot: offline mode, the phone's music is the start page");
        iOfflineSwitched = ETrue;
        ApplyOfflineRoot();
        }
    else if ((st.iStartOn == 1 || st.iLastOffline) && iHost)
        {
        LogF("boot: start on this phone's music (setting %d, last offline %d)", st.iStartOn, st.iLastOffline);
        iOfflineSwitched = ETrue;
        TRAP_IGNORE(LibraryL(ELibLocal));
        }
    LogLine("boot: model started");
    }

// Offline mode on: the start page is On this phone and the Home / Explore / Library tabs go
// (Settings stays in the top bar's menu, Downloads and Kept songs move into the hub). Off: back.
void CRealModel::ApplyOfflineRoot()
    {
    if (!iHost) return;
    TBool on = iSvc->Settings().iOfflineMode;
    iHost->HostOfflineRoot(on, EKeyLocalHub, _L("On this phone"));
    if (!on) return;
    if (iSvc->HasLocal() && iSvc->Local().Count() == 0 && !iSvc->Local().Scanning()) { iScanLoud = EFalse; iSvc->RescanLocal(); }
    TRAPD(err, OpenListL(EKeyLocalHub, ETrue));      // fills the new start page (it has the key)
    if (err != KErrNone) LogF("offline: hub %d", err);
    }

// the first offline failure of a session: remember it and show the phone's music
void CRealModel::WentOffline()
    {
    if (iSvc->Settings().iOfflineMode) return;      // the start page is the phone's music already
    CSettings& st = iSvc->Settings();
    if (!st.iLastOffline) { st.iLastOffline = ETrue; st.Save(); }
    if (iOfflineSwitched || !iHost) return;
    iOfflineSwitched = ETrue;
    LogLine("offline: showing On this phone");
    if (iHost->HostGpu()) return;                   // the flow shows the phone's music anyway
    // only over the start page: never pull the user away from where they went
    if (iHost->HostPageType() == EPageHome) TRAP_IGNORE(LibraryL(ELibLocal));
    }

void CRealModel::SaveResume()
    {
    const TQItem* c = iPlayer->Current();
    CSettings& st = iSvc->Settings();
    if (!c) return;
    TInt ms = iPlayer->PositionMs();
    if (st.iResumeId == c->iId && Abs(st.iResumeMs - ms) < 2000) return;
    st.iResumeId.Copy(c->iId);
    st.iResumeMs = ms;
    st.Save();
    }

// last song (a local file, or a song kept on the phone) and its position, paused
void CRealModel::RestoreResume()
    {
    CSettings& st = iSvc->Settings();
    if (st.iResumeId.Length() == 0 || iPlayer->Current()) return;
    RQItemArray items;
    TInt idx = -1;
    if (iSvc->HasLocal() && iSvc->Local().FindId(st.iResumeId))
        {
        CLocalScan& ls = iSvc->Local();
        for (TInt i = 0; i < ls.Count(); i++)
            {
            TQItem q;
            ls.ToItem(i, q);
            if (q.iId == st.iResumeId) idx = items.Count();
            if (items.Append(q) != KErrNone) break;
            }
        }
    else if (iPlayer->IsSaved(st.iResumeId) || iPlayer->IsCached(st.iResumeId))
        {
        const RQItemArray& h = iPlayer->History();
        for (TInt i = 0; i < h.Count(); i++)
            if (h[i].iId == st.iResumeId) { idx = 0; items.Append(h[i]); break; }
        }
    if (idx >= 0 && idx < items.Count())
        {
        TRAPD(err, iPlayer->PlayQueueL(items, idx));
        if (err == KErrNone) iPlayer->PrepareAt(st.iResumeMs);
        LogF("boot: resume song %d of %d at %d ms (%d)", idx, items.Count(), st.iResumeMs, err);
        SyncPlayer(ETrue);
        }
    items.Close();
    }

void CRealModel::SetForeground(TBool aFg)
    {
    iFg = aFg;
    if (aFg) Notify(EChgPlayer | EChgPosition);    // catch up what was skipped
    }

void CRealModel::Notify(TInt aWhat, TInt aFeed)
    {
    if (iObs) iObs->ModelChanged(aWhat, aFeed);
    }

void CRealModel::Toast(const TDesC& aText)
    {
    if (iHost && iFg) iHost->HostToast(aText);
    }

// ------------------------------------------------------------------ glue
CUiItem* CRealModel::ItemL(const yt::Item& aIt, const yt::Str* aThumb)
    {
    TInt kind = UiKind(aIt.kind);
    if (kind < 0) return NULL;
    const yt::Str& thumb = aIt.thumb.empty() && aThumb ? *aThumb : aIt.thumb;
    CUiItem* it = CUiItem::NewL(kind, aIt.id.c_str(), aIt.title.c_str(), aIt.artist.c_str(), NULL,
                                aIt.sub.c_str(), thumb.c_str(), aIt.durSecs);
    CleanupStack::PushL(it);
    it->iColor = (TUint32)aIt.color;
    if (!aIt.plid.empty()) it->iPlid = tc::Ptr8(aIt.plid).AllocL();
    if (!aIt.params.empty()) it->iParams = tc::Ptr8(aIt.params).AllocL();
    if (UiRomanizeOn())
        {
        it->iRawTitle = tc::Ptr8(aIt.title).AllocL();
        it->iRawArtist = tc::Ptr8(aIt.artist.empty() ? aIt.sub : aIt.artist).AllocL();
        }
    CleanupStack::Pop(it);
    return it;
    }

// A song of the phone's own music as a list item, straight from the scan result: no 1.6 KB TQItem
// copy and no per-song temporary strings (the scratch strings keep their memory between songs).
CUiItem* CRealModel::LocalItemL(const CLocalSong& aS)
    {
    tc::ToUtf8(aS.iId, iScrId);
    if (aS.iTitle) tc::ToUtf8(*aS.iTitle, iScrT); else iScrT.clear();
    if (aS.iArtist) tc::ToUtf8(*aS.iArtist, iScrA); else iScrA.clear();
    tc::ToUtf8(aS.AlbumName(), iScrAl);       // the looked-up album of a folder dump, else the tag
    CUiItem* it = CUiItem::NewL(EKindSong, iScrId.c_str(), iScrT.c_str(), iScrA.c_str(), iScrAl.c_str(), NULL,
                                iScrId.c_str(), 0);
    CleanupStack::PushL(it);
    it->iHires = aS.HiRes();
    it->iQuality = aS.QualityScore();
    if (UiRomanizeOn())
        {
        it->iRawTitle = tc::Ptr8(iScrT).AllocL();
        it->iRawArtist = tc::Ptr8(iScrA).AllocL();
        }
    // the second line: "Artist \x2022 FLAC 24-bit / 96 kHz" (the quality on every list of the phone's music)
    TBuf<48> q;
    QualityText(aS, q);
    if (q.Length())
        {
        TBuf<180> sub;
        sub.Copy(it->iArtist->Left(120));
        if (sub.Length()) sub.Append(KTechSep);
        sub.Append(q);
        HBufC* h = sub.AllocL();
        delete it->iSub;
        it->iSub = h;
        }
    CleanupStack::Pop(it);
    return it;
    }

// a YouTube song on the card: "Artist \x2022 AAC 128 kbps" as its second line (nothing while it loads)
void CRealModel::KeptSubL(CUiItem& aIt, const TQItem& aQ)
    {
    TBuf<48> q;
    if (aQ.iId.Left(4) == _L("loc:"))
        {
        // a song of the phone's own music (in History or Liked songs): its file's label
        const CLocalSong* s = iSvc->HasLocal() ? iSvc->Local().FindId(aQ.iId) : NULL;
        if (!s) return;
        QualityText(*s, q);
        }
    else
        {
        TInt bytes = 0, ms = 0;
        if (!iPlayer->KeptFile(aQ.iId, bytes, ms)) return;
        KeptQualityText(bytes, ms > 0 ? ms / 1000 : aQ.iDurSecs, q);
        }
    if (q.Length() == 0) return;
    TBuf<180> sub;
    sub.Copy(aIt.iArtist->Left(120));
    if (sub.Length()) sub.Append(KTechSep);
    sub.Append(q);
    HBufC* h = sub.AllocL();
    delete aIt.iSub;
    aIt.iSub = h;
    }

// "loc:" + 8 hex digits of a hi-res file? A sorted list of the numbers, made again after a scan
TBool CRealModel::IsHiresId(const TDesC& aId)
    {
    if (aId.Left(4) != _L("loc:") || !iSvc->HasLocal()) return EFalse;
    CLocalScan& ls = iSvc->Local();
    TUint n = 0;
    if (!ls.Scanning() && (!iHiresMade || ls.Gen() != iHiresGen))
        {
        iHiresMade = ETrue;
        iHiresGen = ls.Gen();
        iHiresIds.Reset();
        for (TInt i = 0; i < ls.Count(); i++)
            if (ls.At(i).HiRes() && TLex(ls.At(i).iId.Mid(4)).Val(n, EHex) == KErrNone) iHiresIds.Append(n);
        iHiresIds.Sort();
        }
    return TLex(aId.Mid(4)).Val(n, EHex) == KErrNone && iHiresIds.FindInOrder(n) >= 0;
    }

CUiItem* CRealModel::ItemL(const TQItem& aQ)
    {
    yt::Str id, t, a, al;
    tc::ToUtf8(aQ.iId, id);
    tc::ToUtf8(aQ.iTitle, t);
    tc::ToUtf8(aQ.iArtist, a);
    tc::ToUtf8(aQ.iAlbum, al);
    yt::Str th = tc::Str8(aQ.iThumb);
    CUiItem* it = CUiItem::NewL(aQ.iKind == EQVideo ? EKindVideo : EKindSong, id.c_str(), t.c_str(),
                                a.c_str(), al.c_str(), NULL, th.c_str(), aQ.iDurSecs);
    it->iHires = IsHiresId(aQ.iId);
    if (UiRomanizeOn())
        {
        CleanupStack::PushL(it);
        it->iRawTitle = tc::Ptr8(t).AllocL();
        it->iRawArtist = tc::Ptr8(a).AllocL();
        CleanupStack::Pop(it);
        }
    return it;
    }

void CRealModel::ToQ(const CUiItem& aIt, TQItem& aQ)
    {
    aQ = TQItem();
    tc::ToUtf16(*aIt.iId, aQ.iId);
    if (aIt.iRawTitle) tc::ToUtf16(*aIt.iRawTitle, aQ.iTitle);
    else aQ.iTitle.Copy(aIt.iTitle->Left(aQ.iTitle.MaxLength()));
    if (aIt.iRawArtist) tc::ToUtf16(*aIt.iRawArtist, aQ.iArtist);
    else aQ.iArtist.Copy((aIt.iArtist->Length() ? *aIt.iArtist : *aIt.iSub).Left(aQ.iArtist.MaxLength()));
    aQ.iAlbum.Copy(aIt.iAlbum->Left(aQ.iAlbum.MaxLength()));
    if (aIt.iThumb->Length() <= aQ.iThumb.MaxLength()) aQ.iThumb.Copy(*aIt.iThumb);
    aQ.iDurSecs = aIt.iDurSecs;
    aQ.iKind = aIt.iKind == EKindVideo ? EQVideo : EQSong;
    if (yt::IsLocalId(tc::Str8(*aIt.iId)))
        {
        const CLocalSong* s = iSvc->HasLocal() ? iSvc->Local().FindId(aQ.iId) : NULL;
        if (s && s->iPath) aQ.iPath.Copy(s->iPath->Left(aQ.iPath.MaxLength()));
        }
    }

void CRealModel::ShelvesL(const yt::Vec<yt::Shelf>& aIn, RPointerArray<CUiShelf>& aOut, const yt::Str* aThumb)
    {
    for (size_t s = 0; s < aIn.size(); s++)
        {
        const yt::Shelf& in = aIn[s];
        CUiShelf* sh = CUiShelf::NewL(in.title.c_str(), in.list ? EShelfList : EShelfRow);
        CleanupStack::PushL(sh);
        if (!in.strap.empty()) sh->iStrap = UiTextL(in.strap.c_str());
        for (size_t i = 0; i < in.items.size(); i++)
            {
            CUiItem* it = ItemL(in.items[i], aThumb);
            if (!it) continue;
            CleanupStack::PushL(it);
            sh->AppendL(it);
            CleanupStack::Pop(it);
            }
        if (sh->iItems.Count()) { aOut.AppendL(sh); CleanupStack::Pop(sh); }
        else CleanupStack::PopAndDestroy(sh);
        }
    }

void CRealModel::SetFeed(TInt aFeed, RPointerArray<CUiShelf>& aNew, TInt aState)
    {
    iShelves[aFeed].ResetAndDestroy();
    for (TInt i = 0; i < aNew.Count(); i++)
        if (iShelves[aFeed].Append(aNew[i]) != KErrNone) delete aNew[i];
    aNew.Reset();
    iState[aFeed] = aState;
    iReq[aFeed] = 0;
    Notify(EChgFeed, aFeed);
    }

void CRealModel::SetFeedError(TInt aFeed, const TDesC& aPrefix, const TDesC& aMsg)
    {
    delete iErr[aFeed];
    iErr[aFeed] = HBufC::New(aPrefix.Length() + aMsg.Length());
    if (iErr[aFeed]) { iErr[aFeed]->Des().Copy(aPrefix); iErr[aFeed]->Des().Append(aMsg); }
    iShelves[aFeed].ResetAndDestroy();
    iState[aFeed] = ELoadError;
    iReq[aFeed] = 0;
    Notify(EChgFeed, aFeed);
    }

void CRealModel::Busy(TInt aFeed, TInt aReq)
    {
    iShelves[aFeed].ResetAndDestroy();
    if (aReq <= 0) { SetFeedError(aFeed, _L("Could not load: "), _L("out of memory")); return; }
    iReq[aFeed] = aReq;
    iState[aFeed] = ELoadBusy;
    Notify(EChgFeed, aFeed);
    }

// ------------------------------------------------------------------ feeds
TInt CRealModel::Feed(TInt aFeed, const RPointerArray<CUiShelf>*& aShelves)
    {
    if (aFeed < 0 || aFeed >= EFeedCount) { aShelves = NULL; return ELoadNone; }
    aShelves = &iShelves[aFeed];
    return iState[aFeed];
    }

static HBufC8* Buf8(const yt::Str& aText) { return aText.empty() ? NULL : tc::Ptr8(aText).Alloc(); }

CUiFeedKeep* CRealModel::KeepFeed(TInt aFeed)
    {
    if ((aFeed != EFeedDetail && aFeed != EFeedSearch) || iState[aFeed] != ELoadOk || !iShelves[aFeed].Count()) return NULL;
    CUiFeedKeep* k = new CUiFeedKeep;
    if (!k) return NULL;
    for (TInt i = 0; i < iShelves[aFeed].Count(); i++)
        if (k->iShelves.Append(iShelves[aFeed][i]) != KErrNone) { k->iShelves.Reset(); delete k; return NULL; }
    iShelves[aFeed].Reset();
    iState[aFeed] = ELoadNone;
    TInt& more = aFeed == EFeedDetail ? iDetailMoreReq : iMoreReq;
    if (more) { iSvc->Cancel(more); more = 0; }
    if (aFeed == EFeedDetail)
        {
        k->iId = iDetailId;
        iDetailId = NULL;
        k->iCont = Buf8(iDetailCont);
        k->iContNew = iDetailContNew;
        iDetailCont = yt::Str();
        }
    else
        {
        k->iQuery = iQuery;
        iQuery = NULL;
        k->iFilter = iFilter;
        k->iCont = Buf8(iSearchCont);
        iSearchCont = yt::Str();
        }
    return k;
    }

void CRealModel::RestoreFeed(TInt aFeed, CUiFeedKeep* aKeep)
    {
    if (iReq[aFeed]) { iSvc->Cancel(iReq[aFeed]); iReq[aFeed] = 0; }
    iShelves[aFeed].ResetAndDestroy();
    for (TInt i = 0; i < aKeep->iShelves.Count(); i++) iShelves[aFeed].Append(aKeep->iShelves[i]);
    aKeep->iShelves.Reset();
    iState[aFeed] = ELoadOk;
    yt::Str cont;
    if (aKeep->iCont) cont = tc::Str8(*aKeep->iCont);
    if (aFeed == EFeedDetail)
        {
        delete iDetailId;
        iDetailId = aKeep->iId;
        aKeep->iId = NULL;
        iDetailCont = cont;
        iDetailContNew = aKeep->iContNew;
        }
    else
        {
        delete iQuery;
        iQuery = aKeep->iQuery;
        aKeep->iQuery = NULL;
        iFilter = aKeep->iFilter;
        iSearchCont = cont;
        }
    delete aKeep;
    }

const TDesC& CRealModel::FeedError(TInt aFeed)
    {
    if (aFeed >= 0 && aFeed < EFeedCount && iErr[aFeed]) return *iErr[aFeed];
    return KNullDesC;
    }

void CRealModel::LoadHome()
    {
    TPtrC8 chip(KNullDesC8);
    if (iChip >= 0 && iChip < iChipParams.Count()) chip.Set(*iChipParams[iChip]);
    iHomeCont = yt::Str();
    if (iMoreReq) { iSvc->Cancel(iMoreReq); iMoreReq = 0; }
    Busy(EFeedHome, iSvc->Home(chip));
    }

void CRealModel::Request(TInt aFeed, const CUiItem* aItem, const TDesC& aQuery, TInt aFilter)
    {
    if (iSvc->Hub().Net().Offline()) iSvc->Hub().Net().RetryNow();   // asked by the user: try once now
    switch (aFeed)
        {
    case EFeedHome:
        LoadHome();
        break;
    case EFeedExplore:
        Busy(EFeedExplore, iSvc->Explore());
        break;
    case EFeedSearch:
        {
        HBufC* q = aQuery.Alloc();
        if (!q) return;
        delete iQuery;
        iQuery = q;
        iFilter = aFilter;
        iSearchCont = yt::Str();
        iSuggest.ResetAndDestroy();
        if (iMoreReq) { iSvc->Cancel(iMoreReq); iMoreReq = 0; }
        if (aQuery.Length() == 0) { iShelves[aFeed].ResetAndDestroy(); iState[aFeed] = ELoadNone; Notify(EChgFeed, aFeed); return; }
        Busy(EFeedSearch, iSvc->Search(aQuery, FilterKey(aFilter)));
        iSuggestReq = iSvc->Suggest(aQuery);
        Notify(EChgLibrary);             // recent searches changed
        break;
        }
    case EFeedDetail:
        {
        if (!aItem || aItem->iId->Length() == 0) return;
        if (iDetailId && *iDetailId == *aItem->iId && (iState[aFeed] == ELoadOk || iState[aFeed] == ELoadBusy))
            return;
        HBufC8* id = aItem->iId->Alloc();
        if (!id) return;
        delete iDetailId;
        iDetailId = id;
        iDetailCont = yt::Str();
        if (iDetailMoreReq) { iSvc->Cancel(iDetailMoreReq); iDetailMoreReq = 0; }
        Busy(EFeedDetail, iSvc->Browse(*aItem->iId, aItem->iParams ? *aItem->iParams : KNullDesC8()));
        break;
        }
    case EFeedRelated:
        {
        if (!aItem) return;
        TBuf<24> vid;
        tc::ToUtf16(*aItem->iId, vid);
        if (vid == iRelatedFor && iState[aFeed] != ELoadError && iState[aFeed] != ELoadNone) return;
        iRelatedFor = vid;
        if (yt::IsLocalId(tc::Str8(*aItem->iId)))
            {
            RPointerArray<CUiShelf> none;
            SetFeed(aFeed, none, ELoadOk);       // a file on the phone has no related songs
            return;
            }
        Busy(EFeedRelated, iSvc->Related(*aItem->iId));
        break;
        }
    default:
        break;
        }
    }

TBool CRealModel::CanMore(TInt aFeed)
    {
    if (aFeed == EFeedDetail) return !iDetailMoreReq && !iDetailCont.empty() && iState[EFeedDetail] == ELoadOk;
    if (iMoreReq) return EFalse;
    if (aFeed == EFeedHome) return !iHomeCont.empty();
    if (aFeed == EFeedSearch) return !iSearchCont.empty();
    return EFalse;
    }

TBool CRealModel::MoreBusy(TInt aFeed)
    {
    if (aFeed == EFeedDetail) return iDetailMoreReq != 0;
    return iMoreReq != 0;
    }

void CRealModel::More(TInt aFeed)
    {
    if (!CanMore(aFeed)) return;
    if (aFeed == EFeedDetail)
        {
        TInt r = iSvc->BrowseMore(iDetailCont, iDetailContNew);
        if (r > 0) iDetailMoreReq = r;
        else iDetailCont = yt::Str();
        return;
        }
    TInt r = aFeed == EFeedHome ? iSvc->HomeMore(iHomeCont) : iSvc->SearchMore(iSearchCont);
    if (r > 0) { iMoreReq = r; Notify(EChgFeed, aFeed); }
    }

TInt CRealModel::Strings(TInt aWhich, const RPointerArray<HBufC>*& aOut)
    {
    switch (aWhich)
        {
    case EStrRecent: aOut = &iSvc->Library().Searches(); return -1;
    case EStrSuggest: aOut = &iSuggest; return -1;
    case EStrChips: aOut = &iChipNames; return iChip;
    case EStrEqPresets: aOut = &iEqNames; return iPlayer->SoundFx().Config().preset;
    default: aOut = NULL; return -1;
        }
    }

void CRealModel::ReloadRoots()
    {
    LoadHome();
    if (iState[EFeedExplore] != ELoadNone) Busy(EFeedExplore, iSvc->Explore());
    }

// ------------------------------------------------------------------ service results
void CRealModel::HomeReady(TInt aReq, const yt::Home& aHome, TBool aMore)
    {
    if (aMore)
        {
        if (aReq != iMoreReq) return;
        iMoreReq = 0;
        RPointerArray<CUiShelf> add;
        CleanupStack::PushL(TCleanupItem(ResetShelves, &add));
        TRAPD(err, ShelvesL(aHome.shelves, add, NULL));
        for (TInt i = 0; i < add.Count(); i++)
            if (iShelves[EFeedHome].Append(add[i]) != KErrNone) delete add[i];
        add.Reset();
        CleanupStack::PopAndDestroy();
        iHomeCont = aHome.cont;
        if (err != KErrNone) LogF("home more: %d", err);
        Notify(EChgFeed, EFeedHome);
        return;
        }
    if (aReq != iReq[EFeedHome]) return;
    if (iSvc->Settings().iLastOffline) { iSvc->Settings().iLastOffline = EFalse; iSvc->Settings().Save(); }
    iHomeCont = aHome.cont;
    if (aHome.chips.size() && iChipNames.Count() == 0)
        {
        for (size_t i = 0; i < aHome.chips.size(); i++)
            {
            HBufC* n = NULL;
            TRAP_IGNORE(n = UiFromUtf8L(aHome.chips[i].title.c_str()));
            HBufC8* p = tc::Ptr8(aHome.chips[i].params).Alloc();
            if (!n || !p || iChipNames.Append(n) != KErrNone) { delete n; delete p; break; }
            if (iChipParams.Append(p) != KErrNone) { delete p; delete iChipNames[iChipNames.Count() - 1]; iChipNames.Remove(iChipNames.Count() - 1); break; }
            }
        }
    RPointerArray<CUiShelf> sh;
    CleanupStack::PushL(TCleanupItem(ResetShelves, &sh));
    TRAPD(err, ShelvesL(aHome.shelves, sh, NULL));
    if (err == KErrNone && sh.Count()) SetFeed(EFeedHome, sh, ELoadOk);
    CleanupStack::PopAndDestroy();
    if (err != KErrNone || iState[EFeedHome] != ELoadOk)
        SetFeedError(EFeedHome, _L("Could not load: "), err != KErrNone ? _L("out of memory") : _L("nothing found"));
    }

void CRealModel::ExploreReady(TInt aReq, const yt::Vec<yt::Shelf>& aShelves)
    {
    if (aReq != iReq[EFeedExplore]) return;
    RPointerArray<CUiShelf> sh;
    CleanupStack::PushL(TCleanupItem(ResetShelves, &sh));
    TRAPD(err, ShelvesL(aShelves, sh, NULL));
    if (err == KErrNone && sh.Count()) SetFeed(EFeedExplore, sh, ELoadOk);
    CleanupStack::PopAndDestroy();
    if (iState[EFeedExplore] != ELoadOk)
        SetFeedError(EFeedExplore, _L("Could not load: "), err != KErrNone ? _L("out of memory") : _L("nothing found"));
    }

void CRealModel::SearchReady(TInt aReq, const yt::Vec<yt::Item>& aItems, const yt::Str& aCont, TBool aMore)
    {
    if (iAlbumReq && aReq == iAlbumReq) { AlbumFixDone(&aItems); return; }
    if (aMore ? aReq != iMoreReq : aReq != iReq[EFeedSearch]) return;
    if (aMore) iMoreReq = 0;
    iSearchCont = aCont;
    CUiShelf* sh = NULL;
    if (aMore && iShelves[EFeedSearch].Count()) sh = iShelves[EFeedSearch][0];
    TInt err = KErrNone;
    if (!sh)
        {
        TRAP(err, sh = CUiShelf::NewL("", EShelfList));
        if (sh && iShelves[EFeedSearch].Append(sh) != KErrNone) { delete sh; sh = NULL; }
        }
    if (sh)
        for (size_t i = 0; i < aItems.size(); i++)
            {
            CUiItem* it = NULL;
            TRAP(err, it = ItemL(aItems[i]));
            if (!it) continue;
            if (sh->iItems.Append(it) != KErrNone) { delete it; break; }
            }
    iReq[EFeedSearch] = 0;
    if (!sh || sh->iItems.Count() == 0) { SetFeedError(EFeedSearch, KNullDesC, _L("No results.")); return; }
    iState[EFeedSearch] = ELoadOk;
    Notify(EChgFeed, EFeedSearch);
    }

void CRealModel::SuggestReady(TInt aReq, const yt::Vec<yt::Str>& aTexts)
    {
    if (aReq != iSuggestReq || !iQuery) return;
    iSuggest.ResetAndDestroy();
    for (size_t i = 0; i < aTexts.size() && iSuggest.Count() < 4; i++)
        {
        HBufC* t = NULL;
        TRAP_IGNORE(t = tc::ToUtf16L(aTexts[i]));
        if (!t) break;
        if (t->CompareF(*iQuery) == 0 || iSuggest.Append(t) != KErrNone) delete t;
        }
    Notify(EChgFeed, EFeedSearch);
    }

void CRealModel::PageReady(TInt aReq, TReqKind aKind, const yt::Page& aPage)
    {
    TInt feed = aKind == EReqRelated ? EFeedRelated : EFeedDetail;
    if (aReq != iReq[feed]) return;
    RPointerArray<CUiShelf> sh;
    CleanupStack::PushL(TCleanupItem(ResetShelves, &sh));
    // album tracks come without their own art: use the album's
    TRAPD(err, ShelvesL(aPage.shelves, sh, aPage.thumb.empty() ? NULL : &aPage.thumb));
    if (feed == EFeedDetail)
        {
        // the song list's next page (long playlists, Liked music)
        iDetailCont = yt::Str();
        iDetailContNew = EFalse;
        for (size_t i = 0; i < aPage.shelves.size(); i++)
            if (aPage.shelves[i].list && !aPage.shelves[i].cont.empty())
                {
                iDetailCont = aPage.shelves[i].cont;
                iDetailContNew = aPage.shelves[i].contNew;
                break;
                }
        LogF("detail page: %d shelves, more %d (new form %d)", (TInt)aPage.shelves.size(), iDetailCont.empty() ? 0 : 1, iDetailContNew);
        }
    if (err == KErrNone && (sh.Count() || feed == EFeedRelated)) SetFeed(feed, sh, ELoadOk);
    CleanupStack::PopAndDestroy();
    if (iState[feed] != ELoadOk)
        SetFeedError(feed, err != KErrNone ? _L("Could not load: out of memory") : _L("Nothing to show here."), KNullDesC);
    }

void CRealModel::PageMoreReady(TInt aReq, const yt::Vec<yt::Item>& aItems, const yt::Str& aCont, TBool aNew)
    {
    if (aReq != iDetailMoreReq) return;
    iDetailMoreReq = 0;
    iDetailCont = aCont;
    iDetailContNew = aNew;
    // the songs go to the page's biggest list shelf (the playlist's songs)
    CUiShelf* sh = NULL;
    RPointerArray<CUiShelf>& all = iShelves[EFeedDetail];
    for (TInt i = 0; i < all.Count(); i++)
        if (all[i]->iStyle == EShelfList && (!sh || all[i]->iItems.Count() > sh->iItems.Count())) sh = all[i];
    TInt added = 0;
    if (sh)
        for (size_t i = 0; i < aItems.size(); i++)
            {
            CUiItem* it = NULL;
            TRAPD(err, it = ItemL(aItems[i]));
            if (err != KErrNone) break;
            if (!it) continue;
            if (sh->iItems.Append(it) != KErrNone) { delete it; iDetailCont = yt::Str(); break; }
            added++;
            }
    else iDetailCont = yt::Str();
    if (added == 0) iDetailCont = yt::Str();     // never loop on empty pages
    LogF("detail more: +%d songs, %d in all, more %d", added, sh ? sh->iItems.Count() : 0, iDetailCont.empty() ? 0 : 1);
    Notify(EChgFeed, EFeedDetail);
    }

void CRealModel::QueueReady(TInt aReq, const yt::Vec<yt::Item>& aItems)
    {
    if (aReq != iNextReq) return;
    iNextReq = 0;
    RQItemArray q;
    for (size_t i = 0; i < aItems.size(); i++)
        {
        if (aItems[i].kind != yt::KSong && aItems[i].kind != yt::KVideo) continue;
        TQItem t;
        CService::ToQItem(aItems[i], t);
        if (q.Append(t) != KErrNone) break;
        }
    TInt err = KErrNone;
    if (iNextMode == ENextRadio)
        {
        const TQItem* cur = iPlayer->Current();
        if (cur && cur->iId == iNextFor) { TRAP(err, iPlayer->SetQueueTailL(q)); }
        }
    else if (iNextMode == ENextAppend)
        {
        TInt n = 0;
        TRAP(err, n = iPlayer->AppendItemsL(q));
        LogF("autoplay: %d songs added", n);
        }
    else if (q.Count())
        {
        TRAP(err, iPlayer->PlayQueueL(q, 0));
        }
    else
        Toast(_L("Could not load: empty"));
    q.Close();
    if (err != KErrNone) LogF("queue answer: %d", err);
    SyncPlayer(EFalse);
    }

void CRealModel::LyricsReady(TInt aReq, TBool aFound, const yt::Lyrics& aLyrics)
    {
    if (aReq != iLyricsReq) return;
    iLyricsReq = 0;
    delete iLyrics;
    iLyrics = NULL;
    iLyricsState = ELoadOk;
    if (aFound) KeepLyrics(aLyrics);
    if (aFound)
        {
        CUiLyrics* l = new CUiLyrics;
        if (l)
            {
            l->iSynced = aLyrics.synced;
            TRAPD(err, for (size_t i = 0; i < aLyrics.lines.size(); i++)
                           l->AppendL((TInt)aLyrics.lines[i].ms, aLyrics.lines[i].text.c_str()));
            if (err != KErrNone) { delete l; l = NULL; iLyricsState = ELoadError; }
            }
        iLyrics = l;
        }
    Notify(EChgLyrics);
    }

void CRealModel::LibraryReady(TInt aReq, TLibraryKind aKind, const yt::Vec<yt::Shelf>& aShelves, const yt::Str& /*aCont*/)
    {
    if (aReq != iLibReq) return;
    iLibReq = 0;
    if (aKind == ELibPlaylists)
        {
        iYtPlaylists.clear();
        for (size_t s = 0; s < aShelves.size(); s++)
            for (size_t i = 0; i < aShelves[s].items.size(); i++)
                if (aShelves[s].items[i].kind == yt::KPlaylist && !aShelves[s].items[i].id.empty())
                    iYtPlaylists.push_back(aShelves[s].items[i]);
        iHavePlaylists = ETrue;
        }
    if (iLibChoose)
        {
        iLibChoose = EFalse;
        if (!iDefer->IsActive()) iDefer->CallBack();            // the chooser is a modal dialog: not inside a net callback
        return;
        }
    if (iLibQuiet && aKind == ELibPlaylists) { iLibQuiet = EFalse; Notify(EChgLibrary); return; }
    iLibQuiet = EFalse;
    RPointerArray<CUiItem> items;
    CleanupStack::PushL(TCleanupItem(ResetItems, &items));
    for (size_t s = 0; s < aShelves.size(); s++)
        for (size_t i = 0; i < aShelves[s].items.size(); i++)
            {
            CUiItem* it = NULL;
            TRAPD(err, it = ItemL(aShelves[s].items[i]));
            if (it && items.Append(it) != KErrNone) delete it;
            }
    TInt key = aKind == ELibPlaylists ? EKeyYtPlaylists : aKind == ELibAlbums ? EKeyYtAlbums :
               aKind == ELibArtists ? EKeyYtArtists : EKeyYtSongs;
    const TDesC& title = aKind == ELibPlaylists ? _L("Your playlists") : aKind == ELibAlbums ? _L("Albums") :
                         aKind == ELibArtists ? _L("Artists") : _L("Songs");
    if (iHost) TRAP_IGNORE(iHost->HostListL(title, _L("Nothing here on your account yet."), items, key, EFalse));
    CleanupStack::PopAndDestroy();
    }

void CRealModel::AccountReady(TInt aReq, TBool aSignedIn, const yt::Account& aAccount)
    {
    if (aReq != iAccountReq) return;
    iAccountReq = 0;
    iHavePlaylists = EFalse;
    if (aSignedIn)
        {
        if (!iAuthQuiet)
            {
            HBufC* n = NULL;
            TRAP_IGNORE(n = tc::ToUtf16L(aAccount.name.empty() ? aAccount.handle : aAccount.name));
            TBuf<96> t(_L("Signed in as "));
            if (n) t.Append(n->Left(80));
            delete n;
            Toast(t);
            ReloadRoots();
            }
        }
    else
        Toast(_L("The sign-in cookie is not valid any more"));
    Notify(EChgLibrary);
    }

void CRealModel::ActionDone(TInt /*aReq*/, TReqKind aKind, TBool aOk, const yt::Str& /*aExtra*/)
    {
    if (aKind == EReqRate)
        {
        if (!aOk) Toast(_L("Not saved on the account"));
        }
    else if (aKind == EReqPlaylistAdd)
        {
        TBuf<48> t;
        if (aOk && iAddCount > 1) t.Format(_L("Added %d songs to the playlist"), iAddCount);
        else t.Copy(aOk ? _L("Added to the playlist") : _L("Not added to the playlist"));
        Toast(t);
        }
    else if (aKind == EReqPlaylistCreate)
        {
        iHavePlaylists = EFalse;
        Toast(aOk ? _L("Playlist made") : _L("Could not make the playlist"));
        }
    }

void CRealModel::ServiceError(TInt aReq, TReqKind aKind, const TDesC& aMsg)
    {
    if (iAlbumReq && aReq == iAlbumReq) { AlbumFixDone(NULL); return; }   // quietly: tried again later
    TBool offline = iSvc->Hub().Net().Offline();
    if (!offline) LogF("service error kind %d", aKind);
    for (TInt f = 0; f < EFeedCount; f++)
        if (iReq[f] == aReq)
            {
            if (offline)
                {
                if (iSvc->Settings().iOfflineMode) SetFeedError(f, _L("Offline mode is on. "), _L("The music on this phone still plays."));
                else SetFeedError(f, _L("No internet connection. "), _L("The music on this phone still plays."));
                WentOffline();
                }
            else SetFeedError(f, f == EFeedSearch ? _L("Search failed: ") : _L("Could not load: "), aMsg);
            return;
            }
    TBuf<128> t;
    if (aReq == iDetailMoreReq)
        {
        iDetailMoreReq = 0;
        iDetailCont = yt::Str();          // show what came; no retry loop
        Notify(EChgFeed, EFeedDetail);
        t.Copy(_L("Could not load more: "));
        }
    else if (aReq == iMoreReq)
        {
        iMoreReq = 0;
        Notify(EChgFeed, aKind == EReqSearchMore ? EFeedSearch : EFeedHome);
        t.Copy(_L("Could not load more: "));
        }
    else if (aReq == iLyricsReq)
        {
        iLyricsReq = 0;
        iLyricsState = ELoadError;
        Notify(EChgLyrics);
        return;
        }
    else if (aReq == iNextReq)
        {
        iNextReq = 0;
        if (iNextMode != ENextPlay) return;       // radio / autoplay: quietly
        t.Copy(_L("Could not load: "));
        }
    else if (aReq == iLibReq)
        {
        iLibReq = 0;
        iLibChoose = EFalse;
        t.Copy(_L("Could not load: "));
        }
    else if (aReq == iAccountReq)
        {
        iAccountReq = 0;
        if (iAuthQuiet) return;                   // offline at start: stay signed in, try later
        t.Copy(_L("Sign-in: "));
        }
    else if (aKind == EReqRate) t.Copy(_L("Not saved on the account: "));
    else if (aKind == EReqPlaylistAdd) t.Copy(_L("Not added: "));
    else if (aKind == EReqPlaylistCreate) t.Copy(_L("Could not make it: "));
    else return;                                  // suggestions etc.
    if (offline) { if (!iSvc->Settings().iOfflineMode) Toast(_L("Offline: no network")); return; }   // one short line, no details
    t.Append(aMsg.Left(t.MaxLength() - t.Length()));
    Toast(t);
    }

// ------------------------------------------------------------------ player
// the video plays inside the player: the player's buttons and slider are the video's then
TBool CRealModel::VideoOn() { return iVideoMode && iVideoMode->Shown() && iVideoMode->Bare(); }
TInt CRealModel::PositionMs() { return VideoOn() ? iVideoMode->PositionMs() : iPlayer->PositionMs(); }
TInt CRealModel::DurationMs() { return VideoOn() ? iVideoMode->DurationMs() : iPlayer->DurationMs(); }
TInt CRealModel::AvailableMs() { return VideoOn() ? iVideoMode->PositionMs() : iPlayer->AvailableMs(); }
void CRealModel::VideoText(TDes& aOut) { aOut.Zero(); if (VideoOn()) iVideoMode->Text(aOut); }

TInt CRealModel::PlayState()
    {
    if (VideoOn()) return iVideoMode->HasVideo() ? (iVideoMode->Playing() ? EUiPlaying : EUiPaused)
                                                   : (iVideoMode->Held() ? EUiPaused : EUiLoading);
    if (!iCurrent) return EUiStopped;
    switch (iPlayer->State())
        {
        case EPlayLoading: return EUiLoading;
        case EPlayPlaying: return EUiPlaying;
        case EPlayPaused: return EUiPaused;
        case EPlayError: return EUiError;
        default: return EUiStopped;
        }
    }

// mirror the player's queue / current song as CUiItems; notifies when they changed
void CRealModel::SyncPlayer(TBool aForce)
    {
    const CQueue& q = iPlayer->Queue();
    TBool same = !aForce && q.Count() == iQueue.Count();
    for (TInt i = 0; same && i < q.Count(); i++)
        if (!SameId(*iQueue[i]->iId, q.At(i).iId)) same = EFalse;
    TInt what = 0;
    if (!same)
        {
        RPointerArray<CUiItem> nq;
        TRAPD(err, for (TInt i = 0; i < q.Count(); i++)
                       {
                       CUiItem* it = ItemL(q.At(i));
                       if (nq.Append(it) != KErrNone) { delete it; User::Leave(KErrNoMemory); }
                       });
        if (err == KErrNone)
            {
            iQueue.ResetAndDestroy();
            for (TInt i = 0; i < nq.Count(); i++)
                if (iQueue.Append(nq[i]) != KErrNone) delete nq[i];   // ResetAndDestroy freed the array: Append can fail
            nq.Close();
            }
        else nq.ResetAndDestroy();
        what |= EChgQueue;
        }
    const TQItem* cur = q.Current();
    if (!cur)
        {
        if (iCurrent) { delete iCurrent; iCurrent = NULL; what |= EChgPlayer; }
        }
    else if (aForce || !iCurrent || !SameId(*iCurrent->iId, cur->iId))
        {
        CUiItem* c = NULL;
        TRAPD(err, c = ItemL(*cur));
        if (c)
            {
            delete iCurrent;
            iCurrent = c;
            what |= EChgPlayer | EChgLyrics;
            }
        }
    if (what) Notify(what);
    }

void CRealModel::ScrobbleTick()
    {
    if (!iSvc->HasScrobbler()) return;
    TInt pos = iPlayer->PositionMs();
    iSvc->Scrobbler().Tick(iPlayer->Current(), iPlayer->State() == EPlayPlaying, pos, iPlayer->DurationMs());
    }

void CRealModel::PlayerStateChanged(TPlayerState aState)
    {
    if (aState == EPlayPaused) SaveResume();
    if (iVideoMode && (aState == EPlayPlaying || aState == EPlayLoading)) iVideoMode->SongPlays();
    UpdateCard();
    ScrobbleTick();
    TInt chg = EChgPlayer;
    TInt has = iPlayer->SoundFx().Has();
    if (has != iEqHas) { iEqHas = has; chg |= EChgEq; }   // the first song showed what the phone offers
    Notify(chg);
    }

// ---- equaliser
TBool CRealModel::Eq(TUiEq& aOut)
    {
    CSoundFx& fx = iPlayer->SoundFx();
    const yt::EqConfig& c = fx.Config();
    aOut.iOn = c.on;
    aOut.iPreset = c.preset;
    TInt lv[yt::kEqBands];
    yt::EqLevels(c, lv);
    for (TInt i = 0; i < KUiEqBands; i++) { aOut.iLevel[i] = lv[i]; aOut.iHz[i] = yt::kEqHz[i]; }
    // the sliders go to +-12 dB, or less when the phone's own limits are narrower
    aOut.iMinMb = -1200;
    aOut.iMaxMb = 1200;
    if (fx.MaxMb() > fx.MinMb())
        {
        if (fx.MinMb() > aOut.iMinMb) aOut.iMinMb = fx.MinMb();
        if (fx.MaxMb() < aOut.iMaxMb) aOut.iMaxMb = fx.MaxMb();
        }
    aOut.iBass = c.bass;
    aOut.iWide = c.wide;
    aOut.iLoud = c.loud;
    aOut.iHas = fx.Has();
    if (aOut.iHas >= 0) aOut.iHas |= EUiEqBands;   // the app's own equaliser always has its bands
    aOut.iPhoneBands = fx.PhoneBands();
    return ETrue;
    }

void CRealModel::SetEq(TInt aWhat, TInt aArg, TInt aValue)
    {
    CSoundFx& fx = iPlayer->SoundFx();
    yt::EqConfig c = fx.Config();
    TBool save = ETrue;
    switch (aWhat)
        {
    case EEqSetOn: c.on = aValue != 0; break;
    case EEqSetPreset:
        if (aValue < 0 || aValue >= yt::EqPresetCount()) return;
        c.preset = aValue;
        c.on = true;                    // picking a sound means wanting it
        break;
    case EEqSetBand:
        {
        if (aArg < 0 || aArg >= KUiEqBands) return;
        TUiEq u;
        Eq(u);
        yt::EqSetBand(c, aArg, aValue, u.iMinMb, u.iMaxMb);
        c.on = true;
        save = EFalse;                  // live while the finger moves; EEqCommit saves
        break;
        }
    case EEqSetBass: c.bass = aValue != 0; if (c.bass) c.on = true; break;
    case EEqSetWide:                    // aArg 1: the finger is still on the slider (EEqCommit saves)
        c.wide = aValue < 0 ? 0 : (aValue > 100 ? 100 : aValue);
        if (c.wide) c.on = true;
        save = aArg == 0;
        break;
    case EEqSetLoud: c.loud = aValue != 0; if (c.loud) c.on = true; break;
    case EEqSetReset:
        {
        TBool on = c.on;
        yt::EqDefaults(c);
        c.on = on;
        break;
        }
    case EEqCommit: fx.Flush(); SaveEq(); return;
    default: return;
        }
    fx.SetConfig(c, !save);             // while the finger moves: sent a few times a second
    ApplySoftEq();
    if (save) SaveEq();
    Notify(EChgEq);
    }

// The app's own equaliser runs on the songs it decodes itself (FLAC and other hi-res files, Ogg,
// Opus, MP3): the IEM profile's filters plus the 8 sliders, with an automatic preamp. Streamed
// songs (AAC) play through the phone's player: they get the phone's equaliser, with the
// profile's curve added to the sliders there.
void CRealModel::ApplySoftEq()
    {
    const yt::EqConfig& c = iPlayer->SoundFx().Config();
    yt::PeqSet s;
    if (c.on)
        {
        for (TInt i = 0; i < iEqProfileSet.n; i++)
            {
            const yt::PeqFilter& f = iEqProfileSet.f[i];
            s.Add(f.type, f.hz, f.gainCb, f.q1000);
            }
        TInt lv[yt::kEqBands];
        yt::EqLevels(c, lv);
        yt::PeqAddGraphic(lv, s);
        }
    PcmSetEq(s);
    if (iEqProfileSet.n > 0)
        {
        TInt mb[yt::kEqBands];
        for (TInt b = 0; b < yt::kEqBands; b++) mb[b] = yt::PeqResponseCb(iEqProfileSet, 48000, yt::kEqHz[b]);
        iPlayer->SoundFx().SetProfileMb(mb);
        }
    else iPlayer->SoundFx().SetProfileMb(NULL);
    }

_LIT(KEqDirName, "eq\\");
// a built-in starting point for V-shaped IEMs (one dynamic driver + one BA, like the KZ Thunder):
// a little less deep bass, fuller mids, softer upper treble. Tuned by reasoning, not measured.
_LIT(KEqBuiltinV, "*V-shape balance (built in)");
static const char KEqBuiltinVText[] =
    "Filter 1: ON LSC Fc 90 Hz Gain -2.5 dB Q 0.70\n"
    "Filter 2: ON PK Fc 1800 Hz Gain 1.5 dB Q 0.90\n"
    "Filter 3: ON PK Fc 6500 Hz Gain -2.0 dB Q 2.00\n"
    "Filter 4: ON HSC Fc 10000 Hz Gain -1.5 dB Q 0.70\n";

void CRealModel::LoadEqProfile()
    {
    iEqProfileSet = yt::PeqSet();
    CSettings& st = iSvc->Settings();
    if (st.iEqProfile.Length() == 0) return;
    if (st.iEqProfile == KEqBuiltinV)
        {
        yt::PeqParseApo(KEqBuiltinVText, (TInt)sizeof(KEqBuiltinVText) - 1, iEqProfileSet);
        return;
        }
    TFileName path(st.Dir());
    path.Append(KEqDirName);
    if (path.Length() + st.iEqProfile.Length() > path.MaxLength()) return;
    path.Append(st.iEqProfile);
    RFile f;
    if (f.Open(iFs, path, EFileRead | EFileShareAny) != KErrNone) { LogLine("eq profile: file gone"); return; }
    TInt size = 0;
    f.Size(size);
    if (size > 0 && size <= 32768)
        {
        HBufC8* b = HBufC8::New(size);
        if (b)
            {
            TPtr8 p = b->Des();
            if (f.Read(p) == KErrNone)
                yt::PeqParseApo((const char*)p.Ptr(), p.Length(), iEqProfileSet);
            delete b;
            }
        }
    f.Close();
    LogF("eq profile: %d filters", iEqProfileSet.n);
    }

void CRealModel::ChooseEqProfileL()
    {
    CSettings& st = iSvc->Settings();
    TFileName dir(st.Dir());
    dir.Append(KEqDirName);
    iFs.MkDirAll(dir);                  // so the folder is there to copy files into
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(8);
    CleanupStack::PushL(o);
    o->AppendL(_L("None"));
    o->AppendL(KEqBuiltinV().Mid(1));
    CDir* list = NULL;
    TFileName mask(dir);
    mask.Append(_L("*.txt"));
    if (iFs.GetDir(mask, KEntryAttNormal, ESortByName, list) == KErrNone && list)
        {
        for (TInt i = 0; i < list->Count() && i < 60; i++)
            {
            const TDesC& n = (*list)[i].iName;
            if (n.Length() <= st.iEqProfile.MaxLength()) o->AppendL(n);
            }
        delete list;
        }
    TInt k = Choose(_L("IEM profile"), *o);
    if (k >= 0)
        {
        if (k == 0) st.iEqProfile.Zero();
        else if (k == 1) st.iEqProfile.Copy(KEqBuiltinV);
        else st.iEqProfile.Copy((*o)[k]);
        st.Save();
        LoadEqProfile();
        if (k > 0 && iEqProfileSet.n == 0)
            {
            st.iEqProfile.Zero();
            st.Save();
            Toast(_L("No filters found in that file"));
            }
        else
            {
            // a profile means wanting the equaliser on
            yt::EqConfig c = iPlayer->SoundFx().Config();
            if (k > 0 && !c.on) { c.on = true; iPlayer->SoundFx().SetConfig(c); SaveEq(); }
            Toast(k == 0 ? _L("IEM profile off") : _L("IEM profile on"));
            }
        ApplySoftEq();
        Notify(EChgEq);
        }
    CleanupStack::PopAndDestroy(o);
    }

void CRealModel::SaveEq()
    {
    char buf[128];
    TInt n = yt::EqFormat(iPlayer->SoundFx().Config(), buf, sizeof(buf));
    if (n <= 0) return;
    CSettings& st = iSvc->Settings();
    TPtrC8 txt((const TUint8*)buf, n);
    if (st.iEq == txt) return;
    st.iEq = txt.Left(st.iEq.MaxLength());
    st.Save();
    }

void CRealModel::PlayerPosition(TInt aPosMs, TInt /*aDurMs*/, TInt /*aAvailMs*/)
    {
    TInt sec = aPosMs / 1000;
    if (sec == iLastSec) return;
    iLastSec = sec;
    if (sec % 15 == 0) SaveResume();
    ScrobbleTick();
    if (iFg) Notify(EChgPosition);       // nothing to draw with the app in the background
    }

void CRealModel::PlayerTrackEnded(const TQItem& /*aItem*/) {}

void CRealModel::PlayerError(TInt aCode, const TDesC& /*aMsg*/)
    {
    LogF("player error %d", aCode);
    Notify(EChgPlayer);
    }

void CRealModel::PlayerTrackChanged(TInt /*aIndex*/, const TQItem& /*aItem*/)
    {
    if (iVideoMode) iVideoMode->TrackChanged();
    iLastSec = -1;
    delete iLyrics;
    iLyrics = NULL;
    iLyricsState = ELoadNone;
    iLyricsFor.Zero();
    if (iLyricsReq) { iSvc->Cancel(iLyricsReq); iLyricsReq = 0; }
    SyncPlayer(EFalse);
    ScrobbleTick();
    UpdateCard();
    Notify(EChgPlayer | EChgLyrics | EChgQueue);
    }

void CRealModel::PlayerChanged()
    {
    SyncPlayer(EFalse);
    if (iFg && iPlayer->State() == EPlayLoading) Notify(EChgPosition);   // buffering %
    }

void CRealModel::PlayerVolumeChanged(TInt aStep)
    {
    CSettings& st = iSvc->Settings();
    if (st.iVolumeStep != aStep) { st.iVolumeStep = aStep; st.Save(); }
    if (!iStarted) return;
    if (!VmBare())                      // the graphics-chip screens show a slider
        {
        TBuf<32> t;
        t.Format(_L("Volume %d / 10"), aStep);
        Toast(t);
        }
    Notify(EChgPlayer | EChgVolume);
    }

void CRealModel::PlayerNeedMore(const TQItem& aLast)
    {
    if (!iSvc->Settings().iAutoplay || iNextReq) return;
    if (aLast.iPath.Length() || iSvc->Hub().Net().Offline()) return;   // phone's own music / offline: no radio
    TBuf8<24> id;
    id.Copy(aLast.iId);
    iNextMode = ENextAppend;
    iNextReq = Max(0, iSvc->Next(id));
    }

// Settings > Headset button test: show what the phone passed on (wired remote, earbuds, rocker)
void CRealModel::PlayerButton(const TDesC& aWhat)
    {
    if (iButtonTest) Toast(aWhat);
    }

// ------------------------------------------------------------------ albums of folder dumps
// Files copied from a download tool often carry the folder's name as their album ("Hi-Res songs"),
// so the Albums pages showed one album of everything. Such songs get their real album (the movie or
// the artist's album) from a YouTube Music song search, once, kept in albums.txt, so it also holds
// offline. A set counts as a folder dump when its album tag is empty or the folder's own name, and it
// has 12 songs or more by 4 artists or more (a real album's folder has one artist, or few songs).
_LIT(KAlbumFile, "albums.txt");

void CRealModel::AlbumFixLoadL()
    {
    if (iAlbumLoaded) return;
    iAlbumLoaded = ETrue;
    if (!iAlbumIds) iAlbumIds = new (ELeave) CDesCArrayFlat(32);
    if (!iAlbumNames) iAlbumNames = new (ELeave) CDesCArrayFlat(32);
    TFileName path(iSvc->Settings().Dir());
    path.Append(KAlbumFile);
    RFile f;
    if (f.Open(iFs, path, EFileRead | EFileShareAny) != KErrNone) return;
    TInt size = 0;
    f.Size(size);
    if (size > 0 && size < 512 * 1024)
        {
        HBufC8* b = HBufC8::NewLC(size);
        TPtr8 p = b->Des();
        if (f.Read(p) == KErrNone)
            {
            TPtrC8 rest(p);
            while (rest.Length())
                {
                TInt nl = rest.Locate('\n');
                TPtrC8 line = nl >= 0 ? rest.Left(nl) : rest;
                rest.Set(nl >= 0 ? rest.Mid(nl + 1) : TPtrC8());
                TInt tab = line.Locate('\t');
                if (tab <= 0 || tab > 20) continue;
                TBuf<20> id;
                id.Copy(line.Left(tab));
                TBuf<120> name;
                tc::ToUtf16(line.Mid(tab + 1).Left(300), name);
                iAlbumIds->AppendL(id);
                iAlbumNames->AppendL(name);
                }
            }
        CleanupStack::PopAndDestroy(b);
        }
    f.Close();
    LogF("albums: %d looked up before", iAlbumIds->Count());
    }

void CRealModel::AlbumFixSave()
    {
    if (!iAlbumIds) return;
    TFileName path(iSvc->Settings().Dir());
    path.Append(KAlbumFile);
    RFile f;
    if (f.Replace(iFs, path, EFileWrite) != KErrNone) return;
    for (TInt i = 0; i < iAlbumIds->Count(); i++)
        {
        TBuf8<20> id;
        id.Copy((*iAlbumIds)[i]);
        yt::Str n = tc::ToUtf8((*iAlbumNames)[i]);
        f.Write(id);
        f.Write(_L8("\t"));
        f.Write(TPtrC8((const TUint8*)n.data(), (TInt)n.size()));
        f.Write(_L8("\n"));
        }
    f.Close();
    }

TBool CRealModel::AlbumSuspect(TInt aIndex)
    {
    CLocalScan& ls = iSvc->Local();
    const CLocalSong& s = ls.At(aIndex);
    if (!s.iPath) return EFalse;
    TInt sl = s.iPath->LocateReverse('\\');
    if (sl <= 0) return EFalse;
    TPtrC dir = s.iPath->Left(sl);
    TInt sl2 = dir.LocateReverse('\\');
    TPtrC folder = sl2 >= 0 ? dir.Mid(sl2 + 1) : dir;
    TPtrC album = s.iAlbum ? TPtrC(*s.iAlbum) : TPtrC();
    if (album.Length() && album.CompareF(folder) != 0) return EFalse;    // a real album name
    // the set: the same folder and album tag
    TInt songs = 0;
    CDesCArrayFlat* artists = new CDesCArrayFlat(8);
    if (!artists) return EFalse;
    for (TInt i = 0; i < ls.Count() && songs < 400; i++)
        {
        const CLocalSong& o = ls.At(i);
        if (!o.iPath || o.iPath->Length() < sl + 1 || o.iPath->Left(sl + 1).CompareF(s.iPath->Left(sl + 1)) != 0) continue;
        TPtrC oa = o.iAlbum ? TPtrC(*o.iAlbum) : TPtrC();
        if (oa.CompareF(album) != 0) continue;
        songs++;
        if (o.iArtist && artists->Count() < 4)
            {
            TInt at;
            if (artists->FindIsq(*o.iArtist, at, ECmpFolded) != 0) TRAP_IGNORE(artists->InsertIsqL(*o.iArtist, ECmpFolded));
            }
        }
    TBool dump = songs >= 12 && artists->Count() >= 4;
    delete artists;
    return dump;
    }

void CRealModel::AlbumSuspectsL()
    {
    CLocalScan& ls = iSvc->Local();
    if (iAlbumSuspGen == ls.Gen()) return;
    iAlbumSuspects.Reset();
    for (TInt i = 0; i < ls.Count(); i++)
        {
        const CLocalSong& s = ls.At(i);
        if (!s.iPath) continue;
        TInt sl = s.iPath->LocateReverse('\\');
        if (sl <= 0) continue;
        TPtrC dir = s.iPath->Left(sl);
        TInt sl2 = dir.LocateReverse('\\');
        TPtrC folder = sl2 >= 0 ? dir.Mid(sl2 + 1) : dir;
        if (s.iAlbum && s.iAlbum->Length() && s.iAlbum->CompareF(folder) != 0) continue;
        if (AlbumSuspect(i)) iAlbumSuspects.AppendL(i);
        }
    iAlbumSuspGen = ls.Gen();
    LogF("albums: %d songs with a folder name as their album", iAlbumSuspects.Count());
    }

void CRealModel::AlbumFixApply()
    {
    if (!iSvc->HasLocal() || !iAlbumIds) return;
    CLocalScan& ls = iSvc->Local();
    if (ls.Scanning()) return;
    TRAPD(serr, AlbumSuspectsL());
    if (serr != KErrNone) return;
    TInt set = 0;
    for (TInt q = 0; q < iAlbumSuspects.Count(); q++)
        {
        TInt i = iAlbumSuspects[q];
        CLocalSong& s = const_cast<CLocalSong&>(ls.At(i));
        TInt at = -1;
        for (TInt k = 0; k < iAlbumIds->Count(); k++) if ((*iAlbumIds)[k] == s.iId) { at = k; break; }
        if (at < 0 || (*iAlbumNames)[at].Length() == 0) continue;
        if (s.iAlbumFix && *s.iAlbumFix == (*iAlbumNames)[at]) continue;
        HBufC* n = (*iAlbumNames)[at].Alloc();
        if (!n) break;
        delete s.iAlbumFix;
        s.iAlbumFix = n;
        set++;
        }
    if (set)
        {
        for (TInt k = 0; k < 10; k++) iLocGGen[k] = 0;   // the album groups again
        LogF("albums: %d songs moved to their real album", set);
        Notify(EChgLibrary);
        }
    }

TInt CRealModel::AlbumTimerCb(TAny* aSelf)
    {
    CRealModel* m = (CRealModel*)aSelf;
    if (m->iAlbumReq && (TUint)(User::NTickCount() - m->iAlbumAt) > 20000)
        {
        m->iAlbumReq = 0;                  // a search of the user's replaced it: go on with the next
        m->iAlbumSong.Zero();
        }
    m->iAlbumTimer->Cancel();
    m->AlbumFixKick();
    return 0;
    }

void CRealModel::AlbumFixKick()
    {
    if (iAlbumReq || !iSvc->HasLocal()) return;
    CLocalScan& ls = iSvc->Local();
    if (ls.Scanning()) return;
    TRAPD(err, AlbumFixLoadL());
    if (err != KErrNone || !iAlbumIds) return;
    AlbumFixApply();
    if (iSvc->Settings().iOfflineMode || iSvc->Hub().Net().Offline()) return;   // later, when online
    for (TInt q = 0; q < iAlbumSuspects.Count(); q++)
        {
        TInt i = iAlbumSuspects[q];
        const CLocalSong& s = ls.At(i);
        TBool known = EFalse;
        for (TInt k = 0; k < iAlbumIds->Count() && !known; k++) if ((*iAlbumIds)[k] == s.iId) known = ETrue;
        if (known) continue;
        TBuf<200> q;
        if (s.iTitle) q.Append(s.iTitle->Left(120));
        if (s.iArtist && s.iArtist->CompareF(_L("Unknown artist")) != 0) { q.Append(' '); q.Append(s.iArtist->Left(70)); }
        if (!q.Length()) continue;
        iAlbumSong.Copy(s.iId);
        iAlbumReq = iSvc->LookupSong(q);
        if (iAlbumReq <= 0) { iAlbumReq = 0; return; }
        iAlbumAt = User::NTickCount();
        if (!iAlbumTimer) iAlbumTimer = CPeriodic::New(CActive::EPriorityLow);
        if (iAlbumTimer && !iAlbumTimer->IsActive()) iAlbumTimer->Start(21000000, 21000000, TCallBack(AlbumTimerCb, this));
        return;
        }
    }

// the answer to a lookup: the first song result with an album, preferring one whose title matches
void CRealModel::AlbumFixDone(const yt::Vec<yt::Item>* aItems)
    {
    TBuf<16> id(iAlbumSong);
    iAlbumReq = 0;
    iAlbumSong.Zero();
    if (!iSvc->HasLocal() || !id.Length()) return;
    TInt idx = -1;
    for (TInt i = 0; i < iSvc->Local().Count(); i++) if (iSvc->Local().At(i).iId == id) { idx = i; break; }
    if (idx < 0) return;
    const CLocalSong& s = iSvc->Local().At(idx);
    TBuf<120> album;
    if (aItems)
        {
        TInt pick = -1;
        for (size_t i = 0; i < aItems->size(); i++)
            {
            const yt::Item& it = (*aItems)[i];
            if (it.album.empty()) continue;
            if (pick < 0) pick = (TInt)i;
            TBuf<120> rt;
            tc::ToUtf16(it.title, rt);
            TBool same = s.iTitle && rt.FindF(s.iTitle->Left(Min(20, s.iTitle->Length()))) >= 0;
            if (same) { pick = (TInt)i; break; }
            }
        if (pick >= 0) tc::ToUtf16((*aItems)[pick].album, album);
        }
    else return;                         // failed (network): asked again later
    TRAPD(err, iAlbumIds->AppendL(s.iId); iAlbumNames->AppendL(album));
    if (err != KErrNone) return;
    AlbumFixSave();
    AlbumFixApply();
    if (iAlbumTimer)                      // the next one in a moment, gently
        {
        iAlbumTimer->Cancel();
        iAlbumTimer->Start(1500000, 21000000, TCallBack(AlbumTimerCb, this));
        }
    }

// ---- karaoke mode: the lyrics full screen, and the singer's voice turned down where the app's own
// player plays the song (phone FLAC, MP3, Ogg, Opus; not YouTube's AAC, not M4A / ALAC / WMA files)
void CRealModel::KaraokeOpenL()
    {
    if (iKaraoke) return;
    iKaraoke = CKaraokeView::NewL(*this);
    KaraokeVoiceNow(ETrue);
    }

void CRealModel::KaraokeVoiceNow(TBool aOn)
    {
    iKaraokeVoice = aOn;
    PcmSetVocalCut(aOn ? 100 : 0);
    // a phone MP3 that the phone's own player plays: open it again in the app's player, where the
    // cut works (at the same point)
    const TQItem* c = iPlayer->Current();
    if (aOn && c && c->iPath.Length() > 4 && c->iPath.Right(4).CompareF(_L(".mp3")) == 0 &&
        !iPlayer->OnOwnPath() && iPlayer->State() == EPlayPlaying)
        iPlayer->ReopenHere();
    LogF("karaoke: voice %s", aOn ? "down" : "as recorded");
    }

TInt CRealModel::KaraokePosMs() { return iPlayer->PositionMs(); }
TInt CRealModel::KaraokeDurMs() { return iPlayer->DurationMs(); }

void CRealModel::KaraokeTitle(TDes& aTitle)
    {
    aTitle.Zero();
    const TQItem* c = iPlayer->Current();
    if (!c) return;
    aTitle.Append(c->iTitle.Left(aTitle.MaxLength() / 2));
    if (c->iArtist.Length()) { aTitle.Append(KTechSep); aTitle.Append(c->iArtist.Left(aTitle.MaxLength() - aTitle.Length())); }
    }

TInt CRealModel::KaraokeVoice()
    {
    TPlayerState st = iPlayer->State();
    if (st == EPlayLoading) return iKaraokeVoice ? EKvCut : EKvOff;
    if (!iPlayer->OnOwnPath()) return EKvNotHere;
    if (!iKaraokeVoice) return EKvOff;
    return PcmVocalMono() ? EKvMono : EKvCut;
    }

void CRealModel::KaraokeToggleVoice() { KaraokeVoiceNow(!iKaraokeVoice); }

void CRealModel::KaraokeClosed()
    {
    delete iKaraoke;
    iKaraoke = NULL;
    iKaraokeVoice = EFalse;
    PcmSetVocalCut(0);                  // (a song that moved to the app's player stays there until it ends)
    }

void CRealModel::AboutClosed()
    {
    delete iAbout;
    iAbout = NULL;
    }

void CRealModel::PlayerSleepFired()
    {
    iSleepEnd = TTime(0);
    iSleepAtEnd = EFalse;
    Toast(_L("Sleep timer: paused"));
    Notify(EChgPlayer);
    }

TInt CRealModel::Lyrics(const CUiLyrics*& aLyrics)
    {
    aLyrics = iLyrics;
    const TQItem* cur = iPlayer->Current();
    if (!cur) return ELoadNone;
    if (iLyricsFor != cur->iId)
        {
        // on demand: the first time a player tab wants them for this song
        iLyricsFor = cur->iId;
        delete iLyrics;
        iLyrics = NULL;
        aLyrics = NULL;
        if (LyricsFromFile(*cur))
            {
            iLyricsReq = 0;
            iLyricsState = ELoadOk;
            aLyrics = iLyrics;
            return iLyricsState;
            }
        TInt secs = cur->iDurSecs ? cur->iDurSecs : iPlayer->DurationMs() / 1000;
        iLyricsReq = iSvc->Lyrics(cur->iTitle, cur->iArtist, cur->iAlbum, secs);
        iLyricsState = iLyricsReq > 0 ? ELoadBusy : ELoadError;
        }
    return iLyricsState;
    }

// where lyrics are kept: <data dir>lyrics\<song id>.lrc (":" in ids becomes "_")
static void LyricsCachePath(const TDesC& aDir, const TDesC& aId, TFileName& aOut)
    {
    aOut.Copy(aDir);
    aOut.Append(_L("lyrics\\"));
    for (TInt i = 0; i < aId.Length() && aOut.Length() < aOut.MaxLength() - 5; i++)
        {
        TChar c = aId[i];
        aOut.Append(c == ':' || c == '\\' || c == '/' || c == '?' || c == '*' ? TChar('_') : c);
        }
    aOut.Append(_L(".lrc"));
    }

static TBool ReadLrcFile(RFs& aFs, const TDesC& aPath, yt::Lyrics& aOut)
    {
    RFile f;
    if (f.Open(aFs, aPath, EFileRead | EFileShareAny) != KErrNone) return EFalse;
    TInt size = 0;
    f.Size(size);
    TBool ok = EFalse;
    if (size > 0 && size <= 256 * 1024)
        {
        HBufC8* b = HBufC8::New(size);
        if (b)
            {
            TPtr8 p = b->Des();
            if (f.Read(p) == KErrNone)
                ok = yt::ParseLrc(yt::Str((const char*)p.Ptr(), (size_t)p.Length()), aOut) && aOut.lines.size() > 0;
            delete b;
            }
        }
    f.Close();
    return ok;
    }

// lyrics without the network: an .lrc next to a song on the phone ("Song.flac" -> "Song.lrc"), else
// the lyrics found online earlier (kept in the data folder). Fills iLyrics.
TBool CRealModel::LyricsFromFile(const TQItem& aItem)
    {
    yt::Lyrics ly;
    TBool ok = EFalse;
    if (aItem.iPath.Length() > 0)
        {
        TFileName side(aItem.iPath);
        TInt dot = side.LocateReverse('.');
        if (dot > 0) { side.SetLength(dot); side.Append(_L(".lrc")); ok = ReadLrcFile(iFs, side, ly); }
        }
    if (!ok)
        {
        TFileName kept;
        LyricsCachePath(iSvc->Settings().Dir(), aItem.iId, kept);
        ok = ReadLrcFile(iFs, kept, ly);
        }
    if (!ok) return EFalse;
    CUiLyrics* l = new CUiLyrics;
    if (!l) return EFalse;
    l->iSynced = ly.synced;
    TRAPD(err, for (size_t i = 0; i < ly.lines.size(); i++) l->AppendL((TInt)ly.lines[i].ms, ly.lines[i].text.c_str()));
    if (err != KErrNone) { delete l; return EFalse; }
    delete iLyrics;
    iLyrics = l;
    LogF("lyrics: from a file, %d lines", (TInt)ly.lines.size());
    return ETrue;
    }

void CRealModel::KeepLyrics(const yt::Lyrics& aLy)
    {
    if (iLyricsFor.Length() == 0 || aLy.lines.size() == 0) return;
    TFileName path;
    LyricsCachePath(iSvc->Settings().Dir(), iLyricsFor, path);
    iFs.MkDirAll(path);
    yt::Str t = yt::FormatLrc(aLy);
    RFile f;
    if (f.Replace(iFs, path, EFileWrite) != KErrNone) return;
    f.Write(TPtrC8((const TUint8*)t.data(), (TInt)t.size()));
    f.Close();
    }

TBool CRealModel::Liked(const CUiItem& aItem)
    {
    TBuf<24> id;
    tc::ToUtf16(*aItem.iId, id);
    return iSvc->Library().IsLiked(id);
    }

// ------------------------------------------------------------------ play
void CRealModel::PlayItemsL(const RPointerArray<CUiItem>& aItems, TInt aIndex, TBool aShuffle)
    {
    if (!aShuffle && aIndex >= 0 && aIndex < aItems.Count() && IsVd(*aItems[aIndex]->iId))
        {
        TInt v = VideoOf(*aItems[aIndex]);
        if (v >= 0 && iVidDl->State(v) == CVideoDl::ESaved) PlaySavedL(v);
        else Toast(_L("This video is not on the phone yet"));
        return;
        }
    TInt page = iHost ? iHost->HostPageType() : EPageList;
    // the phone's own songs have no radio: the rest of their list follows wherever they were tapped
    TBool local = aIndex >= 0 && aIndex < aItems.Count() && aItems[aIndex]->iId->Left(4) == _L8("loc:");
    TBool list = aItems.Count() > 1 && (page == EPageList || page == EPageDetail || aShuffle || local);
    if (!list)
        {
        if (aIndex >= 0 && aIndex < aItems.Count() && aItems[aIndex]->IsTrack()) PlayRadioL(*aItems[aIndex]);
        return;
        }
    RQItemArray q;
    CleanupClosePushL(q);
    TInt start = 0;
    for (TInt i = 0; i < aItems.Count(); i++)
        {
        if (!aItems[i]->IsTrack() || IsVd(*aItems[i]->iId)) continue;
        if (i == aIndex) start = q.Count();
        TQItem t;
        ToQ(*aItems[i], t);
        q.AppendL(t);
        }
    if (aShuffle)
        {
        TInt64 seed = User::TickCount();
        for (TInt i = q.Count() - 1; i > 0; i--)
            {
            TInt j = Math::Rand(seed) % (i + 1);
            TQItem t = q[i]; q[i] = q[j]; q[j] = t;
            }
        start = 0;
        }
    if (q.Count()) iPlayer->PlayQueueL(q, start);
    CleanupStack::PopAndDestroy(&q);
    SyncPlayer(EFalse);
    }

// a single song: play it now, its radio fills the queue (pys60 play_radio)
void CRealModel::PlayRadioL(const CUiItem& aItem)
    {
    RQItemArray q;
    CleanupClosePushL(q);
    TQItem t;
    ToQ(aItem, t);
    q.AppendL(t);
    iPlayer->PlayQueueL(q, 0);
    CleanupStack::PopAndDestroy(&q);
    SyncPlayer(EFalse);
    if (t.iPath.Length()) return;           // a file on the phone has no radio
    iNextFor = t.iId;
    iNextMode = ENextRadio;
    iNextReq = Max(0, iSvc->Next(*aItem.iId));
    }

void CRealModel::PlayPlaylist(const CUiItem& aItem)
    {
    if (!aItem.iPlid) return;
    TBuf<96> t(_L("Loading "));
    t.Append(aItem.iTitle->Left(80));
    Toast(t);
    iNextMode = ENextPlay;
    iNextReq = Max(0, iSvc->Next(KNullDesC8, *aItem.iPlid));
    }

void CRealModel::ToggleLike(const CUiItem& aItem)
    {
    if (aItem.iId->Length() == 0) return;
    TQItem q;
    ToQ(aItem, q);
    TBool on = EFalse;
    TRAPD(err, on = iSvc->Library().ToggleLikeL(q));
    if (err != KErrNone) return;
    Toast(on ? _L("Added to Liked songs") : _L("Removed from Liked songs"));
    if (iSvc->SignedIn() && !q.iPath.Length())
        iSvc->Rate(*aItem.iId, on ? ERateLike : ERateNone);
    Notify(EChgPlayer | EChgLibrary);
    // the open Liked list follows; later, as the caller still holds one of its rows
    if (iHost && iHost->HostPageType() == EPageList && iHost->HostPageKey() == EKeyLiked)
        {
        iSoonKey = EKeyLiked;
        if (!iSoon->IsActive()) iSoon->CallBack();
        }
    }

void CRealModel::Dislike(const CUiItem& aItem)
    {
    TBuf<24> id;
    tc::ToUtf16(*aItem.iId, id);
    if (iSvc->Library().IsLiked(id)) iSvc->Library().RemoveLike(id);
    if (iSvc->SignedIn() && !yt::IsLocalId(tc::Str8(*aItem.iId))) iSvc->Rate(*aItem.iId, ERateDislike);
    Toast(_L("Skipped"));
    iPlayer->Next();
    Notify(EChgPlayer | EChgLibrary);
    }

void CRealModel::Command(TInt aCmd, const CUiItem* aItem, TInt aArg)
    {
    CSettings& st = iSvc->Settings();
    if (VideoOn())
        switch (aCmd)
            {
        case ECmdToggle: iVideoMode->Toggle(); return;
        case ECmdNext: iVideoMode->Next(); return;
        case ECmdPrev: iVideoMode->Seek(0); return;
        case ECmdSeekMs: iVideoMode->Seek(aArg); return;
        case ECmdScrubMs: iVideoMode->Scrub(aArg); return;
        case ECmdVolumeFine: iVideoMode->SetVolume(aArg & 0xFFFF); break;       // and the player's own, below
        default: break;
            }
    switch (aCmd)
        {
    case ECmdToggle: if (iPlayer->Current()) iPlayer->Toggle(); break;
    case ECmdNext: iPlayer->Next(); break;
    case ECmdPrev: iPlayer->Prev(); break;
    case ECmdSeekMs: iPlayer->Seek(aArg); break;
    case ECmdScrubMs: return;               // songs have no pictures to show
    case ECmdJump: iPlayer->Jump(aArg); break;
    case ECmdLike: if (aItem) ToggleLike(*aItem); break;
    case ECmdDislike: if (aItem) Dislike(*aItem); break;
    case ECmdShuffle:
        {
        TBool on = !iPlayer->Queue().Shuffle();
        TRAP_IGNORE(iPlayer->SetShuffleL(on));
        st.iShuffle = on;
        st.Save();
        Toast(on ? _L("Shuffle on") : _L("Shuffle off"));
        SyncPlayer(EFalse);
        Notify(EChgPlayer | EChgQueue);
        break;
        }
    case ECmdRepeat:
        {
        TInt r = iPlayer->CycleRepeat();
        st.iRepeat = r;
        st.Save();
        Toast(r == ERepeatOne ? _L("Repeat one") : r == ERepeatAll ? _L("Repeat all") : _L("Repeat off"));
        Notify(EChgPlayer | EChgQueue);
        break;
        }
    case ECmdVolume: iPlayer->SetVolumeStep(aArg > 0 ? 1 : -1); break;
    case ECmdVolumeSet: iPlayer->SetVolume(aArg); break;
    case ECmdVolumeFine:
        iPlayer->SetVolumePm(aArg & 0xFFFF);
        if ((aArg & 0x10000) && st.iVolumeStep != iPlayer->Volume()) { st.iVolumeStep = iPlayer->Volume(); st.Save(); }
        break;
    case ECmdItemMenu:
        if (aItem)
            {
            CUiItem* c = NULL;        // a copy: a feed may change under the dialog
            TRAPD(err, c = aItem->CloneL(); CleanupStack::PushL(c); ItemMenuL(*c); CleanupStack::PopAndDestroy(c));
            if (err != KErrNone) LogF("item menu: %d", err);
            }
        break;
    case ECmdQueueMenu: TRAP_IGNORE(QueueMenuL(aArg)); break;
    case ECmdPlayerMenu: TRAP_IGNORE(PlayerMenuL()); break;
    default: break;
        }
    }

TInt CRealModel::Setting(TInt aKey)
    {
    CSettings& st = iSvc->Settings();
    switch (aKey)
        {
        case ESetRomanize: return st.iRomanize;
        case ESetAutoplay: return st.iAutoplay;
        case ESetHighQuality: return st.iHighQuality;
        case ESetOmtpFix: return st.iOmtpFix;
        case ESetOfflineMode: return st.iOfflineMode;
        case ESetVolBar: return st.iVolBar;
        case ESetRotation: return st.iRotation;
        case ESetSortLiked: return st.iSortLiked;
        case ESetSortOther: return st.iSortOther;
        case ESetSortSongs: return st.iSortSongs;
        default: return 0;
        }
    }

void CRealModel::SetSetting(TInt aKey, TInt aValue)
    {
    CSettings& st = iSvc->Settings();
    switch (aKey)
        {
    case ESetRomanize:
        st.iRomanize = aValue != 0;
        UiSetRomanize(st.iRomanize);
        SyncPlayer(ETrue);
        ReloadRoots();
        break;
    case ESetAutoplay:
        st.iAutoplay = aValue != 0;
        iPlayer->SetAutoplay(st.iAutoplay);
        break;
    case ESetHighQuality:
        st.iHighQuality = aValue != 0;
        break;
    case ESetOmtpFix:
        st.iOmtpFix = aValue != 0;
        PcmSetOmtpFix(st.iOmtpFix);
        break;
    case ESetOfflineMode:
        st.iOfflineMode = aValue != 0;
        iSvc->Hub().Net().SetOfflineMode(st.iOfflineMode);
        iPlayer->SetOffline(st.iOfflineMode);
        iVidDl->SetOffline(st.iOfflineMode);
        st.Save();
        ApplyOfflineRoot();
        if (!st.iOfflineMode) { iOfflineSwitched = ETrue; ReloadRoots(); }   // Home loads again
        Notify(EChgLibrary);
        return;
    case ESetVolBar:
        st.iVolBar = aValue != 0 ? 1 : 0;
        break;
    case ESetSortLiked:
    case ESetSortOther:
    case ESetSortSongs:
        if (aKey == ESetSortLiked) st.iSortLiked = aValue;
        else if (aKey == ESetSortSongs) st.iSortSongs = aValue;
        else st.iSortOther = aValue;
        st.Save();
        return;                          // nothing else shows it
    default:
        return;
        }
    st.Save();
    Notify(EChgLibrary);
    }

// ------------------------------------------------------------------ dialogs
TInt CRealModel::Choose(const TDesC& aTitle, const MDesCArray& aOptions)
    {
    iModal++;
    TInt k = ChooseIt(aTitle, aOptions);
    if (--iModal == 0 && iSheetDue) { iSheetDue = EFalse; iSheetCb->CallBack(); }
    return k;
    }

TInt CRealModel::ChooseIt(const TDesC& aTitle, const MDesCArray& aOptions)
    {
    // the app's own dark sheet first; the phone's list pop-up when it can't show one
    // "Name\tvalue": the graphics-chip menu puts the value on the right, the others say "Name: value"
    TBool tab = EFalse;
    for (TInt i = 0; i < aOptions.MdcaCount(); i++) if (aOptions.MdcaPoint(i).Locate('\t') >= 0) tab = ETrue;
    if (tab && !(iHost && iHost->HostGpu()))
        {
        CDesCArrayFlat* o = new CDesCArrayFlat(8);
        if (!o) return -1;
        TRAPD(e, for (TInt i = 0; i < aOptions.MdcaCount(); i++)
                     {
                     TBuf<128> t;
                     t.Copy(aOptions.MdcaPoint(i).Left(126));
                     TInt at = t.Locate('\t');
                     if (at >= 0) t.Replace(at, 1, _L(": "));
                     o->AppendL(t);
                     });
        TInt k = e == KErrNone ? ChooseIt(aTitle, *o) : -1;
        delete o;
        return k;
        }
    if (iHost)
        {
        TInt k = iHost->HostChoose(aTitle, aOptions);
        if (k != KErrNotSupported) return k;
        }
    TInt idx = -1;
    TInt ok = 0;
    TRAPD(err,
        CAknListQueryDialog* dlg = new (ELeave) CAknListQueryDialog(&idx);
        dlg->PrepareLC(R_RYTMN_LIST_QUERY);
        dlg->SetItemTextArray(const_cast<MDesCArray*>(&aOptions));
        dlg->SetOwnershipType(ELbmDoesNotOwnItemArray);
        CAknPopupHeadingPane* head = dlg->QueryHeading();
        if (head) head->SetTextL(aTitle.Left(60));
        ok = dlg->RunLD());
    if (err != KErrNone) LogF("choose: %d", err);
    return err == KErrNone && ok ? idx : -1;
    }

TBool CRealModel::QueryText(const TDesC& aPrompt, TDes& aText)
    {
    if (iHost)
        {
        iModal++;
        TInt k = iHost->HostText(aPrompt, aText);
        if (--iModal == 0 && iSheetDue) { iSheetDue = EFalse; iSheetCb->CallBack(); }
        if (k != KErrNotSupported) return k;
        }
    TInt ok = 0;
    TRAPD(err,
        CAknTextQueryDialog* dlg = CAknTextQueryDialog::NewL(aText);
        dlg->SetMaxLength(Min(128, aText.MaxLength()));    // never let the user type past the descriptor
        dlg->PrepareLC(R_RYTMN_QUERY);
        dlg->SetPromptL(aPrompt);
        ok = dlg->RunLD());
    return err == KErrNone && ok;
    }

// ------------------------------------------------------------------ menus
static void MbText(TInt aBytes, TDes& aOut) { aOut.Num(Max(1, (aBytes + 0x80000) >> 20)); aOut.Append(_L(" MB")); }

TInt CRealModel::VideoOf(const CUiItem& aItem)
    {
    TPtrC8 id8(*aItem.iId);
    if (IsVd(id8)) id8.Set(id8.Mid(3));
    if (id8.Length() == 0 || id8.Length() > 24) return -1;
    TBuf<24> id;
    id.Copy(id8);
    return iVidDl->Find(id);
    }

TBool CRealModel::VideoSaved(const CUiItem& aItem)
    {
    TInt v = VideoOf(aItem);
    return v >= 0 && iVidDl->State(v) == CVideoDl::ESaved;
    }

void CRealModel::VideoSub(TInt aI, TDes& aOut)
    {
    aOut.Format(_L("%dp"), iVidDl->Height(aI));
    TInt st = iVidDl->State(aI);
    if (st == CVideoDl::EFailed) { aOut.Append(_L(", not downloaded")); return; }
    if (st == CVideoDl::EWaiting) { aOut.Append(_L(", waiting")); return; }
    if (iVidDl->Bytes(aI) <= 0) return;
    TBuf<16> mb;
    MbText(iVidDl->Bytes(aI), mb);
    aOut.Append(_L(", "));
    aOut.Append(mb);
    }

void CRealModel::DlRowsL(const CUiItem& aItem, RArray<TInt>& aWhat, CDesCArray& aRows)
    {
    if (yt::IsLocalId(tc::Str8(*aItem.iId)) || aItem.iId->Length() > 24) return;
    TBuf<24> id;
    tc::ToUtf16(*aItem.iId, id);
    TBool song = iPlayer->IsDownload(id);
    TInt v = VideoOf(aItem), vs = v >= 0 ? (TInt)iVidDl->State(v) : (TInt)CVideoDl::ENone;
    TBool video = vs != CVideoDl::ENone && vs != CVideoDl::EFailed;
    TBuf<64> t;
    if (!iSvc->Settings().iOfflineMode && !(song && video))
        {
        t.Copy(_L("Download\t"));
        t.Append(song ? _L("video") : (video ? _L("song") : _L("song or video")));
        aWhat.AppendL(EDlAsk);
        aRows.AppendL(t);
        }
    if (song)
        {
        TDownloadState s = iPlayer->DownloadState(id);
        aWhat.AppendL(EDlSong);
        aRows.AppendL(s == EDlsQueued || s == EDlsLoading ? _L("Cancel download") : _L("Remove download"));
        }
    if (v >= 0)
        {
        t.Copy(vs == CVideoDl::ELoading || vs == CVideoDl::EWaiting ? _L("Cancel video download\t") : _L("Remove video\t"));
        TBuf<40> sub;
        VideoSub(v, sub);
        if (vs == CVideoDl::ELoading) sub.Format(_L("%d%%"), iVidDl->Permille(v) / 10);
        t.Append(sub);
        aWhat.AppendL(EDlVideo);
        aRows.AppendL(t);
        }
    }

// a row of DlRowsL was picked; EFalse: it is none of them
TBool CRealModel::DlRowL(TInt aRow, const CUiItem& aItem)
    {
    TInt v = VideoOf(aItem);
    if (aRow == EDlSong) ToggleDownload(aItem);
    else if (aRow == EDlAsk)
        {
        if (v >= 0 && iVidDl->State(v) != CVideoDl::EFailed) ToggleDownload(aItem);     // only the song is missing
        else AskDownloadL(aItem, EFalse);
        }
    else if (aRow == EDlVideo)
        {
        if (v < 0) return ETrue;
        if (VideoOn() && iCurrent && VideoOf(*iCurrent) == v && iVidDl->State(v) == CVideoDl::ESaved)
            { Toast(_L("This video plays now. Go back to the song first")); return ETrue; }
        TBool saved = iVidDl->State(v) == CVideoDl::ESaved;
        iVidDl->Remove(v);
        Toast(saved ? _L("Video removed") : _L("Video download cancelled"));
        RefreshDownloads();
        }
    else return EFalse;
    return ETrue;
    }

// find out what the song's video can be had in; the sheet follows (DownloadSheetL)
void CRealModel::AskDownloadL(const CUiItem& aItem, TBool aVideoOnly)
    {
    CUiItem* c = aItem.CloneL();
    delete iDlItem;
    iDlItem = c;
    iDlVideoOnly = aVideoOnly;
    TQItem q;
    ToQ(aItem, q);
    TInt e = iVidDl->Probe(q, iVideoMode ? iVideoMode->VideoIdOf(*aItem.iId) : TPtrC8());
    if (e != KErrNone) { VdProbed(e, _L("No video for this song")); return; }
    Toast(_L("Looking up the choices..."));
    }

void CRealModel::VdProbed(TInt aErr, const TDesC& aMsg)
    {
    LogF("download choices: %d, %d heights", aErr, iVidDl->Heights().Count());
    iDlErr = aErr;
    iDlMsg.Copy(aMsg.Left(iDlMsg.MaxLength()));
    if (iModal) iSheetDue = ETrue;          // another menu is open: after it
    else iSheetCb->CallBack();
    }

TInt CRealModel::SheetCb(TAny* aSelf)
    {
    CRealModel* m = static_cast<CRealModel*>(aSelf);
    TRAPD(e, m->DownloadSheetL());
    if (e != KErrNone) LogF("download sheet: %d", e);
    return 0;
    }

void CRealModel::DownloadSheetL()
    {
    if (!iDlItem || iVidDl->Probing()) return;      // asked again meanwhile
    TBuf<24> id;
    tc::ToUtf16(*iDlItem->iId, id);
    TBool song = !iDlVideoOnly && !iPlayer->IsDownload(id), gpu = iHost && iHost->HostGpu();
    if (iDlErr != KErrNone && !song) { Toast(iDlMsg); return; }
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(8);
    CleanupStack::PushL(o);
    RArray<TInt> what;                              // a height, 0 the song, -1 a heading
    CleanupClosePushL(what);
    TBuf<120> t;
    if (song)
        {
        if (gpu) { what.AppendL(-1); o->AppendL(_L("\nSong")); }
        t.Copy(_L("Audio only"));
        if (iDlItem->iDurSecs > 0)
            {
            TBuf<16> mb;
            MbText(iDlItem->iDurSecs * (iSvc->Settings().iHighQuality ? 16200 : 6100), mb);     // 128 / 48 kbit/s
            t.Append(_L("\tabout "));
            t.Append(mb);
            }
        what.AppendL(0);
        o->AppendL(t);
        }
    if (gpu && (song || iDlErr != KErrNone))
        {
        t.Copy(_L("\nVideo"));
        if (iDlErr != KErrNone) { t.Append(_L(": ")); t.Append(iDlMsg); }
        what.AppendL(-1);
        o->AppendL(t);
        }
    const RArray<TInt>& hs = iVidDl->Heights();
    if (iDlErr == KErrNone)
        for (TInt i = 0; i < hs.Count(); i++)
            {
            if (hs[i] > 720) continue;
            t.Zero();
            if (!gpu) t.Copy(_L("Video "));
            t.AppendFormat(_L("%dp"), hs[i]);
            if (hs[i] > 480) t.Append(_L(" (heavy on the 808)"));
            if (iVidDl->SizeAt(hs[i]) > 0)
                {
                TBuf<16> mb;
                MbText(iVidDl->SizeAt(hs[i]), mb);
                t.Append('\t');
                t.Append(mb);
                }
            what.AppendL(hs[i]);
            o->AppendL(t);
            }
    TInt k = Choose(iDlVideoOnly ? _L("Download video in") : _L("Download"), *o);
    if (k >= 0 && k < what.Count()) k = what[k]; else k = -1;
    CleanupStack::PopAndDestroy(2);     // what, o
    if (k < 0) return;
    if (k == 0) { ToggleDownload(*iDlItem); return; }
    TInt e = iVidDl->Get(k);
    if (e == KErrAlreadyExists) Toast(_L("This video is on the phone already"));
    else if (e == KErrDiskFull) Toast(_L("Not enough space on the phone for this video"));
    else if (e != KErrNone) { LogF("video download: %d", e); Toast(_L("Could not start the download")); }
    else
        {
        t.Format(_L("Downloading video, %dp"), k);
        Toast(t);
        }
    RefreshDownloads();
    }

void CRealModel::VdProgress() { Notify(EChgPosition); }

void CRealModel::VdDone(const TQItem& aSong, TInt aErr, const TDesC& aMsg)
    {
    TBuf<160> t;
    t.Copy(aErr == KErrNone ? _L("Video saved: ") : _L("Video not downloaded: "));
    if (aErr == KErrNone) t.Append(aSong.iTitle.Left(100));
    else t.Append(aMsg.Length() ? aMsg.Left(100) : aSong.iTitle.Left(100));
    Toast(t);
    RefreshDownloads();
    }

void CRealModel::RefreshDownloads()
    {
    TInt key = iHost ? iHost->HostPageKey() : 0;
    if (key == EKeyDownloads || key == KListKeyVideos) TRAP_IGNORE(OpenListL(key, ETrue));
    Notify(EChgLibrary);
    }

void CRealModel::DownloadsSub(TDes& aOut)
    {
    TInt n = iPlayer->Downloads().Count(), v = iVidDl->Count();
    aOut.Format(n == 1 ? _L("%d song") : _L("%d songs"), n);
    if (v) aOut.AppendFormat(v == 1 ? _L(", %d video") : _L(", %d videos"), v);
    }

// the row of a video, loading or saved
CUiItem* CRealModel::VideoItemL(TInt aI)
    {
    TQItem q = iVidDl->At(aI);
    q.iPath = iVidDl->File(aI);
    TBuf<24> id(_L("vd:"));
    id.Append(q.iId.Left(21));
    q.iId = id;
    q.iKind = EQVideo;
    CUiItem* it = ItemL(q);
    CleanupStack::PushL(it);
    TBuf<180> sub(_L("Video "));
    TBuf<40> s;
    VideoSub(aI, s);
    sub.Append(s);
    if (it->iArtist->Length()) { sub.Append(KTechSep); sub.Append(it->iArtist->Left(100)); }
    HBufC* h = sub.AllocL();
    delete it->iSub;
    it->iSub = h;
    CleanupStack::Pop(it);
    return it;
    }

TInt CRealModel::VideoLoading(const CUiItem& aItem, TDes& aLine)
    {
    if (!IsVd(*aItem.iId)) return -1;
    TInt v = VideoOf(aItem);
    if (v < 0 || !iVidDl->IsLoading(v)) return -1;
    TInt pm = iVidDl->Permille(v), mb = (iVidDl->Bytes(v) + 0x80000) >> 20;
    aLine.Format(_L("Video %dp"), iVidDl->Height(v));
    if (mb > 0) aLine.AppendFormat(_L(", %d of %d MB"), mb * pm / 1000, mb);
    return pm;
    }

TInt CRealModel::VideoNow(const CUiItem* aSong)
    {
    TInt i = iVidDl->Now();
    if (i < 0 || (aSong && VideoOf(*aSong) != i)) return -1;
    return iVidDl->Permille(i);
    }

void CRealModel::VideoTotals(TInt& aCount, TInt& aMb)
    {
    TInt64 sum = 0;
    aCount = 0;
    for (TInt i = 0; i < iVidDl->Count(); i++)
        if (iVidDl->State(i) == CVideoDl::ESaved) { aCount++; sum += iVidDl->Bytes(i); }
    aMb = (TInt)((sum + 0x80000) >> 20);
    }

void CRealModel::VideoMenuL(TInt aI)
    {
    if (aI < 0) return;
    CUiItem* it = VideoItemL(aI);
    CleanupStack::PushL(it);
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(4);
    CleanupStack::PushL(o);
    TInt st = iVidDl->State(aI);
    TBool first = st == CVideoDl::ESaved || (st == CVideoDl::EFailed && !iSvc->Settings().iOfflineMode);
    if (first) o->AppendL(st == CVideoDl::ESaved ? _L("Play") : _L("Try again"));
    o->AppendL(st == CVideoDl::ESaved || st == CVideoDl::EFailed ? _L("Remove video") : _L("Cancel video download"));
    TInt k = Choose(*it->iTitle, *o);
    TInt v = VideoOf(*it);                  // the list may have changed under the menu
    if (k >= 0 && !first) k++;
    if (v >= 0 && k == 0)
        {
        if (st == CVideoDl::ESaved) PlaySavedL(v);
        else { iVidDl->Retry(); RefreshDownloads(); }
        }
    else if (v >= 0 && k == 1) DlRowL(EDlVideo, *it);
    CleanupStack::PopAndDestroy(2);         // o, it
    }

// a video from the list: its song is the player's, its picture comes at once
void CRealModel::PlaySavedL(TInt aI)
    {
    TQItem q = iVidDl->At(aI);
    q.iPath.Zero();
    RQItemArray a;
    CleanupClosePushL(a);
    a.AppendL(q);
    iPlayer->PlayQueueL(a, 0);              // (closes a video that plays)
    CleanupStack::PopAndDestroy(&a);
    iPlayer->Pause();
    SyncPlayer(ETrue);
    iVidRun = q.iId;
    AvModeL(1);
    if (iHost) iHost->HostPlayerOpen();
    }

TInt CRealModel::VmNextVideo()
    {
    const TQItem* c = iPlayer->Current();
    if (!c || iVidRun.Length() == 0 || c->iId != iVidRun) return 0;
    TInt i = iVidDl->Find(iVidRun);
    if (i < 0) return 0;
    if (iVidDl->NextSaved(i) < 0) return 2;
    iNextVidCb->CallBack();
    return 1;
    }

TInt CRealModel::NextVideoCb(TAny* aSelf)
    {
    CRealModel* m = static_cast<CRealModel*>(aSelf);
    TInt i = m->iVidDl->Find(m->iVidRun);
    if (i >= 0) i = m->iVidDl->NextSaved(i);
    if (i < 0) return 0;
    TRAPD(e, m->PlaySavedL(i));
    if (e != KErrNone) LogF("next video: %d", e);
    return 0;
    }

TInt CRealModel::DownloadMark(const CUiItem& aItem)
    {
    if (!aItem.IsTrack() || aItem.iId->Length() == 0 || aItem.iId->Length() > 24) return 0;
    TBuf<24> id;
    tc::ToUtf16(*aItem.iId, id);
    if (!iPlayer->IsDownload(id)) return 0;
    return iPlayer->DownloadState(id) == EDlsDone ? 2 : 1;
    }

void CRealModel::Bulk(TInt aOp, const RPointerArray<CUiItem>& aItems)
    {
    TRAPD(err, BulkL(aOp, aItems));
    if (err != KErrNone) { LogF("bulk %d: %d", aOp, err); Toast(_L("Something went wrong")); }
    }

void CRealModel::BulkL(TInt aOp, const RPointerArray<CUiItem>& aItems)
    {
    TInt n = 0, skipped = 0;
    TBuf<160> t;
    switch (aOp)
        {
    case EBulkDownload:
        {
        for (TInt i = 0; i < aItems.Count(); i++)
            {
            if (!aItems[i]->IsTrack() || IsVd(*aItems[i]->iId)) continue;
            TQItem q;
            ToQ(*aItems[i], q);
            // files on the phone and songs already saved / queued stay as they are
            if (q.iPath.Length() || yt::IsLocalId(tc::Str8(*aItems[i]->iId)) || iPlayer->IsDownload(q.iId)) { skipped++; continue; }
            iPlayer->Download(q);
            n++;
            }
        CSettings& st = iSvc->Settings();
        if (n == 0) t.Copy(skipped ? _L("Already on the phone") : _L("Nothing to download"));
        else
            {
            TBuf<100> where;
            if (st.iDownloadDir.Length()) { where.Copy(_L("to ")); where.Append(st.iDownloadDir.Left(90)); }
            else where.Copy(_L("to app storage"));
            if (n == 1) t.Format(_L("Downloading 1 song %S"), &where);
            else t.Format(_L("Downloading %d songs %S"), n, &where);
            }
        LogF("bulk download: %d started, %d skipped", n, skipped);
        Toast(t);
        if (iHost && iHost->HostPageKey() == EKeyDownloads) TRAP_IGNORE(OpenListL(EKeyDownloads, ETrue));
        Notify(EChgLibrary);
        break;
        }
    case EBulkQueue:
        {
        for (TInt i = 0; i < aItems.Count(); i++)
            {
            if (!aItems[i]->IsTrack() || IsVd(*aItems[i]->iId)) continue;
            TQItem q;
            ToQ(*aItems[i], q);
            iPlayer->AddLastL(q);
            n++;
            }
        if (n == 1) t.Copy(_L("Added 1 song to the queue"));
        else t.Format(_L("Added %d songs to the queue"), n);
        Toast(t);
        SyncPlayer(EFalse);
        Notify(EChgQueue);
        break;
        }
    case EBulkPlaylist:
        {
        if (!iSvc->SignedIn()) { Toast(_L("Sign in (Settings) to add to your playlists")); return; }
        TInt len = 0;
        for (TInt i = 0; i < aItems.Count(); i++)
            if (aItems[i]->IsTrack() && !yt::IsLocalId(tc::Str8(*aItems[i]->iId)) && !IsVd(*aItems[i]->iId)) len += aItems[i]->iId->Length() + 1;
        if (len == 0) { Toast(_L("Files on the phone cannot go to a playlist")); return; }
        HBufC8* ids = HBufC8::NewL(len);
        TPtr8 p = ids->Des();
        for (TInt i = 0; i < aItems.Count(); i++)
            {
            if (!aItems[i]->IsTrack() || yt::IsLocalId(tc::Str8(*aItems[i]->iId)) || IsVd(*aItems[i]->iId)) continue;
            if (p.Length()) p.Append(',');
            p.Append(*aItems[i]->iId);
            n++;
            }
        delete iAddVid;
        iAddVid = ids;
        iAddCount = n;
        if (iHavePlaylists) { ChoosePlaylistL(); return; }
        Toast(_L("Loading your playlists"));
        iLibChoose = ETrue;
        iLibReq = Max(0, iSvc->Library(ELibPlaylists));
        break;
        }
    default:
        break;
        }
    }

void CRealModel::ToggleDownload(const CUiItem& aItem)
    {
    TQItem q;
    ToQ(aItem, q);
    if (q.iPath.Length()) { Toast(_L("This song is already on the phone")); return; }
    if (iPlayer->IsDownload(q.iId))
        {
        iPlayer->RemoveDownload(q.iId);
        Toast(_L("Download removed"));
        }
    else
        {
        iPlayer->Download(q);
        Toast(iPlayer->IsSaved(q.iId) ? _L("Saved for offline") : _L("Downloading"));
        }
    RefreshDownloads();
    }

void CRealModel::ItemMenuL(const CUiItem& aIt)
    {
    if (IsVd(*aIt.iId)) { VideoMenuL(VideoOf(aIt)); return; }
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(8);
    CleanupStack::PushL(o);
    if (aIt.iId->Left(3) == _L8("lx:"))
        {
        // an artist, album, folder, language or list of the phone's music
        o->AppendL(_L("Play"));
        o->AppendL(_L("Shuffle"));
        o->AppendL(_L("Add to queue"));
        o->AppendL(_L("Open"));
        TInt i = Choose(*aIt.iTitle, *o);
        CleanupStack::PopAndDestroy(o);
        if (i == 3) LocalOpenL(aIt);
        else if (i >= 0) PlayGroupL(aIt, i);
        return;
        }
    if (!aIt.IsTrack())
        {
        if (aIt.iPlid)
            {
            o->AppendL(_L("Play"));
            o->AppendL(_L("Open"));
            TInt i = Choose(*aIt.iTitle, *o);
            if (i == 0) PlayPlaylist(aIt);
            else if (i == 1 && iHost) iHost->HostOpenL(EPageDetail, &aIt);
            }
        else if (iHost && aIt.iId->Length())
            iHost->HostOpenL(EPageDetail, &aIt);
        CleanupStack::PopAndDestroy(o);
        return;
        }
    TBool liked = Liked(aIt);
    TBool isLocal = yt::IsLocalId(tc::Str8(*aIt.iId));
    TBool offline = iSvc->Settings().iOfflineMode;
    // what needs YouTube Music is only there when it can work
    enum { MPlay = 0, MNext, MLast, MRadio, MLike, MList, MInfo, MSel, MDel, MEdit };
    RArray<TInt> what;
    CleanupClosePushL(what);
#define ROW(id, text) { what.AppendL(id); o->AppendL(text); }
    ROW(MPlay, _L("Play now"));
    ROW(MNext, _L("Play next"));
    ROW(MLast, _L("Add to queue"));
    if (!offline) ROW(MRadio, _L("Start radio"));
    ROW(MLike, liked ? _L("Remove from Liked songs") : _L("Like"));
    if (!offline && !isLocal) ROW(MList, _L("Add to playlist..."));
    DlRowsL(aIt, what, *o);
    ROW(MInfo, _L("Song info"));
    if (iHost && iHost->HostSelect(&aIt, EFalse)) ROW(MSel, _L("Select..."));
    if (isLocal && aIt.iId->Left(4) == _L8("loc:")) ROW(MEdit, _L("Edit song info..."));
    if (isLocal && aIt.iId->Left(4) == _L8("loc:")) ROW(MDel, _L("Delete from phone..."));
#undef ROW
    TInt i = Choose(*aIt.iTitle, *o);
    if (i >= 0) i = what[i];
    CleanupStack::PopAndDestroy(2);     // what, o
    if (i == MSel) { iHost->HostSelect(&aIt, ETrue); return; }
    if (i < 0) { SyncPlayer(EFalse); return; }
    if (i == MInfo) { TRAPD(err, SongInfoL(aIt)); if (err != KErrNone) LogF("song info: %d", err); SyncPlayer(EFalse); return; }
    if (i == MDel) { TRAPD(err, DeleteLocalL(aIt)); if (err != KErrNone) LogF("delete: %d", err); SyncPlayer(EFalse); return; }
    if (i == MEdit) { TRAPD(err, EditLocalL(aIt)); if (err != KErrNone) LogF("edit: %d", err); SyncPlayer(EFalse); return; }
    if (DlRowL(i, aIt)) { SyncPlayer(EFalse); return; }
    TQItem q;
    ToQ(aIt, q);
    switch (i)
        {
    case MPlay:
        {
        RQItemArray a;
        CleanupClosePushL(a);
        a.AppendL(q);
        iPlayer->PlayQueueL(a, 0);
        CleanupStack::PopAndDestroy(&a);
        break;
        }
    case MNext: iPlayer->AddNextL(q); Toast(_L("Plays next")); break;
    case MLast: iPlayer->AddLastL(q); Toast(_L("Added to the queue")); break;
    case MRadio: PlayRadioL(aIt); break;
    case MLike: ToggleLike(aIt); break;
    case MList: AddToPlaylistL(aIt); break;
    default: break;
        }
    SyncPlayer(EFalse);
    }

// "Delete from phone...": the song's file, after a yes; not the song that plays now
void CRealModel::DeleteLocalL(const CUiItem& aIt)
    {
    TBuf<24> id;
    id.Copy(aIt.iId->Left(24));
    const CLocalSong* s = iSvc->HasLocal() ? iSvc->Local().FindId(id) : NULL;
    if (!s || !s->iPath) { Toast(_L("The file is not on the phone")); return; }
    const TQItem* cur = iPlayer->Current();
    if (cur && cur->iId == id && iPlayer->State() != EPlayIdle)
        { Toast(_L("It is playing: play another song first")); return; }
    if (iSvc->Local().Scanning()) { Toast(_L("Scanning: try again in a moment")); return; }
    TFileName path(*s->iPath);
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(2);
    CleanupStack::PushL(o);
    o->AppendL(_L("Delete the file"));
    o->AppendL(_L("Keep it"));
    TBuf<160> q;
    q.Copy(_L("Delete \""));
    q.Append(aIt.iTitle->Left(100));
    q.Append(_L("\" from the phone? This cannot be undone."));
    TInt c = Choose(q, *o);
    CleanupStack::PopAndDestroy(o);
    if (c != 0) return;
    TInt err = iFs.Delete(path);
    if (err == KErrAccessDenied)
        {
        iFs.SetAtt(path, 0, KEntryAttReadOnly);        // a read-only file (copied from a CD, say)
        err = iFs.Delete(path);
        }
    TBuf8<KMaxFileName> p8;
    p8.Copy(path);
    LogF("delete %d: %S", err, &p8);
    if (err != KErrNone) { Toast(_L("Could not delete the file")); return; }
    iSvc->Local().RemoveId(id);
    iPlayer->Plays().Remove(id);
    Toast(_L("Deleted from the phone"));
    TInt key = iHost ? iHost->HostPageKey() : 0;
    if (iHost && iHost->HostPageType() == EPageList && key > 0) TRAP_IGNORE(OpenListL(key, ETrue));
    Notify(EChgLibrary);
    }

// "Edit song info...": title, artist, album as RetroYTM shows them; the file is not changed
void CRealModel::EditLocalL(const CUiItem& aIt)
    {
    TBuf<24> id;
    id.Copy(aIt.iId->Left(24));
    if (!iSvc->HasLocal()) return;
    CLocalScan& ls = iSvc->Local();
    const CLocalSong* s = ls.FindId(id);
    if (!s) { Toast(_L("The song is not on the phone")); return; }
    if (ls.Scanning()) { Toast(_L("Scanning: try again in a moment")); return; }
    TBuf<128> t, a, al;
    if (s->iTitle) t.Copy(s->iTitle->Left(128));
    if (s->iArtist) a.Copy(s->iArtist->Left(128));
    al.Copy(s->AlbumName().Left(128));
    if (!QueryText(_L("Title"), t)) return;
    if (!QueryText(_L("Artist"), a)) return;
    if (!QueryText(_L("Album"), al)) return;
    TInt err = ls.SetInfo(id, t, a, al);
    if (err != KErrNone) { Toast(_L("Could not save the song info")); return; }
    Toast(_L("Saved in RetroYTM (the file is not changed)"));
    TInt key = iHost ? iHost->HostPageKey() : 0;
    if (iHost && iHost->HostPageType() == EPageList && key > 0) TRAP_IGNORE(OpenListL(key, ETrue));
    Notify(EChgLibrary);
    }

static void InfoLine(TDes& aOut, const TDesC& aLabel, const TDesC& aValue)
    {
    if (aOut.Length() + aLabel.Length() + aValue.Length() + 2 >= aOut.MaxLength()) return;
    aOut.Append(aLabel);
    aOut.Append(aValue);
    aOut.Append('\n');
    }

static void FmtDur(TInt aSecs, TDes& aOut)
    {
    if (aSecs < 0) aSecs = 0;
    TInt m = aSecs / 60, s = aSecs % 60;
    aOut.Format(_L("%d:%02d"), m, s);
    }

static void SizeText(TInt aBytes, TDes& aOut)
    {
    if (aBytes < 1024) { aOut.Format(_L("%d bytes"), aBytes); return; }
    if (aBytes < 1024 * 1024) { aOut.Format(_L("%d KB"), aBytes / 1024); return; }
    TInt whole = aBytes / (1024 * 1024);
    TInt frac = (aBytes % (1024 * 1024)) * 10 / (1024 * 1024);
    aOut.Format(_L("%d.%d MB"), whole, frac);
    }

// Parse the first MPEG audio frame header of an MP3 file (skipping ID3v2).
// Returns ETrue and fills the outputs on success.
static TBool Mp3Info(RFs& aFs, const TDesC& aPath, TInt& aRate, TInt& aChannels, TInt& aKbps, TInt& aId3Size)
    {
    aRate = 0; aChannels = 0; aKbps = 0; aId3Size = 0;
    RFile f;
    if (f.Open(aFs, aPath, EFileRead | EFileShareAny) != KErrNone) return EFalse;
    TInt size = 0;
    f.Size(size);
    TBuf8<16384> buf;
    TInt rd = f.Read(buf, Min(16384, size));
    if (rd != KErrNone) { f.Close(); return EFalse; }
    rd = buf.Length();
    if (rd < 4) { f.Close(); return EFalse; }
    // skip ID3v2
    TInt pos = 0;
    if (rd >= 10 && buf[0] == 'I' && buf[1] == 'D' && buf[2] == '3')
        {
        TInt sz = ((buf[6] & 0x7F) << 21) | ((buf[7] & 0x7F) << 14) | ((buf[8] & 0x7F) << 7) | (buf[9] & 0x7F);
        aId3Size = sz + 10;
        pos = aId3Size;
        }
    // find sync
    for (TInt i = pos; i + 4 <= rd; i++)
        {
        if (buf[i] != (TUint8)0xFF) continue;
        if ((buf[i + 1] & 0xE0) != 0xE0) continue;
        TUint b1 = buf[i], b2 = buf[i + 1], b3 = buf[i + 2], b4 = buf[i + 3];
        TInt version = (b2 >> 3) & 3;   // 3=MPEG1, 2=MPEG2, 0=MPEG2.5
        TInt layer = (b2 >> 1) & 3;      // 1=III
        if (version == 1 || layer == 0) continue;
        TInt bitrateIdx = (b3 >> 4) & 0xF;
        TInt srIdx = (b3 >> 2) & 3;
        if (bitrateIdx == 0 || bitrateIdx == 15 || srIdx == 3) continue;
        static const TInt sr1[] = { 44100, 48000, 32000 };
        static const TInt sr2[] = { 22050, 24000, 16000 };
        static const TInt sr25[] = { 11025, 12000, 8000 };
        const TInt* sr = version == 3 ? sr1 : (version == 2 ? sr2 : sr25);
        aRate = sr[srIdx];
        // bitrate tables for layer III
        static const TInt br1[] = { 0,32,40,48,56,64,80,96,112,128,160,192,224,256,320,0 };
        static const TInt br2[] = { 0,8,16,24,32,40,48,56,64,80,96,112,128,144,160,0 };
        const TInt* br = version == 3 ? br1 : br2;
        aKbps = br[bitrateIdx];
        TInt mode = (b4 >> 6) & 3;
        aChannels = (mode == 3) ? 1 : 2;
        f.Close();
        return ETrue;
        }
    f.Close();
    return EFalse;
    }

void CRealModel::SongInfoL(const CUiItem& aItem)
    {
    HBufC* msg = HBufC::NewLC(1800);
    TPtr out = msg->Des();
    TBool local = yt::IsLocalId(tc::Str8(*aItem.iId));
    InfoLine(out, _L("Title: "), aItem.iTitle ? *aItem.iTitle : TPtrC());
    const TDesC* artist = aItem.iArtist && aItem.iArtist->Length() ? aItem.iArtist : NULL;
    InfoLine(out, _L("Artist: "), artist ? *artist : TPtrC(_L("Unknown")));
    if (aItem.iAlbum && aItem.iAlbum->Length()) InfoLine(out, _L("Album: "), *aItem.iAlbum);
    if (local)
        {
        TBuf<24> id;
        tc::ToUtf16(*aItem.iId, id);
        const CLocalSong* s = (iSvc->HasLocal()) ? iSvc->Local().FindId(id) : NULL;
        if (s && s->iPath)
            {
            TPtrC path = *s->iPath;
            TInt dot = path.LocateReverse('.');
            TBuf<16> ext;
            if (dot >= 0) { ext.Copy(path.Mid(dot + 1).Left(8)); ext.UpperCase(); }
            if (ext.Length()) InfoLine(out, _L("Format: "), ext);
            // FLAC: read STREAMINFO for exact specs + duration
            TInt rate = s->iRate, bits = s->iBits, ch = s->iChannels;
            unsigned long long totalSamples = 0;
            TInt mp3Rate = 0, mp3Ch = 0, mp3Kbps = 0, mp3Id3 = 0;
            TBool isFlac = ext == _L("FLAC");
            TBool isMp3 = ext == _L("MP3");
            if (isFlac)
                {
                RFlacInput in;
                if (in.Open(iFs, path) == KErrNone)
                    {
                    yt::Tags tg;
                    yt::FlacInfo fi;
                    yt::FlacReadTags(&in, tg, NULL, &fi);
                    in.Close();
                    if (rate <= 0) rate = (TInt)fi.sampleRate;
                    if (bits <= 0) bits = (TInt)fi.bitsPerSample;
                    if (ch <= 0) ch = (TInt)fi.channels;
                    totalSamples = fi.totalSamples;
                    }
                }
            if (isMp3)
                {
                TBool ok = Mp3Info(iFs, path, mp3Rate, mp3Ch, mp3Kbps, mp3Id3);
                if (ok)
                    {
                    if (rate <= 0) rate = mp3Rate;
                    if (ch <= 0) ch = mp3Ch;
                    }
                }
            if (rate > 0 || bits > 0 || ch > 0)
                {
                TBuf<80> q;
                q.Zero();
                if (bits > 0) { q.Format(_L("%d-bit"), bits); q.Append(_L(" / ")); }
                if (rate > 0)
                    {
                    TInt khz = rate / 1000, frac = (rate / 100) % 10;
                    if (frac) q.AppendFormat(_L("%d.%d kHz"), khz, frac);
                    else q.AppendFormat(_L("%d kHz"), khz);
                    }
                if (ch > 0)
                    {
                    q.Append(_L(", "));
                    q.Append(ch == 1 ? _L("Mono") : _L("Stereo"));
                    }
                InfoLine(out, _L("Quality: "), q);
                }
            TInt durSecs = 0;
            if (isFlac && totalSamples > 0 && rate > 0) durSecs = (TInt)(totalSamples / (unsigned long long)rate);
            else if (isMp3 && mp3Kbps > 0)
                {
                TInt audioBytes = s->iSize - mp3Id3;
                if (audioBytes > 0) durSecs = (TInt)(((TInt64)audioBytes * 8) / ((TInt64)mp3Kbps * 1000));
                }
            if (durSecs > 0)
                {
                TBuf<16> d;
                FmtDur(durSecs, d);
                InfoLine(out, _L("Duration: "), d);
                }
            if (isMp3 && mp3Kbps > 0)
                {
                TBuf<32> b;
                b.Format(_L("~%d kbps"), mp3Kbps);
                InfoLine(out, _L("Bitrate: "), b);
                }
            else if (durSecs > 0 && s->iSize > 0)
                {
                TInt kbps = (TInt)(((TInt64)s->iSize * 8) / ((TInt64)durSecs * 1000));
                TBuf<32> b;
                b.Format(_L("%d kbps (average)"), kbps);
                InfoLine(out, _L("Bitrate: "), b);
                }
            TBuf<24> hr;
            hr.Copy(s->HiRes() ? _L("Yes") : _L("No"));
            if (rate > 0 || bits > 0) InfoLine(out, _L("Hi-Res: "), hr);
            if (s->iSize > 0)
                {
                TBuf<24> sz;
                SizeText(s->iSize, sz);
                InfoLine(out, _L("Size: "), sz);
                }
            InfoLine(out, _L("File: "), *s->iPath);
            }
        else
            {
            TQItem q; ToQ(aItem, q);
            if (q.iPath.Length()) InfoLine(out, _L("File: "), q.iPath);
            }
        }
    else
        {
        TQItem q;
        ToQ(aItem, q);
        InfoLine(out, _L("Type: "), aItem.iKind == EKindVideo ? _L("Video") : _L("Song"));
        TInt dur = q.iDurSecs > 0 ? q.iDurSecs : aItem.iDurSecs;
        if (dur > 0)
            {
            TBuf<16> d;
            FmtDur(dur, d);
            InfoLine(out, _L("Duration: "), d);
            }
        if (aItem.iId && aItem.iId->Length())
            {
            TBuf<64> idt;
            tc::ToUtf16(*aItem.iId, idt);
            InfoLine(out, _L("ID: "), idt);
            }
        if (q.iPath.Length())
            {
            InfoLine(out, _L("File: "), q.iPath);
            TEntry e;
            if (iFs.Entry(q.iPath, e) == KErrNone && e.iSize > 0)
                {
                TBuf<24> sz;
                SizeText((TInt)e.iSize, sz);
                InfoLine(out, _L("Size: "), sz);
                }
            }
        else
            {
            InfoLine(out, _L("Source: "), _L("YouTube Music (streamed)"));
            TBuf<24> id;
            tc::ToUtf16(*aItem.iId, id);
            if (iPlayer->IsDownload(id))
                {
                TDownloadState st = iPlayer->DownloadState(id);
                TBuf<16> ds;
                if (st == EDlsQueued || st == EDlsLoading) ds.Copy(_L("Downloading"));
                else ds.Copy(_L("Downloaded"));
                InfoLine(out, _L("Offline: "), ds);
                }
            else if (iPlayer->IsCached(id))
                InfoLine(out, _L("Offline: "), _L("Kept on the phone"));
            }
        }
    if (iHost && iHost->HostGpu())
        {
        // a sheet: "Label: value" lines as rows
        CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(8);
        CleanupStack::PushL(o);
        TPtrC rest(*msg);
        while (rest.Length())
            {
            TInt n = rest.Locate('\n');
            HBufC* l = (n < 0 ? rest : rest.Left(n)).AllocLC();
            TPtr p = l->Des();
            TInt c = p.Find(_L(": "));
            if (c > 0) p.Replace(c, 2, _L("\t"));
            if (p.Length()) o->AppendL(p);
            CleanupStack::PopAndDestroy(l);
            rest.Set(n < 0 ? TPtrC() : rest.Mid(n + 1));
            }
        Choose(_L("Song info"), *o);
        CleanupStack::PopAndDestroy(2);     // o, msg
        return;
        }
    CAknMessageQueryDialog* dlg = CAknMessageQueryDialog::NewL(*msg);
    dlg->PrepareLC(R_AVKON_MESSAGE_QUERY_DIALOG);
    if (dlg->QueryHeading()) dlg->QueryHeading()->SetTextL(_L("Song info"));
    dlg->RunLD();
    CleanupStack::PopAndDestroy(msg);
    }

// a text of "Label: value" lines: rows in a sheet with the graphics chip, a message box otherwise
void CRealModel::ShowInfoL(const TDesC& aTitle, const TDesC& aText)
    {
    if (iHost && iHost->HostGpu())
        {
        CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(8);
        CleanupStack::PushL(o);
        TPtrC rest(aText);
        while (rest.Length())
            {
            TInt n = rest.Locate('\n');
            HBufC* l = (n < 0 ? rest : rest.Left(n)).AllocLC();
            TPtr p = l->Des();
            TInt c = p.Find(_L(": "));
            if (c > 0) p.Replace(c, 2, _L("\t"));
            if (p.Length()) o->AppendL(p);
            CleanupStack::PopAndDestroy(l);
            rest.Set(n < 0 ? TPtrC() : rest.Mid(n + 1));
            }
        Choose(aTitle, *o);
        CleanupStack::PopAndDestroy(o);
        return;
        }
    CAknMessageQueryDialog* dlg = CAknMessageQueryDialog::NewL(const_cast<TDesC&>(aText));
    dlg->PrepareLC(R_AVKON_MESSAGE_QUERY_DIALOG);
    if (dlg->QueryHeading()) dlg->QueryHeading()->SetTextL(aTitle);
    dlg->RunLD();
    }

void CRealModel::BackupMenuL()
    {
    const TDesC& dd = iSvc->DataDir();
    TTime when;
    TBool has = YtBackup::HasBackup(iFs, dd, when);
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(2);
    CleanupStack::PushL(o);
    o->AppendL(has ? _L("Back up now (replaces the last backup)") : _L("Back up now"));
    if (has) o->AppendL(_L("Restore the backup..."));
    TInt k = Choose(_L("Back up or restore"), *o);
    CleanupStack::PopAndDestroy(o);
    TInt n = 0;
    TBuf<96> t;
    TFileName dir;
    YtBackup::BackupDir(dd, dir);
    if (k == 0)
        {
        // what is in memory first, so the backup has it
        iSvc->Settings().Save();
        TRAP_IGNORE(iPlayer->Stats().SaveL());
        TInt err = YtBackup::BackupL(iFs, dd, n);
        if (err == KErrNone) { t.Format(_L("Backed up %d files to %S"), n, &dir); Toast(t.Left(t.MaxLength())); }
        else Toast(_L("Backup failed (is the card full?)"));
        }
    else if (k == 1 && has)
        {
        CDesCArrayFlat* c = new (ELeave) CDesCArrayFlat(2);
        CleanupStack::PushL(c);
        c->AppendL(_L("Restore, then restart RetroYTM"));
        c->AppendL(_L("Cancel"));
        TInt y = Choose(_L("Replace likes, counts, bookmarks and settings with the backup?"), *c);
        CleanupStack::PopAndDestroy(c);
        if (y != 0) return;
        TInt err = YtBackup::StageRestoreL(iFs, dd, n);
        if (err == KErrNone) Toast(_L("Ready: close RetroYTM and open it again to finish the restore"));
        else Toast(_L("Restore failed"));
        }
    }

void CRealModel::StatsL()
    {
    HBufC* msg = HBufC::NewLC(1200);
    TPtr out = msg->Des();
    iPlayer->Stats().ReportL(out);
    const CPlayCounts& pc = iPlayer->Plays();
    if (pc.Items().Count())
        {
        out.Append(_L("Most played: "));
        out.Append(pc.Items()[0].iTitle.Left(80));
        out.AppendFormat(_L(" (%d plays)"), pc.Count(0));
        out.Append('\n');
        }
    ShowInfoL(_L("Listening stats"), *msg);
    CleanupStack::PopAndDestroy(msg);
    }

void CRealModel::QueueMenuL(TInt aI)
    {
    const CQueue& q = iPlayer->Queue();
    if (aI < 0 || aI >= q.Count()) return;
    TBool cur = aI == q.Index();
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(6);
    CleanupStack::PushL(o);
    if (!cur) { o->AppendL(_L("Play now")); o->AppendL(_L("Play next")); }
    o->AppendL(_L("Move up"));
    o->AppendL(_L("Move down"));
    if (!cur) o->AppendL(_L("Remove from queue"));
    TBuf<128> title(q.At(aI).iTitle);
    TInt k = Choose(title, *o);
    CleanupStack::PopAndDestroy(o);
    if (k < 0) return;
    if (cur) k += 2;
    switch (k)
        {
    case 0: iPlayer->Jump(aI); break;
    case 1:
        {
        TInt i = aI;
        while (i < iPlayer->Queue().Index()) { iPlayer->MoveAt(i, 1); i++; }
        while (i > iPlayer->Queue().Index() + 1) { iPlayer->MoveAt(i, -1); i--; }
        break;
        }
    case 2: iPlayer->MoveAt(aI, -1); break;
    case 3: iPlayer->MoveAt(aI, 1); break;
    case 4: iPlayer->RemoveAt(aI); break;
    default: break;
        }
    SyncPlayer(EFalse);
    Notify(EChgQueue);
    }

void CRealModel::SleepSub(TDes& aOut)
    {
    aOut.Zero();
    if (iSleepAtEnd) { aOut.Copy(_L(" (end of song)")); return; }
    if (iSleepEnd.Int64() == 0) return;
    TTime now;
    now.HomeTime();
    TTimeIntervalMinutes m;
    if (iSleepEnd.MinutesFrom(now, m) != KErrNone) return;
    aOut.Format(_L(" (%d min)"), Max(1, m.Int() + 1));
    }

void CRealModel::SleepRow(TDes& aOut)
    {
    TBuf<24> s;
    SleepSub(s);                        // " (15 min)" or nothing
    aOut.Copy(_L("Sleep timer\t"));
    if (s.Length() > 3) aOut.Append(s.Mid(2, s.Length() - 3));
    else aOut.Append(_L("off"));
    }

void CRealModel::SleepMenuL()
    {
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(6);
    CleanupStack::PushL(o);
    o->AppendL(_L("Off"));
    o->AppendL(_L("15 minutes"));
    o->AppendL(_L("30 minutes"));
    o->AppendL(_L("45 minutes"));
    o->AppendL(_L("1 hour"));
    o->AppendL(_L("End of this song"));
    TInt i = Choose(_L("Sleep timer"), *o);
    CleanupStack::PopAndDestroy(o);
    if (i < 0) return;
    iPlayer->SetSleepMinutes(0);
    iPlayer->SetSleepAtEnd(EFalse);
    iSleepEnd = TTime(0);
    iSleepAtEnd = EFalse;
    if (i == 0) Toast(_L("Sleep timer off"));
    else if (i == 5)
        {
        iPlayer->SetSleepAtEnd(ETrue);
        iSleepAtEnd = ETrue;
        Toast(_L("Stops after this song"));
        }
    else
        {
        static const TInt KMins[] = { 15, 30, 45, 60 };
        TInt m = KMins[i - 1];
        iPlayer->SetSleepMinutes(m);
        iSleepEnd.HomeTime();
        iSleepEnd += TTimeIntervalMinutes(m);
        TBuf<32> t;
        t.Format(_L("Stops in %d minutes"), m);
        Toast(t);
        }
    Notify(EChgLibrary);
    }

void CRealModel::PlayerMenuL()
    {
    CSettings& st = iSvc->Settings();
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(6);
    CleanupStack::PushL(o);
    CUiItem* cur = iCurrent ? iCurrent->CloneL() : NULL;
    CleanupStack::PushL(cur);
    enum { MSleep = 0, MAuto, MMono, MRadio, MList, MInfo, MQuality, MMarks, MKaraoke };
    RArray<TInt> what;
    CleanupClosePushL(what);
#define ROW(id, text) { what.AppendL(id); o->AppendL(text); }
    TBuf<48> t;
    SleepRow(t);
    ROW(MSleep, t);
    TBool offline = st.iOfflineMode, isLocal = cur && yt::IsLocalId(tc::Str8(*cur->iId));
    if (!offline) ROW(MAuto, st.iAutoplay ? _L("Autoplay\ton") : _L("Autoplay\toff"));
    ROW(MMono, st.iOmtpFix ? _L("Mono (OMTP fix)\ton") : _L("Mono (OMTP fix)\toff"));
    if (cur)
        {
        if (!offline) ROW(MRadio, _L("Start radio"));
        if (!offline && !isLocal) ROW(MList, _L("Add to playlist..."));
        DlRowsL(*cur, what, *o);
        ROW(MKaraoke, _L("Karaoke mode"));
        ROW(MMarks, _L("Bookmarks..."));
        ROW(MInfo, _L("Song info"));
        }
    if (VideoOn())
        {
        t.Format(_L("Video quality\t%dp"), iVideoHeight);
        ROW(MQuality, t);
        }
#undef ROW
    TInt i = Choose(cur ? TPtrC(*cur->iTitle) : TPtrC(_L("Player")), *o);
    if (i >= 0) i = what[i];
    if (cur && DlRowL(i, *cur)) { CleanupStack::PopAndDestroy(3); return; }
    switch (i)
        {
    case MSleep: SleepMenuL(); break;
    case MAuto:
        SetSetting(ESetAutoplay, !st.iAutoplay);
        Toast(st.iAutoplay ? _L("Autoplay on") : _L("Autoplay off"));
        break;
    case MMono:
        SetSetting(ESetOmtpFix, !st.iOmtpFix);
        Toast(st.iOmtpFix ? _L("Mono on (FLAC, MP3)") : _L("Stereo"));
        break;
    case MRadio: PlayRadioL(*cur); break;
    case MList: AddToPlaylistL(*cur); break;
    case MInfo: { TRAPD(err, SongInfoL(*cur)); if (err != KErrNone) LogF("song info: %d", err); break; }
    case MQuality: if (VideoOn()) iVideoMode->QualityMenuL(); break;
    case MMarks: BookmarksMenuL(); break;
    case MKaraoke: KaraokeOpenL(); break;
    default: break;
        }
    CleanupStack::PopAndDestroy(3);    // what, cur, o
    }

// ---- the wake-up alarm: every day at a set time, the song chosen for it, starting quiet
static TFileName AlarmFile(const TDesC& aDir)
    {
    TFileName p(aDir);
    p.Append(_L("alarm.txt"));
    return p;
    }

void CRealModel::AlarmRow(TDes& aSub)
    {
    CSettings& st = iSvc->Settings();
    if (!st.iAlarmOn) { aSub.Copy(_L("Off. RetroYTM has to be running")); return; }
    RQItemArray a;
    TRAP_IGNORE(TItemFile::LoadL(iFs, AlarmFile(iSvc->DataDir()), a));
    aSub.Format(_L("%d:%02d every day"), st.iAlarmMin / 60, st.iAlarmMin % 60);
    TInt room = aSub.MaxLength() - aSub.Length() - 4;
    if (a.Count() && room > 0) { aSub.Append(KTechSep); aSub.Append(a[0].iTitle.Left(room)); }
    a.Close();
    }

TBool CRealModel::AlarmTimeL(TInt& aMin)
    {
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(24);
    CleanupStack::PushL(o);
    TBuf<16> t;
    for (TInt h = 0; h < 24; h++) { t.Format(_L("%d:00 to %d:55"), h, h); o->AppendL(t); }
    TInt h = Choose(_L("Wake-up alarm: hour"), *o);
    CleanupStack::PopAndDestroy(o);
    if (h < 0) return EFalse;
    o = new (ELeave) CDesCArrayFlat(12);
    CleanupStack::PushL(o);
    for (TInt m = 0; m < 60; m += 5) { t.Format(_L("%d:%02d"), h, m); o->AppendL(t); }
    TInt m = Choose(_L("Wake-up alarm: minutes"), *o);
    CleanupStack::PopAndDestroy(o);
    if (m < 0) return EFalse;
    aMin = h * 60 + m * 5;
    return ETrue;
    }

void CRealModel::AlarmMenuL()
    {
    if (!iAlarm) return;
    CSettings& st = iSvc->Settings();
    const TQItem* cur = iPlayer->Current();
    enum { ATime = 0, ASong, AOff };
    RArray<TInt> what;
    CleanupClosePushL(what);
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(3);
    CleanupStack::PushL(o);
    if (st.iAlarmOn) { what.AppendL(ATime); o->AppendL(_L("Change the time")); }
    else { what.AppendL(ATime); o->AppendL(cur ? _L("Set it, with the song playing now") : _L("Set it (play a song first)")); }
    if (st.iAlarmOn && cur) { what.AppendL(ASong); o->AppendL(_L("Use the song playing now")); }
    if (st.iAlarmOn) { what.AppendL(AOff); o->AppendL(_L("Turn it off")); }
    TInt k = Choose(_L("Wake-up alarm"), *o);
    CleanupStack::PopAndDestroy(o);
    if (k >= 0) k = what[k];
    CleanupStack::PopAndDestroy(&what);
    if (k < 0) return;
    if (k == AOff) { st.iAlarmOn = 0; st.Save(); iAlarm->Disarm(); Toast(_L("Wake-up alarm off")); return; }
    if (k == ATime && !st.iAlarmOn && !cur) { Toast(_L("Play the song to wake up to, then set the alarm")); return; }
    if (cur && (k == ASong || !st.iAlarmOn))
        {
        RQItemArray a;
        CleanupClosePushL(a);
        a.AppendL(*cur);
        TItemFile::SaveL(iFs, AlarmFile(iSvc->DataDir()), a);
        CleanupStack::PopAndDestroy(&a);
        if (k == ASong) { Toast(_L("The alarm plays this song")); return; }
        }
    TInt m = st.iAlarmMin;
    if (!AlarmTimeL(m)) return;
    st.iAlarmMin = m;
    st.iAlarmOn = 1;
    st.Save();
    iAlarm->Arm(m);
    TBuf<96> t;
    t.Format(_L("Alarm at %d:%02d. Keep RetroYTM running"), m / 60, m % 60);
    if (cur && !cur->iPath.Length() && !iPlayer->IsSaved(cur->iId)) t.Append(_L(" (a saved song rings without a network)"));
    Toast(t);
    }

void CRealModel::WakeAlarmFired()
    {
    LogLine("alarm: fired");
    RQItemArray a;
    TRAPD(le, TItemFile::LoadL(iFs, AlarmFile(iSvc->DataDir()), a));
    if (le == KErrNone && a.Count()) TRAP_IGNORE(iPlayer->PlayQueueL(a, 0));
    a.Close();
    iPlayer->SetRampPm(50);
    iAlarmStep = 0;
    if (!iAlarmRamp) iAlarmRamp = CPeriodic::New(CActive::EPriorityStandard);
    if (iAlarmRamp) { iAlarmRamp->Cancel(); iAlarmRamp->Start(500000, 500000, TCallBack(AlarmRampCb, this)); }
    else iPlayer->SetRampPm(1000);
    Toast(_L("Good morning"));
    }

TInt CRealModel::AlarmRampCb(TAny* aSelf)
    {
    static_cast<CRealModel*>(aSelf)->AlarmRamp();
    return 0;
    }

// half a second a step: 30 s up to the set volume. At 20 s nothing plays yet (no network for a
// streamed song, say): a song on the phone instead, so the alarm still rings.
void CRealModel::AlarmRamp()
    {
    iAlarmStep++;
    TInt pm = 50 + iAlarmStep * 950 / 60;
    if (iAlarmStep == 40 && iPlayer->State() != EPlayPlaying)
        {
        LogLine("alarm: the song did not start, a phone song instead");
        RQItemArray a;
        if (iSvc->HasLocal() && iSvc->Local().Count() > 0)
            {
            TQItem q;
            iSvc->Local().ToItem((TInt)(Math::Random() % (TUint)iSvc->Local().Count()), q);
            if (a.Append(q) == KErrNone) TRAP_IGNORE(iPlayer->PlayQueueL(a, 0));
            }
        a.Close();
        }
    if (pm >= 1000 || iAlarmStep > 80) { pm = 1000; iAlarmRamp->Cancel(); }
    iPlayer->SetRampPm(pm);
    }

// "12:34", or "1:02:03" in a long mix
static void MarkTime(TInt aSecs, TDes& aOut)
    {
    if (aSecs < 0) aSecs = 0;
    if (aSecs >= 3600) aOut.Format(_L("%d:%02d:%02d"), aSecs / 3600, (aSecs / 60) % 60, aSecs % 60);
    else aOut.Format(_L("%d:%02d"), aSecs / 60, aSecs % 60);
    }

// Bookmarks of the song that plays (long mixes, live sets, videos): add one here, jump to one,
// or remove one. Kept in <data dir>bookmarks.txt.
void CRealModel::BookmarksMenuL()
    {
    const TQItem* c = iPlayer->Current();
    if (!c) return;
    if (!iMarks)
        {
        TFileName p(iSvc->DataDir());
        p.Append(_L("bookmarks.txt"));
        iMarks = CBookmarks::NewL(iFs, p);
        }
    TBuf<24> id(c->iId);
    TBuf<128> title(c->iTitle);
    RArray<TInt> ms;
    CleanupClosePushL(ms);
    iMarks->ForL(id, ms);
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(8);
    CleanupStack::PushL(o);
    TInt now = iPlayer->PositionMs();
    TBuf<48> t, tm;
    MarkTime(now / 1000, tm);
    t.Format(_L("Add a bookmark at %S"), &tm);
    o->AppendL(t);
    for (TInt i = 0; i < ms.Count(); i++)
        {
        MarkTime(ms[i] / 1000, tm);
        t.Format(_L("Go to %S"), &tm);
        o->AppendL(t);
        }
    if (ms.Count()) o->AppendL(_L("Remove a bookmark..."));
    TInt k = Choose(title, *o);
    CleanupStack::PopAndDestroy(o);
    if (k == 0)
        {
        TInt err = iMarks->AddL(id, now);
        MarkTime(now / 1000, tm);
        t.Format(err == KErrAlreadyExists ? _L("Already a bookmark at %S") : _L("Bookmark at %S"), &tm);
        Toast(t);
        }
    else if (k >= 1 && k <= ms.Count()) iPlayer->Seek(ms[k - 1]);
    else if (k == ms.Count() + 1 && ms.Count())
        {
        CDesCArrayFlat* r = new (ELeave) CDesCArrayFlat(8);
        CleanupStack::PushL(r);
        for (TInt i = 0; i < ms.Count(); i++)
            {
            MarkTime(ms[i] / 1000, tm);
            t.Format(_L("Remove %S"), &tm);
            r->AppendL(t);
            }
        TInt d = Choose(title, *r);
        CleanupStack::PopAndDestroy(r);
        if (d >= 0 && d < ms.Count()) { iMarks->RemoveL(id, ms[d]); Toast(_L("Bookmark removed")); }
        }
    CleanupStack::PopAndDestroy(&ms);
    }

// what the account keeps; the library itself is this phone's
void CRealModel::AccountMenuL()
    {
    if (!iSvc->SignedIn()) { SignIn(EFalse); return; }
    static const TInt KLists[] = { ELibYtLiked, ELibMyPlaylists, ELibYtAlbums, ELibYtArtists, ELibYtSongs, ELibNewPlaylist };
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(6);
    CleanupStack::PushL(o);
    o->AppendL(_L("Liked music"));
    o->AppendL(_L("Playlists"));
    o->AppendL(_L("Albums"));
    o->AppendL(_L("Artists"));
    o->AppendL(_L("Songs"));
    o->AppendL(_L("New playlist..."));
    TInt i = Choose(_L("My YouTube Music"), *o);
    CleanupStack::PopAndDestroy(o);
    if (i >= 0) LibraryL(KLists[i]);
    }

void CRealModel::AppMenuL()
    {
    if (iHost && iHost->HostGpu())
        {
        CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(6);
        CleanupStack::PushL(o);
        TUiEq eq;
        TBool have = Eq(eq);
        o->AppendL(have && eq.iOn ? _L("Equaliser\ton") : _L("Equaliser\toff"));
        TBuf<48> t;
        SleepRow(t);
        o->AppendL(t);
        o->AppendL(iSvc->Settings().iOfflineMode ? _L("Offline mode\ton") : _L("Offline mode\toff"));
        TBool online = !iSvc->Settings().iOfflineMode;
        if (online) o->AppendL(_L("My YouTube Music..."));
        o->AppendL(_L("Settings"));
        o->AppendL(_L("Exit"));
        TInt i = Choose(_L("RetroYTM"), *o);
        CleanupStack::PopAndDestroy(o);
        if (online && i == 3) { AccountMenuL(); return; }
        if (online && i > 3) i--;
        if (i == 0) iHost->HostEq();
        else if (i == 1) SleepMenuL();
        else if (i == 2) UiAction(EActOffline, 0, NULL);
        else if (i == 3) iHost->HostOpenL(EPageSettings, NULL);
        else if (i == 4) iHost->HostExit();
        return;
        }
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(6);
    CleanupStack::PushL(o);
    o->AppendL(_L("Settings"));
    o->AppendL(_L("Access point..."));
    o->AppendL(_L("Clear the song cache"));
    o->AppendL(_L("About"));
    o->AppendL(_L("Exit"));
    o->AppendL(_L("Minimize"));
    TInt i = Choose(_L("RetroYTM"), *o);
    CleanupStack::PopAndDestroy(o);
    switch (i)
        {
    case 0: if (iHost) iHost->HostOpenL(EPageSettings, NULL); break;
    case 1: AccessPointL(); break;
    case 2: SettingL(ESkClear); break;
    case 3: SettingL(ESkAbout); break;
    case 4: if (iHost) iHost->HostExit(); break;
    case 5: if (iHost) iHost->HostMinimize(); break;
    default: break;
        }
    }

// ------------------------------------------------------------------ playlists (account)
void CRealModel::AddToPlaylistL(const CUiItem& aItem)
    {
    if (yt::IsLocalId(tc::Str8(*aItem.iId))) { Toast(_L("Files on the phone cannot go to a playlist")); return; }
    if (!iSvc->SignedIn()) { Toast(_L("Sign in (Settings) to add to your playlists")); return; }
    HBufC8* vid = aItem.iId->AllocL();
    delete iAddVid;
    iAddVid = vid;
    iAddCount = 1;
    if (iHavePlaylists) { ChoosePlaylistL(); return; }
    Toast(_L("Loading your playlists"));
    iLibChoose = ETrue;
    iLibReq = Max(0, iSvc->Library(ELibPlaylists));
    }

TInt CRealModel::DeferCb(TAny* aSelf)
    {
    CRealModel* m = static_cast<CRealModel*>(aSelf);
    TRAPD(err, m->ChoosePlaylistL());
    if (err != KErrNone) LogF("playlist chooser: %d", err);
    return 0;
    }

void CRealModel::ChoosePlaylistL()
    {
    if (!iAddVid) return;
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(8);
    CleanupStack::PushL(o);
    for (size_t i = 0; i < iYtPlaylists.size(); i++)
        {
        TBuf<80> n;
        tc::ToUtf16(iYtPlaylists[i].title, n);
        o->AppendL(n);
        }
    o->AppendL(_L("New playlist..."));
    TInt j = Choose(_L("Add to playlist"), *o);
    CleanupStack::PopAndDestroy(o);
    if (j < 0) return;
    if (j == (TInt)iYtPlaylists.size())
        {
        TBuf<128> name;
        if (!QueryText(_L("Playlist name"), name)) return;
        name.Trim();
        if (name.Length()) iSvc->CreatePlaylist(name, *iAddVid);
        return;
        }
    if (j >= (TInt)iYtPlaylists.size()) return;      // the list changed under the dialog
    const yt::Item& pl = iYtPlaylists[j];
    yt::Str id = pl.plid;
    if (id.empty()) id = pl.id.size() > 2 && pl.id[0] == 'V' && pl.id[1] == 'L' ? pl.id.substr(2) : pl.id;
    iSvc->AddToPlaylist(tc::Ptr8(id), *iAddVid);
    }

// ------------------------------------------------------------------ library
void CRealModel::LocalSub(TDes& aOut)
    {
    if (!iSvc->HasLocal()) { aOut.Copy(_L("Local music not available")); return; }
    TInt n = iSvc->Local().Count();
    if (iSvc->Local().Scanning()) aOut.Copy(_L("Scanning..."));
    else if (n) aOut.Format(_L("%d songs"), n);
    else aOut.Copy(_L("Music files on the phone"));
    }

void CRealModel::DirsSub(TDes& aOut)
    {
    aOut.Zero();
    const RPointerArray<HBufC>& d = iSvc->Settings().iMusicDirs;
    for (TInt i = 0; i < d.Count() && i < 3; i++)
        {
        if (i) aOut.Append(_L(", "));
        TPtrC p(*d[i]);
        if (p.Length() > 1 && p[p.Length() - 1] == '\\') p.Set(p.Left(p.Length() - 1));
        if (aOut.Length() + p.Length() + 8 < aOut.MaxLength()) aOut.Append(p);
        }
    if (d.Count() > 3) aOut.AppendFormat(_L(" +%d"), d.Count() - 3);
    }

// ------------------------------------------------------------------ local music: sub sections
// Hub rows: id "lx:songs|artists|albums|folders|recent|shuffle". A group row: "lx:a:<artist>",
// "lx:b:<album>", "lx:d:<folder>" (UTF-8). Cover / icon in the thumb: "loc:xxxxxxxx" / "ico:N".
// (TLocGroup is in real_model.h: a name that points into the song objects, so a group costs no heap cell.)
static TInt CmpLocGroup(const TLocGroup& a, const TLocGroup& b) { return a.iName.CompareC(b.iName); }

static TInt RawLocGroup(const TLocGroup& a, const TLocGroup& b) { return a.iName.Compare(b.iName); }

// kind 0 artist, 1 album, 2 folder, 3 language, 4 artist of a song without an album. EFalse = the song has no such tag. aKey points into the song.
static TBool LocKeyP(const CLocalSong& s, TInt aKind, TPtrC& aKey)
    {
    aKey.Set(KNullDesC);
    if (aKind == 4)
        {
        // (the flow makes one entry per artist of them too; no artist: one entry for all)
        if (s.AlbumName().Length()) return EFalse;
        if (s.iArtist) aKey.Set(*s.iArtist);
        return ETrue;
        }
    if (aKind == 0 && s.iArtist) aKey.Set(*s.iArtist);
    else if (aKind == 1) aKey.Set(s.AlbumName());
    else if (aKind == 3) aKey.Set(s.iLang);
    else if (aKind == 2 && s.iPath)
        {
        TInt sl = s.iPath->LocateReverse('\\');
        if (sl > 0) aKey.Set(s.iPath->Left(sl + 1));
        }
    return aKey.Length() > 0;
    }

// The groups of one kind, built once per scan and kept (artists / albums / folders / languages, all
// songs or the hi-res ones). Rebuilt when the song list changed, and never kept while a scan runs.
const RArray<TLocGroup>& CRealModel::LocGroupsL(TInt aKind, TBool aHiRes)
    {
    CLocalScan& ls = iSvc->Local();
    TInt slot = aKind + (aHiRes ? 5 : 0);
    TBool keep = !ls.Scanning();
    if (keep && iLocGGen[slot] == ls.Gen()) return iLocG[slot];
    TUiPerf perf("local groups", slot);
    iLocGGen[slot] = 0;
    iLocG[slot].Reset();
    // CompareC is slow (this took 0.8 s for 584 songs): join the same names with the plain compare,
    // then order only the distinct ones
    RArray<TLocGroup> raw;
    CleanupClosePushL(raw);
    TLinearOrder<TLocGroup> rawOrd(RawLocGroup);
    TLinearOrder<TLocGroup> ord(CmpLocGroup);
    TPtrC key;
    for (TInt i = 0; i < ls.Count(); i++)
        {
        const CLocalSong& s = ls.At(i);
        if (aHiRes && !s.HiRes()) continue;
        if (!LocKeyP(s, aKind, key)) continue;
        TLocGroup g;
        g.iName.Set(key);
        g.iCount = 1;
        g.iFirst = i;
        TInt at = raw.FindInOrder(g, rawOrd);
        if (at >= 0) raw[at].iCount++;
        else raw.InsertInOrderL(g, rawOrd);
        }
    for (TInt i = 0; i < raw.Count(); i++)
        {
        const TLocGroup& g = raw[i];
        TInt e = iLocG[slot].InsertInOrder(g, ord);
        if (e == KErrAlreadyExists)
            {
            TInt at = iLocG[slot].FindInOrder(g, ord);
            if (at < 0) continue;
            TLocGroup& have = iLocG[slot][at];
            have.iCount += g.iCount;
            if (g.iFirst < have.iFirst) { have.iFirst = g.iFirst; have.iName.Set(g.iName); }     // named as its first song
            }
        else if (e != KErrNone) { iLocG[slot].Reset(); User::Leave(e); }
        }
    CleanupStack::PopAndDestroy(&raw);
    if (keep) iLocGGen[slot] = ls.Gen();
    return iLocG[slot];
    }

// hi-res song count and hi-res artist count (the artists come from the kept groups)
void CRealModel::HiresCountsL(TInt& aSongs, TInt& aArtists)
    {
    CLocalScan& ls = iSvc->Local();
    aSongs = 0;
    for (TInt i = 0; i < ls.Count(); i++) if (ls.At(i).HiRes()) aSongs++;
    aArtists = aSongs > 0 ? LocGroupsL(0, ETrue).Count() : 0;
    }

static const TUint32 KLocColors[] = { 0x2E7D6B, 0x7B4FA3, 0xC4572F, 0x3A6EA5, 0x9C8A2E, 0xA33F5B, 0x4F7F3A };

TInt CRealModel::HiResSongs()
    {
    TInt n = 0;
    if (iSvc->HasLocal())
        for (TInt i = 0; i < iSvc->Local().Count(); i++) if (iSvc->Local().At(i).HiRes()) n++;
    return n;
    }

static TBool Matches(const CLocalSong& s, const TDesC& aQuery)
    {
    return (s.iTitle && s.iTitle->FindF(aQuery) >= 0) || (s.iArtist && s.iArtist->FindF(aQuery) >= 0) ||
           (s.iAlbum && s.iAlbum->FindF(aQuery) >= 0) || (s.iPath && s.iPath->FindF(aQuery) >= 0);
    }

// songs that play without the network: the files, then what was downloaded or kept
void CRealModel::LocalFindL(const TDesC& aQuery, TInt aMax, RPointerArray<CUiItem>& aItems)
    {
    if (iSvc->HasLocal())
        for (TInt i = 0; i < iSvc->Local().Count() && aItems.Count() < aMax; i++)
            {
            const CLocalSong& s = iSvc->Local().At(i);
            if (!Matches(s, aQuery)) continue;
            CUiItem* it = LocalItemL(s); CleanupStack::PushL(it); aItems.AppendL(it); CleanupStack::Pop(it);
            }
    for (TInt k = 0; k < 2; k++)
        {
        const RQItemArray& q = k ? iPlayer->History() : iPlayer->Downloads();
        for (TInt i = 0; i < q.Count() && aItems.Count() < aMax; i++)
            {
            if (q[i].iTitle.FindF(aQuery) < 0 && q[i].iArtist.FindF(aQuery) < 0) continue;
            if (q[i].iPath.Length() || yt::IsLocalId(tc::ToUtf8(q[i].iId)) || !iPlayer->IsSaved(q[i].iId)) continue;
            if (k && iPlayer->IsDownload(q[i].iId)) continue;       // is there already
            CUiItem* it = ItemL(q[i]); CleanupStack::PushL(it); aItems.AppendL(it); CleanupStack::Pop(it);
            }
        }
    }

TInt CRealModel::LocalMatches(const TDesC& aQuery)
    {
    TInt n = 0;
    if (iSvc->HasLocal() && aQuery.Length())
        for (TInt i = 0; i < iSvc->Local().Count(); i++) if (Matches(iSvc->Local().At(i), aQuery)) n++;
    return n;
    }

static const char* const KGroupId[] = { "a:", "b:", "d:", "l:", "n:" };

// the rows of one kind of group (artists, albums, folders, languages; 4: songs without an album)
void CRealModel::GroupRowsL(TInt aKind, TBool aHiRes, RPointerArray<CUiItem>& aItems)
    {
    static const TUint32 KCols[] = { 0x2E7D6B, 0x7B4FA3, 0xC4572F, 0x3A6EA5, 0x9C8A2E, 0xA33F5B, 0x4F7F3A };
    CLocalScan& ls = iSvc->Local();
    const RArray<TLocGroup>& g = LocGroupsL(aKind, aHiRes);
    for (TInt i = 0; i < g.Count(); i++)
        {
        const TLocGroup& gr = g[i];
        const CLocalSong& f = ls.At(gr.iFirst);
        yt::Str id(aHiRes ? "lx:h" : "lx:");
        id += KGroupId[aKind];
        id += tc::ToUtf8(gr.iName);
        TPtrC nm(gr.iName);
        TBuf<100> sub;
        TBuf<24> n;
        n.Format(gr.iCount == 1 ? _L("%d song") : _L("%d songs"), gr.iCount);
        if (aKind == 1 && f.iArtist && f.iArtist->Length()) { sub.Copy(f.iArtist->Left(60)); sub.Append(KTechSep); }
        if (aKind == 4)
            {
            sub.Copy(gr.iName.Length() ? gr.iName.Left(60) : _L("Unknown artist"));
            sub.Append(KTechSep);
            nm.Set(_L("Singles"));
            }
        sub.Append(n);
        TBuf8<24> cov;
        cov.Copy(f.iId);
        TUint32 col = KCols[(gr.iName.Length() + (gr.iName.Length() ? gr.iName[0] : 0)) % 7];
        if (aKind == 2)
            {
            nm.Set(gr.iName.Left(gr.iName.Length() - 1));      // the last folder's name
            TInt sl = nm.LocateReverse('\\');
            if (sl >= 0) nm.Set(nm.Mid(sl + 1));
            sub.Append(KTechSep);
            sub.Append(gr.iName.Left(sub.MaxLength() - sub.Length()));
            cov.Copy(_L8("ico:3"));
            }
        else if (aKind == 3) { cov.Copy(_L8("ico:0")); col = 0x2F8FA3; }
        yt::Str cs = tc::Str8(cov);
        CUiItem* it = LocRowL(aKind == 0 ? EKindArtist : (aKind == 1 || aKind == 4 ? EKindAlbum : EKindPlaylist), id.c_str(), nm, sub, cs.c_str(), col);
        CleanupStack::PushL(it);
        aItems.AppendL(it);
        CleanupStack::Pop(it);
        }
    }

static TInt CmpTitle(const CUiItem& a, const CUiItem& b)
    {
    TInt c = a.iTitle->CompareC(*b.iTitle);
    return c ? c : a.iSub->CompareC(*b.iSub);
    }

void CRealModel::LibraryItemsL(TInt aPivot, TBool aHiRes, RPointerArray<CUiItem>& aItems, TDes& aEmpty)
    {
    if (aPivot == EPvPlaylists) { PlaylistRowsL(aItems); return; }
    if (!iSvc->HasLocal()) { aEmpty.Copy(_L("Local music is not available (see the log).")); return; }
    CLocalScan& ls = iSvc->Local();
    if (ls.Scanning()) aEmpty.Copy(_L("Looking for music..."));
    else if (aHiRes) aEmpty.Copy(_L("No hi-res songs. Hi-res means 24-bit or above 48 kHz."));
    else aEmpty.Copy(_L("No music found on this phone. Choose its folders in Settings."));
    if (ls.Count() == 0 && !ls.Scanning()) { iScanLoud = EFalse; iSvc->RescanLocal(); }
    switch (aPivot)
        {
    case EPvSongs:
        for (TInt i = 0; i < ls.Count(); i++)
            {
            if (aHiRes && !ls.At(i).HiRes()) continue;
            CUiItem* it = LocalItemL(ls.At(i)); CleanupStack::PushL(it); aItems.AppendL(it); CleanupStack::Pop(it);
            }
        break;
    case EPvAlbums:
        GroupRowsL(1, aHiRes, aItems);
        GroupRowsL(4, aHiRes, aItems);
        aItems.Sort(TLinearOrder<CUiItem>(CmpTitle));
        break;
    case EPvArtists: GroupRowsL(0, aHiRes, aItems); break;
    case EPvFolders: GroupRowsL(2, aHiRes, aItems); break;
    case EPvLangs: GroupRowsL(3, aHiRes, aItems); break;
    case EPvCount: LocalHubL(aItems); break;        // Symbian Classic: the kinds themselves, as rows
    default: break;
        }
    }

// how many of these can play now: all, or in offline mode those on the phone
TInt CRealModel::PlayableCount(const RQItemArray& aItems)
    {
    TInt n = 0;
    for (TInt i = 0; i < aItems.Count(); i++) if (iPlayer->CanPlay(aItems[i])) n++;
    return n;
    }

void CRealModel::PlaylistRowsL(RPointerArray<CUiItem>& aItems)
    {
    TBuf<80> sub;
    CUiItem* it;
#define PL(id, ttl, sb, ico, col) { it = LocRowL(EKindPlaylist, id, _L(ttl), sb, ico, col); CleanupStack::PushL(it); aItems.AppendL(it); CleanupStack::Pop(it); }
#define PLN(n) sub.Format((n) == 1 ? _L("%d song") : _L("%d songs"), (n))
    PLN(PlayableCount(iSvc->Library().Likes()));
    PL("lx:liked", "Liked songs", sub, "ico:7", 0x6E4310);
    PL("lx:recent", "Recently added", _L("The newest files on this phone"), "ico:6", 0x9C8A2E);
    DownloadsSub(sub);
    PL("lx:dl", "Downloads", sub, "ico:5", 0x3A6EA5);
    PL("lx:kept", "Kept on the phone", _L("Played songs, ready offline"), "ico:0", 0x4F7F3A);
    PLN(PlayableCount(iPlayer->History()));
    PL("lx:history", "History", sub, "ico:8", 0x5B5B66);
    PLN(PlayableCount(iPlayer->Plays().Items()));
    PL("lx:most", "Most played", sub, "ico:8", 0x7A3B5E);
    PL("lx:stats", "Listening stats", _L("Hours this week, top artists"), "ico:6", 0x3B5E7A);
    if (iSvc->HasLocal() && iSvc->Local().ListCount() > 0)
        {
        sub.Format(_L("%d playlist files (m3u)"), iSvc->Local().ListCount());
        PL("lx:lists", "Phone playlists", sub, "ico:8", 0x5E3B7A);
        }
#undef PL
#undef PLN
    }

// play, shuffle or queue (aHow 0, 1, 2) every song of a group
void CRealModel::PlayGroupL(const CUiItem& aItem, TInt aHow)
    {
    RPointerArray<CUiItem> items;
    CleanupStack::PushL(TCleanupItem(ResetItems, &items));
    if (*aItem.iId == _L8("lx:liked") || *aItem.iId == _L8("lx:dl") || *aItem.iId == _L8("lx:kept") || *aItem.iId == _L8("lx:history") || *aItem.iId == _L8("lx:most"))
        {
        TBool kept = *aItem.iId == _L8("lx:kept");
        const RQItemArray& q = *aItem.iId == _L8("lx:liked") ? iSvc->Library().Likes() :
                               *aItem.iId == _L8("lx:most") ? iPlayer->Plays().Items() :
                               (*aItem.iId == _L8("lx:dl") ? iPlayer->Downloads() : iPlayer->History());
        for (TInt i = 0; i < q.Count(); i++)
            {
            if ((kept && !iPlayer->IsCached(q[i].iId)) || !iPlayer->CanPlay(q[i])) continue;
            CUiItem* it = ItemL(q[i]); CleanupStack::PushL(it); items.AppendL(it); CleanupStack::Pop(it);
            }
        }
    else if (aItem.iId->Left(5) == _L8("lx:yt") || *aItem.iId == _L8("lx:signin")) LocalOpenL(aItem);
    else
        {
        HBufC8* sel = aItem.iId->AllocL();
        HBufC8* was = iLocalSel;
        iLocalSel = sel;
        TBuf<160> t;
        TRAPD(err, LocalSelL(items, t));
        iLocalSel = was;
        delete sel;
        User::LeaveIfError(err);
        }
    if (items.Count() && aHow == 2)
        {
        for (TInt i = 0; i < items.Count(); i++) { TQItem q; ToQ(*items[i], q); iPlayer->AddLastL(q); }
        TBuf<48> t;
        t.Format(items.Count() == 1 ? _L("%d song added to the queue") : _L("%d songs added to the queue"), items.Count());
        Toast(t);
        SyncPlayer(EFalse);
        }
    else if (items.Count()) PlayItemsL(items, 0, aHow == 1);
    CleanupStack::PopAndDestroy();
    }

CUiItem* CRealModel::LocRowL(TInt aKind, const char* aId, const TDesC& aTitle, const TDesC& aSub, const char* aThumb, TUint32 aColor)
    {
    yt::Str t, s;
    tc::ToUtf8(aTitle, t);
    tc::ToUtf8(aSub, s);
    CUiItem* it = CUiItem::NewL(aKind, aId, t.c_str(), NULL, NULL, s.c_str(), aThumb, 0);
    it->iColor = aColor;
    return it;
    }

void CRealModel::LocalHubL(RPointerArray<CUiItem>& aItems)
    {
    TUiPerf perf("LocalHubL");
    TBuf<80> sub;
    CUiItem* it;
#define HUB(id, ttl, sb, ico, col) { it = LocRowL(EKindPlaylist, id, _L(ttl), sb, ico, col); CleanupStack::PushL(it); aItems.AppendL(it); CleanupStack::Pop(it); }
    TBool offline = iSvc->Settings().iOfflineMode;
    TInt n = iSvc->HasLocal() ? iSvc->Local().Count() : 0;
    if (n == 0)
        {
        // offline mode with no music files: the YouTube songs kept on the phone still play
        if (offline) LocalHubKeptL(aItems);
        return;
        }
    CLocalScan& ls = iSvc->Local();
    HUB("lx:shuffle", "Shuffle all", _L("Play everything in random order"), "ico:4", 0x2F9E6E);
    sub.Format(_L("%d songs"), n);
    HUB("lx:songs", "All songs", sub, "ico:0", 0x2E7D6B);
    TInt hs = 0, ha = 0;
    HiresCountsL(hs, ha);
    if (hs > 0)
        {
        sub.Format(_L("%d songs, %d artists"), hs, ha);
        HUB("lx:hires", "Hi-Res Audio", sub, "ico:0", 0x9C8A2E);
        }
    sub.Format(_L("%d artists"), LocGroupsL(0, EFalse).Count());
    HUB("lx:artists", "Artists", sub, "ico:1", 0x7B4FA3);
    sub.Format(_L("%d albums"), LocGroupsL(1, EFalse).Count());
    HUB("lx:albums", "Albums", sub, "ico:2", 0xC4572F);
    sub.Format(_L("%d folders"), LocGroupsL(2, EFalse).Count());
    HUB("lx:folders", "Folders", sub, "ico:3", 0x3A6EA5);
    sub.Format(_L("%d languages"), LocGroupsL(3, EFalse).Count());
    HUB("lx:langs", "Languages", sub, "ico:0", 0x2F8FA3);
    HUB("lx:recent", "Recently added", _L("Newest files first"), "ico:6", 0x9C8A2E);
    if (ls.ListCount() > 0)
        {
        sub.Format(ls.ListCount() == 1 ? _L("%d playlist file (m3u)") : _L("%d playlist files (m3u)"), ls.ListCount());
        HUB("lx:lists", "Playlists", sub, "ico:8", 0x7A3B5E);
        }
    if (offline) LocalHubKeptL(aItems);
#undef HUB
    (void)ls;
    }

// offline mode: the Library's Downloads and Kept on the phone rows, in the hub (no Library tab then)
void CRealModel::LocalHubKeptL(RPointerArray<CUiItem>& aItems)
    {
    TBuf<80> sub;
    CUiItem* it;
    sub.Format(_L("%d songs from YouTube Music"), iPlayer->Downloads().Count());
    it = LocRowL(EKindPlaylist, "lx:dl", _L("Downloads"), sub, "ico:5", 0x3A6EA5);
    CleanupStack::PushL(it); aItems.AppendL(it); CleanupStack::Pop(it);
    it = LocRowL(EKindPlaylist, "lx:kept", _L("Kept on the phone"), _L("Played songs, ready offline"), "ico:0", 0x4F7F3A);
    CleanupStack::PushL(it); aItems.AppendL(it); CleanupStack::Pop(it);
    }

// the rows of a list of artists / albums / folders, or the songs of one of them
void CRealModel::LocalSelL(RPointerArray<CUiItem>& aItems, TDes& aTitle)
    {
    aTitle.Copy(_L("On this phone"));
    if (!iSvc->HasLocal() || !iLocalSel) return;
    CLocalScan& ls = iSvc->Local();
    if (*iLocalSel == _L8("hx:artists") || *iLocalSel == _L8("hx:albums") || *iLocalSel == _L8("hx:langs"))
        {
        TInt kind = *iLocalSel == _L8("hx:artists") ? 0 : (*iLocalSel == _L8("hx:albums") ? 1 : 3);
        aTitle.Copy(kind == 0 ? _L("Hi-Res artists") : (kind == 1 ? _L("Hi-Res albums") : _L("Hi-Res languages")));
        if (kind == 1) AlbumFixKick();
        const RArray<TLocGroup>& g = LocGroupsL(kind, ETrue);
        for (TInt i = 0; i < g.Count(); i++)
            {
            const TLocGroup& gr = g[i];
            yt::Str id("lx:");
            id += kind == 0 ? "ha:" : (kind == 1 ? "hb:" : "hl:");
            id += tc::ToUtf8(gr.iName);
            TBuf<100> sub;
            if (kind == 1)
                {
                const CLocalSong& f = ls.At(gr.iFirst);
                sub.Format(_L("%d songs"), gr.iCount);
                if (f.iArtist && f.iArtist->Length()) { TBuf<60> a; a.Copy(f.iArtist->Left(50)); sub.Copy(a); TBuf<24> c; c.Format(_L(", %d songs"), gr.iCount); sub.Append(c); }
                }
            else sub.Format(_L("%d songs"), gr.iCount);
            TBuf8<24> cov;
            cov.Copy(ls.At(gr.iFirst).iId);
            TUint32 col = KLocColors[(gr.iName.Length() + gr.iName[0]) % 7];
            yt::Str cs = tc::Str8(cov);
            CUiItem* it = LocRowL(kind == 0 ? EKindArtist : (kind == 1 ? EKindAlbum : EKindPlaylist), id.c_str(), gr.iName, sub, kind == 3 ? "ico:0" : cs.c_str(), kind == 3 ? 0x2F8FA3 : col);
            CleanupStack::PushL(it);
            aItems.AppendL(it);
            CleanupStack::Pop(it);
            }
        return;
        }
    if (*iLocalSel == _L8("lx:hires:songs"))
        {
        aTitle.Copy(_L("Hi-Res tracks"));
        for (TInt i = 0; i < ls.Count(); i++)
            if (ls.At(i).HiRes()) { CUiItem* it = LocalItemL(ls.At(i)); CleanupStack::PushL(it); aItems.AppendL(it); CleanupStack::Pop(it); }
        return;
        }
    if (*iLocalSel == _L8("lx:lists"))
        {
        aTitle.Copy(_L("Playlists"));
        for (TInt i = 0; i < ls.ListCount(); i++)
            {
            const TDesC& lp = ls.ListPath(i);
            TInt sl = lp.LocateReverse('\\');
            TPtrC name(sl >= 0 ? lp.Mid(sl + 1) : lp);
            TInt dot = name.LocateReverse('.');
            if (dot > 0) name.Set(name.Left(dot));
            yt::Str id("lx:p:");
            id += tc::ToUtf8(lp);
            if (id.size() > 250) continue;
            TPtrC dir(sl >= 0 ? lp.Left(sl + 1) : KNullDesC());
            CUiItem* it = LocRowL(EKindPlaylist, id.c_str(), name, dir, "ico:8", 0x7A3B5E);
            CleanupStack::PushL(it);
            aItems.AppendL(it);
            CleanupStack::Pop(it);
            }
        return;
        }
    if (iLocalSel->Left(5) == _L8("lx:p:") || iLocalSel->Left(6) == _L8("lx:hp:"))
        {
        // a playlist file: its songs that are on the phone, in its order (lx:hp: only the hi-res ones)
        TBool hiOnly = iLocalSel->Left(6) == _L8("lx:hp:");
        TInt pp = hiOnly ? 6 : 5;
        TFileName lp;
        tc::ToUtf16(iLocalSel->Mid(pp), lp);
        TInt sl = lp.LocateReverse('\\');
        TPtrC name(sl >= 0 ? lp.Mid(sl + 1) : TPtrC(lp));
        TInt dot = name.LocateReverse('.');
        aTitle.Copy((dot > 0 ? name.Left(dot) : name).Left(aTitle.MaxLength()));
        RFile f;
        if (f.Open(iFs, lp, EFileRead | EFileShareReadersOnly) != KErrNone) return;
        TInt size = 0;
        f.Size(size);
        if (size <= 0 || size > 256 * 1024) { f.Close(); return; }
        HBufC8* buf = HBufC8::NewLC(size);
        TPtr8 b = buf->Des();
        TInt re = f.Read(b);
        f.Close();
        if (re != KErrNone) { CleanupStack::PopAndDestroy(buf); return; }
        yt::Str text((const char*)b.Ptr(), (size_t)b.Length());
        CleanupStack::PopAndDestroy(buf);
        yt::M3uList pl;
        yt::Str dir8 = tc::ToUtf8(sl >= 0 ? lp.Left(sl + 1) : TPtrC(lp));
        if (!yt::ParseM3u(text, dir8, pl)) return;
        if (!pl.title.empty()) { TBuf<80> t; tc::ToUtf16(pl.title, t); aTitle.Copy(t.Left(aTitle.MaxLength())); }
        TInt missing = 0, allN = 0, hiN = 0;
        for (size_t i = 0; i < pl.paths.size(); i++)
            {
            TFileName sp;
            tc::ToUtf16(pl.paths[i], sp);
            const CLocalSong* s = ls.FindPath(sp);
            if (!s) { missing++; continue; }
            if (hiOnly && !s->HiRes()) continue;
            allN++;
            if (s->HiRes()) hiN++;
            CUiItem* it = LocalItemL(*s); CleanupStack::PushL(it); aItems.AppendL(it); CleanupStack::Pop(it);
            }
        if (hiOnly) { TBuf<90> t(aTitle.Left(80)); aTitle.Copy(t); aTitle.Append(_L(" (Hi-Res)")); }
        else if (hiN > 0 && hiN < allN)
            {
            yt::Str id("lx:hp:");
            id += yt::Str((const char*)iLocalSel->Ptr() + 5, (size_t)(iLocalSel->Length() - 5));
            if (id.size() < 250) HiresRowL(aItems, id.c_str(), hiN, allN);
            }
        if (missing) LogF("playlist: %d of %d songs are not in the scanned music", missing, (TInt)pl.paths.size());
        return;
        }
    TBuf8<8> p3;
    p3.Copy(iLocalSel->Left(5));
    if (*iLocalSel == _L8("lx:artists") || *iLocalSel == _L8("lx:albums") || *iLocalSel == _L8("lx:folders") || *iLocalSel == _L8("lx:langs"))
        {
        TInt kind = *iLocalSel == _L8("lx:artists") ? 0 : (*iLocalSel == _L8("lx:albums") ? 1 : (*iLocalSel == _L8("lx:folders") ? 2 : 3));
        aTitle.Copy(kind == 0 ? _L("Artists") : (kind == 1 ? _L("Albums") : (kind == 2 ? _L("Folders") : _L("Languages"))));
        const RArray<TLocGroup>& g = LocGroupsL(kind, EFalse);
        for (TInt i = 0; i < g.Count(); i++)
            {
            const TLocGroup& gr = g[i];
            yt::Str id("lx:");
            id += kind == 0 ? "a:" : (kind == 1 ? "b:" : (kind == 2 ? "d:" : "l:"));
            id += tc::ToUtf8(gr.iName);
            TBuf<100> sub;
            TPtrC nm(gr.iName);
            if (kind == 2)
                {
                TPtrC full(gr.iName);                       // show the last folder name, path in the sub line
                TPtrC trim = full.Left(full.Length() - 1);
                TInt sl = trim.LocateReverse('\\');
                nm.Set(sl >= 0 ? trim.Mid(sl + 1) : trim);
                sub.Format(_L("%d songs, %S"), gr.iCount, &full);
                }
            else if (kind == 1)
                {
                const CLocalSong& f = ls.At(gr.iFirst);
                sub.Format(_L("%d songs"), gr.iCount);
                if (f.iArtist && f.iArtist->Length()) { sub.Copy(f.iArtist->Left(50)); TBuf<24> c; c.Format(_L(", %d songs"), gr.iCount); sub.Append(c); }
                }
            else sub.Format(_L("%d songs"), gr.iCount);
            TBuf8<24> cov;
            if (kind != 2) cov.Copy(ls.At(gr.iFirst).iId);
            else cov.Copy(_L8("ico:3"));
            if (kind == 3) cov.Copy(_L8("ico:0"));
            TUint32 col = kind == 3 ? 0x2F8FA3 : KLocColors[(gr.iName.Length() + gr.iName[0]) % 7];
            yt::Str cs = tc::Str8(cov);
            CUiItem* it = LocRowL(kind == 0 ? EKindArtist : (kind == 1 ? EKindAlbum : EKindPlaylist), id.c_str(), nm, sub, cs.c_str(), col);
            CleanupStack::PushL(it);
            aItems.AppendL(it);
            CleanupStack::Pop(it);
            }
        return;
        }
    // songs: a recent list, or one artist / album / folder
    TBool recent = *iLocalSel == _L8("lx:recent");
    TBool hires = EFalse;
    TInt kind = -1;
    TFileName want;
    TInt pre = 5;                                   // length of the "lx:a:" style prefix
    if (iLocalSel->Left(5) == _L8("lx:a:")) kind = 0;
    else if (iLocalSel->Left(5) == _L8("lx:b:")) kind = 1;
    else if (iLocalSel->Left(5) == _L8("lx:d:")) kind = 2;
    else if (iLocalSel->Left(5) == _L8("lx:l:")) kind = 3;
    else if (iLocalSel->Left(6) == _L8("lx:ha:")) { kind = 0; hires = ETrue; pre = 6; }
    else if (iLocalSel->Left(6) == _L8("lx:hb:")) { kind = 1; hires = ETrue; pre = 6; }
    else if (iLocalSel->Left(6) == _L8("lx:hl:")) { kind = 3; hires = ETrue; pre = 6; }
    else if (iLocalSel->Left(6) == _L8("lx:hd:")) { kind = 2; hires = ETrue; pre = 6; }
    else if (iLocalSel->Left(5) == _L8("lx:n:")) kind = 4;
    else if (iLocalSel->Left(6) == _L8("lx:hn:")) { kind = 4; hires = ETrue; pre = 6; }
    if (kind >= 0) tc::ToUtf16(iLocalSel->Mid(pre), want);
    if (recent) aTitle.Copy(_L("Recently added"));
    else if (kind == 2)
        {
        TPtrC trim = want.Left(want.Length() - 1);
        TInt sl = trim.LocateReverse('\\');
        aTitle.Copy((sl >= 0 ? trim.Mid(sl + 1) : trim).Left(aTitle.MaxLength()));
        }
    else if (kind == 4) aTitle.Copy(_L("Singles"));
    else if (kind >= 0) aTitle.Copy(want.Left(aTitle.MaxLength()));
    if (hires && kind >= 0 && aTitle.Length() + 10 <= aTitle.MaxLength()) aTitle.Append(_L(" (Hi-Res)"));
    if (recent)
        {
        TInt n = ls.Count();
        HBufC8* used = HBufC8::NewLC(Max(1, n));
        used->Des().SetLength(n);
        used->Des().Fill(0);
        for (TInt r = 0; r < 50 && r < n; r++)
            {
            TInt best = -1;
            for (TInt i = 0; i < n; i++)
                if ((*used)[i] == 0 && (best < 0 || ls.At(i).iMtime > ls.At(best).iMtime)) best = i;
            if (best < 0) break;
            used->Des()[best] = 1;
            CUiItem* it = LocalItemL(ls.At(best)); CleanupStack::PushL(it); aItems.AppendL(it); CleanupStack::Pop(it);
            }
        CleanupStack::PopAndDestroy(used);
        return;
        }
    TPtrC key;
    TInt allN = 0, hiN = 0;
    for (TInt i = 0; i < ls.Count(); i++)
        {
        if (hires && !ls.At(i).HiRes()) continue;
        if (!LocKeyP(ls.At(i), kind, key) || key.CompareC(want)) continue;
        allN++;
        if (ls.At(i).HiRes()) hiN++;
        CUiItem* it = LocalItemL(ls.At(i)); CleanupStack::PushL(it); aItems.AppendL(it); CleanupStack::Pop(it);
        }
    // an artist / album / folder / language with hi-res and normal versions: a row on top that opens
    // (or plays, from its menu) only the hi-res ones
    if (!hires && kind >= 0 && hiN > 0 && hiN < allN)
        {
        static const char KLetter[] = { 'a', 'b', 'd', 'l', 'n' };
        yt::Str id("lx:h");
        id += KLetter[kind];
        id += ':';
        id += yt::Str((const char*)iLocalSel->Ptr() + pre, (size_t)(iLocalSel->Length() - pre));
        HiresRowL(aItems, id.c_str(), hiN, allN);
        }
    }

// "Hi-Res only: 12 of 30 songs" as the list's first row
void CRealModel::HiresRowL(RPointerArray<CUiItem>& aItems, const char* aId, TInt aHi, TInt aAll)
    {
    TBuf<80> sub;
    sub.Format(_L("%d of %d songs, 24-bit or above 48 kHz"), aHi, aAll);
    CUiItem* it = LocRowL(EKindPlaylist, aId, _L("Hi-Res only"), sub, "ico:0", 0x9C8A2E);
    CleanupStack::PushL(it);
    aItems.InsertL(it, 0);
    CleanupStack::Pop(it);
    }

void CRealModel::LocalOpenL(const CUiItem& aItem)
    {
    if (*aItem.iId == _L8("lx:dl")) { OpenListL(EKeyDownloads, EFalse); return; }
    if (*aItem.iId == _L8("lx:kept")) { OpenListL(EKeyCached, EFalse); return; }
    if (*aItem.iId == _L8("lx:liked")) { OpenListL(EKeyLiked, EFalse); return; }
    if (*aItem.iId == _L8("lx:history")) { OpenListL(EKeyHistory, EFalse); return; }
    if (*aItem.iId == _L8("lx:most")) { OpenListL(EKeyMostPlayed, EFalse); return; }
    if (*aItem.iId == _L8("lx:stats")) { TRAP_IGNORE(StatsL()); return; }
    if (*aItem.iId == _L8("lx:signin")) { SignIn(EFalse); return; }
    if (*aItem.iId == _L8("lx:ytliked")) { LibraryL(ELibYtLiked); return; }
    if (*aItem.iId == _L8("lx:ytalbums")) { LibraryL(ELibYtAlbums); return; }
    if (*aItem.iId == _L8("lx:ytartists")) { LibraryL(ELibYtArtists); return; }
    if (*aItem.iId == _L8("lx:ytsongs")) { LibraryL(ELibYtSongs); return; }
    if (*aItem.iId == _L8("lx:ytnew")) { LibraryL(ELibNewPlaylist); return; }
    if (!iSvc->HasLocal()) return;
    if (*aItem.iId == _L8("lx:songs")) { OpenListSoonL(EKeyLocal, _L("All songs")); return; }
    if (*aItem.iId == _L8("lx:hires")) { OpenListSoonL(EKeyHiresHub, _L("Hi-Res Audio")); return; }
    if (*aItem.iId == _L8("lx:hires:songs")) { OpenListSoonL(EKeyHires, _L("Hi-Res tracks")); return; }
    if (*aItem.iId == _L8("lx:hires:artists") || *aItem.iId == _L8("lx:hires:albums") || *aItem.iId == _L8("lx:hires:langs"))
        {
        delete iLocalSel;
        iLocalSel = (*aItem.iId == _L8("lx:hires:artists")) ? (HBufC8*)_L8("hx:artists").AllocL() :
                    (*aItem.iId == _L8("lx:hires:albums") ? (HBufC8*)_L8("hx:albums").AllocL() : (HBufC8*)_L8("hx:langs").AllocL());
        TBuf<40> ht;
        if (aItem.iTitle) ht.Copy(aItem.iTitle->Left(ht.MaxLength()));
        OpenListSoonL(EKeyLocalSel, ht);
        return;
        }
    if (*aItem.iId == _L8("lx:shuffle"))
        {
        CLocalScan& ls = iSvc->Local();
        RPointerArray<CUiItem> all;
        CleanupStack::PushL(TCleanupItem(ResetItems, &all));
        for (TInt i = 0; i < ls.Count(); i++)
            {
            CUiItem* it = LocalItemL(ls.At(i)); CleanupStack::PushL(it); all.AppendL(it); CleanupStack::Pop(it);
            }
        if (all.Count()) PlayItemsL(all, 0, ETrue);
        CleanupStack::PopAndDestroy();
        return;
        }
    HBufC8* sel = aItem.iId->AllocL();
    delete iLocalSel;
    iLocalSel = sel;
    // with the graphics chip the page slides in with its rows (a list made meanwhile would stop the slide)
    if (iHost && iHost->HostGpu()) { OpenListL(EKeyLocalSel, EFalse); return; }
    TBuf<60> st;
    if (aItem.iTitle) st.Copy(aItem.iTitle->Left(st.MaxLength()));
    OpenListSoonL(EKeyLocalSel, st);
    }

// Opening a long list: push the page with its header and "Loading..." and draw it at once, then build
// the rows from a low-priority callback. The tap answers in one frame instead of after the whole build.
void CRealModel::OpenListSoonL(TInt aKey, const TDesC& aTitle)
    {
    if (!iHost) return;
    RPointerArray<CUiItem> none;
    iHost->HostListL(aTitle, _L("Loading..."), none, aKey, EFalse);
    iHost->HostFlush();
    iSoonKey = aKey;
    if (!iSoon->IsActive()) iSoon->CallBack();
    }

// Library > On this phone / Hi-Res Audio: the hub page shows at once, its rows follow
void CRealModel::OpenLocalHubSoonL(TInt aArg)
    {
    if (iSvc->HasLocal() && iSvc->Local().Count() == 0 && !iSvc->Local().Scanning()) { iScanLoud = EFalse; iSvc->RescanLocal(); }
    if (aArg == ELibLocal) OpenListSoonL(EKeyLocalHub, _L("On this phone"));
    else OpenListSoonL(EKeyHiresHub, _L("Hi-Res Audio"));
    }

TInt CRealModel::SoonCb(TAny* aSelf)
    {
    CRealModel* m = static_cast<CRealModel*>(aSelf);
    TInt key = m->iSoonKey;
    m->iSoonKey = 0;
    // Back or another page in the meantime: nothing to fill
    if (key && m->iHost && m->iHost->HostPageType() == EPageList && m->iHost->HostPageKey() == key)
        TRAP_IGNORE(m->OpenListL(key, ETrue));
    return 0;
    }

void CRealModel::OpenListL(TInt aKey, TBool aReplace)
    {
    if (!iHost) return;
    TUiPerf perf("OpenListL", aKey);
    RPointerArray<CUiItem> items;
    CleanupStack::PushL(TCleanupItem(ResetItems, &items));
    TPtrC title, empty;
    TBuf<160> emptyBuf;
    switch (aKey)
        {
    case EKeyLiked:
        {
        const RQItemArray& l = iSvc->Library().Likes();
        for (TInt i = 0; i < l.Count(); i++)
            {
            if (!iPlayer->CanPlay(l[i])) continue;
            CUiItem* it = ItemL(l[i]); CleanupStack::PushL(it);
            if (l[i].iPath.Length() || iPlayer->IsDownload(l[i].iId)) KeptSubL(*it, l[i]);
            items.AppendL(it); CleanupStack::Pop(it);
            }
        title.Set(_L("Liked songs"));
        empty.Set(_L("Tap the heart on the player to like a song."));
        break;
        }
    case EKeyHistory:
    case EKeyCached:
        {
        const RQItemArray& h = iPlayer->History();
        for (TInt i = 0; i < h.Count(); i++)
            {
            if ((aKey == EKeyCached && !iPlayer->IsCached(h[i].iId)) || !iPlayer->CanPlay(h[i])) continue;
            CUiItem* it = ItemL(h[i]); CleanupStack::PushL(it);
            // (History: only the cheap ones, so a long list still opens at once)
            if (aKey == EKeyCached || h[i].iPath.Length() || iPlayer->IsDownload(h[i].iId)) KeptSubL(*it, h[i]);
            items.AppendL(it); CleanupStack::Pop(it);
            }
        title.Set(aKey == EKeyHistory ? _L("History") : _L("Kept on the phone"));
        empty.Set(aKey == EKeyHistory ? _L("Songs you play show up here.") :
                  _L("Songs you play are kept here for offline listening."));
        break;
        }
    case EKeyMostPlayed:
        {
        CPlayCounts& pc = iPlayer->Plays();
        const RQItemArray& h = pc.Items();
        for (TInt i = 0; i < h.Count(); i++)
            {
            if (!iPlayer->CanPlay(h[i])) continue;
            CUiItem* it = ItemL(h[i]); CleanupStack::PushL(it);
            TBuf<180> s;
            s.Copy(it->iArtist->Left(120));
            if (s.Length()) s.Append(KTechSep);
            s.AppendFormat(pc.Count(i) == 1 ? _L("%d play") : _L("%d plays"), pc.Count(i));
            HBufC* hs = s.AllocL();
            delete it->iSub;
            it->iSub = hs;
            items.AppendL(it); CleanupStack::Pop(it);
            }
        title.Set(_L("Most played"));
        empty.Set(_L("Songs you play often show up here."));
        break;
        }
    case EKeyLocal:
        {
        if (!iSvc->HasLocal())
            {
            title.Set(_L("On this phone"));
            empty.Set(_L("Local music is not available (see the log)."));
            break;
            }
        CLocalScan& ls = iSvc->Local();
        TInt hiN = 0;
        for (TInt i = 0; i < ls.Count(); i++)
            {
            if (ls.At(i).HiRes()) hiN++;
            CUiItem* it = LocalItemL(ls.At(i)); CleanupStack::PushL(it); items.AppendL(it); CleanupStack::Pop(it);
            }
        if (hiN > 0 && hiN < ls.Count()) HiresRowL(items, "lx:hires:songs", hiN, ls.Count());
        title.Set(_L("On this phone"));
        if (ls.Scanning()) emptyBuf.Copy(_L("Looking for music..."));
        else
            {
            TBuf<100> d;
            DirsSub(d);
            emptyBuf.Format(_L("No music found in %S. Change the folders in Settings."), &d);
            }
        empty.Set(emptyBuf);
        break;
        }
    case EKeyLocalFind:
        {
        title.Set(iLocalQuery);
        empty.Set(_L("No match on this phone."));
        if (!iSvc->HasLocal()) break;
        CLocalScan& ls = iSvc->Local();
        for (TInt i = 0; i < ls.Count(); i++)
            {
            const CLocalSong& s = ls.At(i);
            if (!Matches(s, iLocalQuery)) continue;
            CUiItem* it = LocalItemL(ls.At(i)); CleanupStack::PushL(it); items.AppendL(it); CleanupStack::Pop(it);
            }
        break;
        }
    case EKeyHiresHub:
        {
        title.Set(_L("Hi-Res Audio"));
        if (!iSvc->HasLocal()) { empty.Set(_L("Local music is not available (see the log).")); break; }
        CLocalScan& ls = iSvc->Local();
        TInt hs = 0, ha = 0;
        HiresCountsL(hs, ha);
        TInt hal = hs > 0 ? LocGroupsL(1, ETrue).Count() : 0;
        TBuf<80> sub;
        CUiItem* it;
#define HUB2(id, ttl, sb, ico, col) { it = LocRowL(EKindPlaylist, id, _L(ttl), sb, ico, col); CleanupStack::PushL(it); items.AppendL(it); CleanupStack::Pop(it); }
        sub.Format(_L("%d songs"), hs);
        HUB2("lx:hires:songs", "All hi-res tracks", sub, "ico:0", 0x9C8A2E);
        sub.Format(_L("%d artists"), ha);
        HUB2("lx:hires:artists", "Artists with hi-res tracks", sub, "ico:1", 0x7B4FA3);
        sub.Format(_L("%d albums"), hal);
        HUB2("lx:hires:albums", "Albums with hi-res tracks", sub, "ico:2", 0xC4572F);
        sub.Format(_L("%d languages"), hs > 0 ? LocGroupsL(3, ETrue).Count() : 0);
        HUB2("lx:hires:langs", "Languages", sub, "ico:0", 0x2F8FA3);
#undef HUB2
        empty.Set(_L("No hi-res tracks found. Hi-res means 24-bit or above 48 kHz FLAC."));
        break;
        }
    case EKeyHires:
        {
        title.Set(_L("Hi-Res tracks"));
        if (!iSvc->HasLocal()) { empty.Set(_L("Local music is not available (see the log).")); break; }
        CLocalScan& ls = iSvc->Local();
        for (TInt i = 0; i < ls.Count(); i++)
            {
            const CLocalSong& s = ls.At(i);
            if (!s.HiRes()) continue;
            CUiItem* it = LocalItemL(ls.At(i));
            CleanupStack::PushL(it);
            items.AppendL(it);
            CleanupStack::Pop(it);
            }
        empty.Set(_L("No hi-res tracks found. Hi-res means 24-bit or above 48 kHz FLAC."));
        break;
        }
    case EKeyLocalHub:
        LocalHubL(items);
        title.Set(_L("On this phone"));
        empty.Set(_L("No music found. Change the folders in Settings."));
        break;
    case EKeyLocalSel:
        LocalSelL(items, emptyBuf);
        title.Set(emptyBuf);
        empty.Set(_L("Nothing here."));
        break;
    case EKeyDownloads:
    case KListKeyVideos:
        {
        for (TInt i = 0; i < iVidDl->Count(); i++)
            {
            CUiItem* it = VideoItemL(i); CleanupStack::PushL(it);
            items.AppendL(it); CleanupStack::Pop(it);
            }
        if (aKey == KListKeyVideos)
            {
            title.Set(_L("Videos"));
            empty.Set(_L("No videos yet. When online, use Download in a song's menu, or the button on its video."));
            break;
            }
        const RQItemArray& d = iPlayer->Downloads();
        for (TInt i = 0; i < d.Count(); i++)
            {
            CUiItem* it = ItemL(d[i]); CleanupStack::PushL(it);
            KeptSubL(*it, d[i]);
            items.AppendL(it); CleanupStack::Pop(it);
            }
        title.Set(_L("Downloads"));
        empty.Set(_L("Use Download in a song's ... menu to keep it, or its video, on the phone."));
        break;
        }
    default:
        break;
        }
    iHost->HostListL(title, empty, items, aKey, aReplace);
    CleanupStack::PopAndDestroy();
    }

void CRealModel::YtLibrary(TLibraryKind aKind)
    {
    if (!iSvc->SignedIn()) { Toast(_L("Sign in first (Settings)")); return; }
    Toast(_L("Loading..."));
    iLibChoose = iLibQuiet = EFalse;
    iLibReq = Max(0, iSvc->Library(aKind));
    }

void CRealModel::LibraryL(TInt aArg)
    {
    switch (aArg)
        {
    case ELibLiked: OpenListL(EKeyLiked, EFalse); break;
    case ELibHistory: OpenListL(EKeyHistory, EFalse); break;
    case ELibMostPlayed: OpenListL(EKeyMostPlayed, EFalse); break;
    case ELibStats: TRAP_IGNORE(StatsL()); break;
    case ELibCached: OpenListL(EKeyCached, EFalse); break;
    case ELibDownloads: OpenListL(EKeyDownloads, EFalse); break;
    case ELibVideos: OpenListL(KListKeyVideos, EFalse); break;
    case ELibLocal:
        if (iSvc->HasLocal() && iSvc->Local().Count() == 0 && !iSvc->Local().Scanning()) { iScanLoud = EFalse; iSvc->RescanLocal(); }
        OpenListL(EKeyLocalHub, EFalse);
        break;
    case ELibHires:
        if (iSvc->HasLocal() && iSvc->Local().Count() == 0 && !iSvc->Local().Scanning()) { iScanLoud = EFalse; iSvc->RescanLocal(); }
        OpenListL(EKeyHiresHub, EFalse);
        break;
    case ELibMyPlaylists: YtLibrary(ELibPlaylists); break;
    case ELibYtAlbums: YtLibrary(ELibAlbums); break;
    case ELibYtArtists: YtLibrary(ELibArtists); break;
    case ELibYtSongs: YtLibrary(ELibSongs); break;
    case ELibYtLiked:
        {
        CUiItem* it = CUiItem::NewL(EKindPlaylist, "VLLM", "Liked music", NULL, NULL, "Your likes on YouTube Music", NULL, 0);
        CleanupStack::PushL(it);
        if (iHost) iHost->HostOpenL(EPageDetail, it);
        CleanupStack::PopAndDestroy(it);
        break;
        }
    case ELibNewPlaylist:
        {
        if (!iSvc->SignedIn()) { Toast(_L("Sign in first (Settings)")); break; }
        TBuf<128> name;
        if (!QueryText(_L("Playlist name"), name)) break;
        name.Trim();
        if (name.Length()) iSvc->CreatePlaylist(name, KNullDesC8);
        break;
        }
    case ELibSignIn: SignIn(EFalse); break;
    case ELibSettings: if (iHost) iHost->HostOpenL(EPageSettings, NULL); break;
    case ELibExplore: if (iHost) iHost->HostOpenL(EPageExplore, NULL); break;
    default: break;
        }
    }

TBool CRealModel::RowsL(TInt aPage, RPointerArray<CUiRow>& aRows)
    {
    TUiPerf perf("RowsL", aPage);
    TBuf<160> sub;
#define TITLE(t) { CUiRow* r = CUiRow::NewLC(0, t, KNullDesC, -1); aRows.AppendL(r); CleanupStack::Pop(r); }
#define ROW(a, t, s, ic) { CUiRow* r = CUiRow::NewLC(a, t, s, ic); aRows.AppendL(r); CleanupStack::Pop(r); }
    CSettings& st = iSvc->Settings();
    if (aPage == EPageLibrary)
        {
        TITLE(_L("Your library"));
        sub.Format(_L("%d songs"), iSvc->Library().Likes().Count());
        ROW(ELibLiked, _L("Liked songs"), sub, EIcHeartOn);
        ROW(ELibHistory, _L("History"), _L("Recently played"), EIcQueue);
        ROW(ELibMostPlayed, _L("Most played"), _L("Your top songs"), EIcNote);
        ROW(ELibStats, _L("Listening stats"), _L("Hours this week, top artists"), EIcNote);
        LocalSub(sub);
        ROW(ELibLocal, _L("On this phone"), sub, EIcNote);
        if (iSvc->HasLocal() && iSvc->Local().Scanning()) sub.Copy(_L("Scanning..."));
        else if (iSvc->HasLocal())
            {
            TInt hs = 0, ha = 0;
            TRAPD(he, HiresCountsL(hs, ha));
            if (he != KErrNone) { hs = 0; ha = 0; }
            if (hs > 0) sub.Format(_L("%d songs, %d artists"), hs, ha);
            else sub.Copy(_L("24-bit or above 48 kHz tracks"));
            }
        else sub.Copy(_L("Local music not available"));
        ROW(ELibHires, _L("Hi-Res Audio"), sub, EIcLibrary);
        DownloadsSub(sub);
        ROW(ELibDownloads, _L("Downloads"), sub, EIcDl);
        ROW(ELibCached, _L("Kept on the phone"), _L("Played songs, ready offline"), EIcNote);
        TITLE(_L("YouTube Music account"));
        if (iSvc->SignedIn())
            {
            ROW(ELibYtLiked, _L("Liked music"), _L("Your likes on the account"), EIcThumbUpOn);
            ROW(ELibMyPlaylists, _L("Your playlists"), KNullDesC, EIcQueue);
            ROW(ELibYtAlbums, _L("Albums"), KNullDesC, EIcLibrary);
            ROW(ELibYtArtists, _L("Artists"), KNullDesC, EIcPerson);
            ROW(ELibYtSongs, _L("Songs"), _L("Liked videos and songs"), EIcNote);
            ROW(ELibNewPlaylist, _L("New playlist"), KNullDesC, EIcPlus);
            }
        else
            ROW(ELibSignIn, _L("Sign in with a cookie"), KCookieHint, EIcPerson);
        TITLE(_L("App"));
        ROW(ELibSettings, _L("Settings"), _L("Playback, music folders, account"), EIcGear);
        return ETrue;
        }
    if (aPage != EPageSettings) return EFalse;
    TITLE(_L("Account"));
    if (iSvc->SignedIn())
        {
        const yt::Account& a = iSvc->Account();
        HBufC* n = tc::ToUtf16L(a.name.empty() ? yt::Str("Signed in") : a.name);
        CleanupStack::PushL(n);
        sub.Copy(_L("Tap to sign out"));
        ROW(ESkSignOut, *n, sub, EIcPerson);
        CleanupStack::PopAndDestroy(n);
        }
    else ROW(ESkSignIn, _L("Sign in with a cookie"), KCookieHint, EIcPerson);
    TITLE(_L("ListenBrainz"));
    if (!st.iLbToken.empty() && iSvc->HasScrobbler())
        {
        sub.Format(_L("On, %d waiting. "), iSvc->Scrobbler().Pending());
        sub.Append(iSvc->Scrobbler().Status().Left(sub.MaxLength() - sub.Length()));
        }
    else sub.Copy(_L("Off. Tap to paste your user token"));
    ROW(ESkLb, _L("ListenBrainz token"), sub, EIcQueue);
    TITLE(_L("Playback"));
    ROW(ESkAutoplay, _L("Autoplay"), st.iAutoplay ? _L("On: related songs after the queue") : _L("Off"), EIcShuffle);
    ROW(ESkOmtp, _L("Mono for OMTP jack"), st.iOmtpFix ? _L("On: for a CTIA headset in an OMTP jack (FLAC, MP3)") : _L("Off: normal stereo"), EIcGear);
    if (st.iEqProfile.Length() && iEqProfileSet.n > 0)
        sub.Copy(st.iEqProfile.Left(1) == _L("*") ? st.iEqProfile.Mid(1) : st.iEqProfile.Left(sub.MaxLength()));
    else sub.Copy(_L("None. Or ParametricEQ .txt files in the eq folder"));
    ROW(ESkEqProfile, _L("IEM profile (equaliser)"), sub, EIcNote);
    AlarmRow(sub);
    ROW(ESkAlarm, _L("Wake-up alarm"), sub, EIcNote);
    if (st.iXfadeSecs > 0) sub.Format(_L("%d s: each song fades out, the next fades in"), st.iXfadeSecs);
    else sub.Copy(_L("Off: songs change at once"));
    ROW(ESkXfade, _L("Fade between songs"), sub, EIcShuffle);
    ROW(ESkLevel, _L("Volume levelling"), st.iLevel ? _L("On: loud songs are turned down to match") : _L("Off: every song as it is"), EIcNote);
    ROW(ESkMultiPress, _L("Press the headset button twice or three times"), st.iMultiPress ? _L("On: twice = next song, three times = previous") : _L("Off: every press is play / pause at once"), EIcShuffle);
    ROW(ESkHoldSkip, _L("Hold volume to skip songs"), st.iHoldSkip ? _L("On: hold up = next, hold down = previous") : _L("Off: volume buttons only change volume"), EIcShuffle);
    ROW(ESkButtonTest, _L("Headset button test"), iButtonTest ? _L("On: each button press shows a message") : _L("Off: tap, then press your headset buttons"), EIcGear);
    ROW(ESkVideoStart, _L("Video starts"), st.iVideoStart ? _L("At the song's moment (slower to load)") : _L("From the beginning"), EIcVideoBox);
    SleepSub(sub);
    if (sub.Length() == 0) sub.Copy(_L("Off"));
    ROW(ESkSleep, _L("Sleep timer"), sub, EIcNote);
    TITLE(_L("Network"));
    {
    TInt ns = iSvc->Library().Searches().Count();
    if (ns) sub.Format(ns == 1 ? _L("%d recent search") : _L("%d recent searches"), ns);
    else sub.Copy(_L("Nothing searched yet"));
    }
    ROW(ESkClearSearches, _L("Clear search history"), sub, EIcSearch);
    {
        TTime when;
        if (YtBackup::HasBackup(iFs, iSvc->DataDir(), when))
            {
            TBuf<40> d;
            TRAP_IGNORE(when.FormatL(d, _L("%F%D.%M.%Y %H:%T")));
            sub.Format(_L("Last backup %S"), &d);
            }
        else sub.Copy(_L("Likes, counts, bookmarks, settings to the card"));
        ROW(ESkBackup, _L("Back up or restore"), sub, EIcGear);
    }
    ROW(ESkLyricsOffline, _L("Lyrics in offline mode"), st.iLyricsOffline ? _L("On: still load when there is a connection") : _L("Off: nothing connects"), EIcNote);
    ROW(ESkOffline, _L("Offline mode"), st.iOfflineMode ? _L("On: only the music on this phone") : _L("Off: connects when needed"), EIcGear);
    RegionSub(sub);
    ROW(ESkRegion, _L("Region"), sub, EIcExploreO);
    TITLE(_L("Display"));
    ROW(ESkInterface, _L("Interface"), st.iUiStyle == yt::StyleClassic ? _L("Symbian Classic from the next start") : _L("Modern"), EIcGear);
    {
    TInt rot = st.iRotation >= 0 && st.iRotation <= 2 ? st.iRotation : YtmRotationDefault();
    sub.Copy(rot == 1 ? _L("Portrait") : (rot == 2 ? _L("Landscape") : _L("Auto: follows the phone")));
    }
    ROW(ESkRotation, _L("Screen rotation"), sub, EIcGear);
    TBool gpu = iHost && iHost->HostGpu();           // its screens have one size and one start page
    if (!gpu) ROW(ESkScale, _L("Size"), st.iUiScale == 1 ? _L("Large") : (st.iUiScale == 2 ? _L("Larger") : _L("Normal")), EIcGear);
    ROW(ESkStatusBar, _L("Status bar"), st.iStatusBar ? _L("Shown (clock, battery, signal)") : _L("Hidden: full screen"), EIcGear);
    TITLE(_L("Text"));
    ROW(ESkRomanize, _L("Romanise titles"), st.iRomanize ? _L("On: Indic scripts in Latin letters") : _L("Off"), EIcNote);
    TITLE(_L("Music on this phone"));
    if (!gpu) ROW(ESkStartOn, _L("Start on"), st.iStartOn ? _L("On this phone") : _L("Home (On this phone when offline)"), EIcHomeO);
    DirsSub(sub);
    ROW(ESkMusicDirs, _L("Music folders"), sub, EIcLibrary);
    LocalSub(sub);
    ROW(ESkRescan, _L("Scan for music now"), sub, EIcExploreO);
    TITLE(_L("Storage and network"));
    if (st.iDownloadDir.Length()) sub.Copy(st.iDownloadDir.Left(sub.MaxLength()));
    else sub.Copy(_L("App storage. Tap to choose a music folder"));
    ROW(ESkDlDir, _L("Download folder"), sub, EIcDl);
    ROW(ESkRetryDl, _L("Retry failed downloads"), KNullDesC, EIcDl);
    ROW(ESkClear, _L("Clear the song cache"), _L("Downloads are kept"), EIcMinus);
    ROW(ESkAp, _L("Access point"), st.iIap ? _L("Chosen") : _L("Phone default"), EIcExploreO);
    TITLE(_L("App"));
    if (!gpu) ROW(ESkFake, _L("UI test mode"), _L("Made-up data + scroll test on the next start, once"), EIcGear);
    if (!gpu) ROW(KSetBench, _L("Scroll test"), _L("60 rows, frame stats in the log"), EIcQueue);
    sub.Copy(_L8("RetroYTM " RYTMN_VERSION));
    ROW(ESkAbout, _L("About"), sub, EIcLogo);
    ROW(KSetMinimize, _L("Minimize"), _L("Keep playing in the background"), EIcDown);
    ROW(KSetExit, _L("Exit"), _L("Close RetroYTM (stops the music)"), EIcClose);
#undef TITLE
#undef ROW
    return ETrue;
    }

// ------------------------------------------------------------------ now playing: format and source
// "FLAC 24-bit / 48 kHz" (a file on the phone), "AAC" (YouTube Music audio). Returns 0 = nothing known,
// 1 = offline (file on the phone, or a finished download), 2 = streaming
TInt CRealModel::PlayerFormat(TDes& aOut)
    {
    aOut.Zero();
    if (!iCurrent || !iCurrent->iId) return 0;
    if (VideoOn()) { aOut.Format(_L("Video %dp"), iVideoMode->Height()); return 2; }
    TBuf<24> id;
    if (iCurrent->iId->Length() < id.MaxLength()) id.Copy(*iCurrent->iId);
    if (id.Left(4) == _L("loc:"))
        {
        const CLocalSong* s = iSvc->HasLocal() ? iSvc->Local().FindId(id) : NULL;
        if (!s || !s->iPath) return 0;
        QualityText(*s, aOut);
        return 1;
        }
    aOut.Copy(_L("AAC"));
    TInt bytes = 0, ms = 0;
    if (iPlayer->KeptFile(id, bytes, ms))
        KeptQualityText(bytes, ms > 0 ? ms / 1000 : iCurrent->iDurSecs, aOut);
    if (iPlayer->IsDownload(id)) return 1;
    return iPlayer->IsSaved(id) ? 3 : 2;      // 3: streamed and kept in the song cache (temporary)
    }

// ------------------------------------------------------------------ Song / Video switch
TInt CRealModel::AvMode()
    {
    if (!iCurrent) return -1;
    // no switch where there is no video to switch to
    if (!VideoOn() && (yt::IsLocalId(tc::Str8(*iCurrent->iId)) ||
                       (iSvc->Settings().iOfflineMode && !VideoSaved(*iCurrent)))) return -1;
    return iVideoMode ? iVideoMode->State() : 0;
    }

TBool CRealModel::VmSameMoment()
    {
    return iSvc->Settings().iVideoStart == 1;
    }

void CRealModel::VmRestoreRotation()
    {
    if (VmBare()) return;                   // the graphics-chip screens turn back by themselves
    YtmApplyRotation(iSvc->Settings().iRotation);
    }

// aArg 1: the song's video (from where the "Video starts" setting says); 0: back to the song;
// 2: choose the quality; 3: download the video that plays; 4: close the video, the song stays paused
void CRealModel::AvModeL(TInt aArg)
    {
    TBool offline = iSvc->Settings().iOfflineMode;
    if (aArg == 2)
        {
        if (offline) Toast(_L("Offline: the saved video plays in the quality it has"));
        else if (VideoOn()) iVideoMode->QualityMenuL();
        return;
        }
    if (aArg == 4) { if (iVideoMode) iVideoMode->Close(); return; }
    if (!iCurrent || !iCurrent->iId) return;
    TInt v = VideoOf(*iCurrent), vs = v >= 0 ? (TInt)iVidDl->State(v) : (TInt)CVideoDl::ENone;
    if (aArg == 3)
        {
        if (vs == CVideoDl::ENone || vs == CVideoDl::EFailed)
            {
            if (offline) Toast(_L("Offline mode is on")); else AskDownloadL(*iCurrent, ETrue);
            return;
            }
        if (vs == CVideoDl::ESaved) { Toast(_L("This video is on the phone already")); return; }
        VideoMenuL(v);
        return;
        }
    if (aArg == 0)
        {
        TBuf<24> id;
        if (iCurrent->iId->Length() <= id.MaxLength()) id.Copy(*iCurrent->iId);
        if (offline && VideoOn() && !iPlayer->IsSaved(id)) { Toast(_L("Only the video of this song is on the phone")); return; }
        if (iVideoMode) iVideoMode->Song();
        return;
        }
    if (iCurrent->iId->Left(4) == _L8("loc:")) { Toast(_L("Video not available")); return; }
    if (offline && vs != CVideoDl::ESaved) { Toast(_L("Videos need the network: offline mode is on")); return; }
    if (!iVideoMode)
        {
        if (iVideoHeight <= 0) iVideoHeight = 360;
        iVideoMode = CVideoMode::NewL(iSvc->Hub(), iSvc->Session(), iFs, *iPlayer, *this);
        if (iSvc->HasThumbs()) iVideoMode->SetThumbs(&iSvc->Thumbs());
        iVideoMode->SetSaved(iVidDl);
        }
    if (vs == CVideoDl::ESaved)
        {
        TBuf8<16> vid;
        iVidDl->VideoId(v, vid);
        iVideoMode->Know(*iCurrent->iId, vid);
        }
    const TDesC& artist = iCurrent->iArtist->Length() ? *iCurrent->iArtist : *iCurrent->iSub;
    iVideoMode->VideoL(*iCurrent->iId, *iCurrent->iTitle, artist, iCurrent->iKind == EKindVideo);
    }

// ------------------------------------------------------------------ settings
void CRealModel::RegionSub(TDes& aOut)
    {
    CSettings& st = iSvc->Settings();
    TInt idx = st.iRegion > 0 && st.iRegion <= yt::RegionCount() ? st.iRegion - 1 : -1;
    aOut.Zero();
    if (idx >= 0)
        aOut.Copy(TPtrC8((const TUint8*)yt::RegionAt(idx).name));
    else
        {
        TLocale loc;
        TInt a = yt::RegionFromDial(loc.CountryCode());
        aOut.Copy(_L("Auto: "));
        if (a >= 0) { TBuf<40> t; t.Copy(TPtrC8((const TUint8*)yt::RegionAt(a).name)); aOut.Append(t); }
        else aOut.Append(_L("unknown, using United States"));
        }
    aOut.Append(_L(". Changes what Home shows"));
    }

TBool CRealModel::PickFolderL(const TDesC& aTitle, const TDesC& aStart, TDes& aOut)
    {
    TFileName path(aStart);
    for (;;)
        {
        CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(16);
        CleanupStack::PushL(o);
        RPointerArray<HBufC> names;
        if (path.Length() == 0)
            {
            CLocalScan::ListDrives(iFs, names);
            for (TInt i = 0; i < names.Count(); i++) o->AppendL(*names[i]);
            TBuf<64> t(aTitle.Left(50));
            t.Append(_L(": drive"));
            TInt k = Choose(t, *o);
            if (k >= 0 && k < names.Count()) path.Copy(*names[k]);
            names.ResetAndDestroy();
            CleanupStack::PopAndDestroy(o);
            if (k < 0) return EFalse;
            continue;
            }
        CLocalScan::ListFolders(iFs, path, names);
        o->AppendL(_L("Use this folder"));
        o->AppendL(_L("New folder..."));
        o->AppendL(_L(".. (up)"));
        for (TInt i = 0; i < names.Count(); i++) o->AppendL(*names[i]);
        TInt k = Choose(path, *o);
        TFileName next(path);
        if (k >= 3 && k - 3 < names.Count())
            {
            if (next.Length() + names[k - 3]->Length() + 1 < next.MaxLength())
                { next.Append(*names[k - 3]); next.Append('\\'); }
            }
        names.ResetAndDestroy();
        CleanupStack::PopAndDestroy(o);
        if (k < 0) return EFalse;
        if (k == 0) { aOut.Copy(path); return ETrue; }
        if (k == 1)
            {
            TBuf<64> nm;
            if (QueryText(_L("New folder name"), nm))
                {
                nm.Trim();
                TFileName p2(path);
                if (p2.Length() + nm.Length() + 1 < p2.MaxLength()) { p2.Append(nm); p2.Append('\\'); }
                else nm.Zero();
                if (nm.Length() && iFs.MkDirAll(p2) == KErrNone) path.Copy(p2);
                else Toast(_L("Cannot create that folder"));
                }
            continue;
            }
        if (k == 2)
            {
            TFileName parent;
            if (CLocalScan::ParentOf(path, parent)) path.Copy(parent);
            else path.Zero();
            continue;
            }
        path.Copy(next);
        }
    }

void CRealModel::MusicDirsL()
    {
    CSettings& st = iSvc->Settings();
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(8);
    CleanupStack::PushL(o);
    o->AppendL(_L("Add a folder..."));
    for (TInt i = 0; i < st.iMusicDirs.Count(); i++)
        {
        TBuf<160> t(_L("Remove "));
        t.Append(st.iMusicDirs[i]->Left(150));
        o->AppendL(t);
        }
    o->AppendL(_L("Reset to default"));
    TInt k = Choose(_L("Music folders"), *o);
    CleanupStack::PopAndDestroy(o);
    if (k < 0) return;
    if (k == 0)
        {
        TFileName d;
        if (!PickFolderL(_L("Add music folder"), KNullDesC, d)) return;
        st.AddMusicDirL(d);
        Toast(_L("Added. Looking for music..."));
        }
    else if (k <= st.iMusicDirs.Count())
        {
        st.RemoveMusicDir(k - 1);
        Toast(_L("Removed"));
        }
    else
        {
        st.SetMusicDirsDefault();
        Toast(_L("Folders reset"));
        }
    st.Save();
    iScanLoud = ETrue;
    iSvc->RescanLocal();
    Notify(EChgLibrary);
    }

void CRealModel::DownloadDirL()
    {
    CSettings& st = iSvc->Settings();
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(2);
    CleanupStack::PushL(o);
    o->AppendL(_L("Choose a folder..."));
    o->AppendL(_L("Use app storage"));
    TInt k = Choose(_L("Download folder"), *o);
    CleanupStack::PopAndDestroy(o);
    if (k == 0)
        {
        TFileName d;
        if (!PickFolderL(_L("Download folder"), st.iDownloadDir, d)) return;
        st.iDownloadDir.Copy(d);
        st.Save();
        iPlayer->SetExportDir(d);
        TInt n = iPlayer->ExportSaved();
        LogF("moved %d saved songs", n);
        TBuf<200> t(_L("New downloads go to "));
        t.Append(d.Left(170));
        Toast(t);
        }
    else if (k == 1)
        {
        st.iDownloadDir.Zero();
        st.Save();
        iPlayer->SetExportDir(KNullDesC);
        Toast(_L("Downloads stay in app storage"));
        }
    Notify(EChgLibrary);
    }

void CRealModel::AccessPointL()
    {
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(8);
    CleanupStack::PushL(o);
    RArray<TUint32> ids;
    CleanupClosePushL(ids);
    o->AppendL(_L("Phone default"));
    ids.AppendL(0);
    CCommsDatabase* db = CCommsDatabase::NewL(EDatabaseTypeIAP);
    CleanupStack::PushL(db);
    CCommsDbTableView* v = db->OpenTableLC(TPtrC(IAP));
    TInt err = v->GotoFirstRecord();
    while (err == KErrNone)
        {
        TBuf<KCommsDbSvrMaxFieldLength> name;
        TUint32 id = 0;
        TRAPD(e, v->ReadTextL(TPtrC(COMMDB_NAME), name); v->ReadUintL(TPtrC(COMMDB_ID), id));
        if (e == KErrNone) { o->AppendL(name); ids.AppendL(id); }
        err = v->GotoNextRecord();
        }
    CleanupStack::PopAndDestroy(2);    // v, db
    TInt k = Choose(_L("Access point"), *o);
    if (k >= 0)
        {
        CSettings& st = iSvc->Settings();
        st.iIap = (TInt)ids[k];
        st.Save();
        iSvc->ApplySettings();
        TBuf<80> t(_L("Connects with "));
        t.Append((*o)[k].Left(60));
        Toast(t);
        for (TInt f = 0; f < EFeedCount; f++)       // reload what failed
            if (iState[f] == ELoadError)
                {
                if (f == EFeedHome) LoadHome();
                else if (f == EFeedExplore) Busy(f, iSvc->Explore());
                }
        Notify(EChgLibrary);
        }
    CleanupStack::PopAndDestroy(2);    // ids, o
    }

void CRealModel::SignIn(TBool aQuiet)
    {
    iAuthQuiet = aQuiet;
    iAccountReq = iSvc->SignIn();
    }

void CRealModel::SignOutL()
    {
    CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(2);
    CleanupStack::PushL(o);
    o->AppendL(_L("Sign out (deletes cookie.txt)"));
    o->AppendL(_L("Cancel"));
    TInt k = Choose(_L("Sign out?"), *o);
    CleanupStack::PopAndDestroy(o);
    if (k != 0) return;
    iSvc->SignOut();
    iHavePlaylists = EFalse;
    iYtPlaylists.clear();
    Toast(_L("Signed out"));
    ReloadRoots();
    Notify(EChgLibrary);
    }

void CRealModel::SettingL(TInt aArg)
    {
    CSettings& st = iSvc->Settings();
    switch (aArg)
        {
    case ESkSignIn: SignIn(EFalse); break;
    case ESkSignOut: SignOutL(); break;
    case ESkLb:
        {
        TBuf<128> t;
        tc::ToUtf16(st.iLbToken, t);
        if (!QueryText(_L("ListenBrainz user token (empty = off)"), t)) break;
        t.Trim();
        tc::ToUtf8(t, st.iLbToken);
        st.Save();
        if (iSvc->HasScrobbler()) iSvc->Scrobbler().TokenChanged();
        Toast(t.Length() ? _L("ListenBrainz on") : _L("ListenBrainz off"));
        break;
        }
    case ESkAutoplay: SetSetting(ESetAutoplay, !st.iAutoplay); break;
    case ESkSleep: case KSetSleep: SleepMenuL(); break;
    case ESkOmtp: SetSetting(ESetOmtpFix, !st.iOmtpFix); break;
    case ESkOffline:
        SetSetting(ESetOfflineMode, !st.iOfflineMode);
        Toast(st.iOfflineMode ? _L("Offline mode on") : _L("Offline mode off"));
        break;
    case ESkRomanize:
        SetSetting(ESetRomanize, !st.iRomanize);
        Toast(st.iRomanize ? _L("Romanised titles on") : _L("Romanised titles off"));
        break;
    case ESkMusicDirs: MusicDirsL(); break;
    case ESkRescan:
        iScanLoud = ETrue;
        iSvc->RescanLocal();
        Toast(_L("Looking for music..."));
        break;
    case ESkDlDir: DownloadDirL(); break;
    case ESkRetryDl:
        {
        TInt n = iPlayer->RetryDownloads() + iVidDl->Retry();
        TBuf<40> t;
        if (n) t.Format(_L("Trying %d again"), n); else t.Copy(_L("Nothing to retry"));
        Toast(t);
        break;
        }
    case ESkClear:
        {
        TInt n = iPlayer->ClearCache();
        TBuf<40> t;
        t.Format(_L("Removed %d songs"), n);
        Toast(t);
        break;
        }
    case ESkAp: AccessPointL(); break;
    case ESkRotation:
        {
        CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(3);
        CleanupStack::PushL(o);
        o->AppendL(_L("Auto"));
        o->AppendL(_L("Portrait"));
        o->AppendL(_L("Landscape"));
        TInt k = Choose(_L("Screen rotation"), *o);
        CleanupStack::PopAndDestroy(o);
        if (k < 0) break;
        st.iRotation = k;
        st.Save();
        YtmApplyRotation(k);             // the view lays itself out again for the new size
        break;
        }
    case ESkScale:
        {
        CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(3);
        CleanupStack::PushL(o);
        o->AppendL(_L("Normal"));
        o->AppendL(_L("Large"));
        o->AppendL(_L("Larger"));
        TInt k = Choose(_L("Size"), *o);
        CleanupStack::PopAndDestroy(o);
        if (k < 0) break;
        st.iUiScale = k;
        gUiScalePct = k == 1 ? 115 : (k == 2 ? 130 : 100);
        st.Save();
        if (iHost) iHost->HostScaleChanged();
        break;
        }
    case ESkInterface:
        {
        CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(2);
        CleanupStack::PushL(o);
        o->AppendL(_L("Modern"));
        o->AppendL(_L("Symbian Classic"));
        TInt k = Choose(_L("Interface"), *o);
        TInt style = k == 1 ? yt::StyleClassic : yt::StyleModern;
        if (k >= 0 && style != st.iUiStyle)
            {
            o->Reset();
            o->AppendL(_L("Change at the next start"));
            o->AppendL(_L("Cancel"));
            if (Choose(style == yt::StyleClassic ? _L("Change to Symbian Classic?") : _L("Keep Modern?"), *o) == 0)
                {
                st.iUiStyle = style;
                if (st.Save() != KErrNone) Toast(_L("Could not save the setting"));
                else if (style == yt::StyleClassic) Toast(_L("Changes the next time you start"));
                }
            }
        CleanupStack::PopAndDestroy(o);
        break;
        }
    case ESkStatusBar:
        st.iStatusBar = st.iStatusBar ? 0 : 1;
        st.Save();
        if (iHost) iHost->HostStatusBar(st.iStatusBar != 0);
        break;
    case ESkVolBar:
        {
        CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(2);
        CleanupStack::PushL(o);
        o->AppendL(_L("Always"));
        o->AppendL(_L("Button / volume keys (card)"));
        TInt k = Choose(_L("Volume bar"), *o);
        CleanupStack::PopAndDestroy(o);
        if (k < 0) break;
        SetSetting(ESetVolBar, k);
        break;
        }
    case ESkRegion:
        {
        CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(yt::RegionCount() + 1);
        CleanupStack::PushL(o);
        o->AppendL(_L("Auto (phone locale)"));
        for (TInt i = 0; i < yt::RegionCount(); i++)
            {
            TBuf<40> n;
            n.Copy(TPtrC8((const TUint8*)yt::RegionAt(i).name));
            o->AppendL(n);
            }
        TInt k = Choose(_L("Region"), *o);
        CleanupStack::PopAndDestroy(o);
        if (k < 0 || k == st.iRegion) break;
        st.iRegion = k;
        st.Save();
        iSvc->Session().ApplyRegion(ETrue);      // new gl / hl, cached visitor and session dropped
        ReloadRoots();
        Toast(_L("Region changed: Home reloads"));
        break;
        }
    case ESkBackup:
        BackupMenuL();
        break;
    case ESkClearSearches:
        iSvc->Library().ClearSearches();
        Toast(_L("Search history cleared"));
        break;
    case ESkLyricsOffline:
        st.iLyricsOffline = st.iLyricsOffline ? 0 : 1;
        st.Save();
        iSvc->SetLyricsEvenOffline(st.iLyricsOffline != 0);
        Toast(st.iLyricsOffline ? _L("Lyrics load in offline mode when there is a connection") : _L("Offline mode: lyrics only from the phone"));
        break;
    case ESkEqProfile:
        ChooseEqProfileL();
        break;
    case ESkAlarm:
        AlarmMenuL();
        break;
    case ESkXfade:
        {
        static const TInt KSecs[] = { 0, 2, 4, 6, 8, 10 };
        CDesCArrayFlat* o = new (ELeave) CDesCArrayFlat(6);
        CleanupStack::PushL(o);
        TBuf<24> t;
        for (TInt i = 0; i < 6; i++)
            {
            if (KSecs[i] == 0) t.Copy(_L("Off"));
            else t.Format(_L("%d seconds"), KSecs[i]);
            if (KSecs[i] == st.iXfadeSecs) t.Append(_L(" (now)"));
            o->AppendL(t);
            }
        TInt k = Choose(_L("Fade between songs"), *o);
        CleanupStack::PopAndDestroy(o);
        if (k >= 0)
            {
            st.iXfadeSecs = KSecs[k];
            st.Save();
            iPlayer->SetXfade(st.iXfadeSecs);
            }
        break;
        }
    case ESkLevel:
        st.iLevel = st.iLevel ? 0 : 1;
        st.Save();
        iPlayer->SetLevelling(st.iLevel != 0, &CLocalScan::FileGainCb);
        Toast(st.iLevel ? _L("Volume levelling on from the next song") : _L("Volume levelling off from the next song"));
        break;
    case ESkMultiPress:
        st.iMultiPress = st.iMultiPress ? 0 : 1;
        st.Save();
        iPlayer->SetMultiPress(st.iMultiPress != 0);
        Toast(st.iMultiPress ? _L("Headset button: twice = next, three times = previous") : _L("Headset button: play / pause only"));
        break;
    case ESkHoldSkip:
        st.iHoldSkip = st.iHoldSkip ? 0 : 1;
        st.Save();
        iPlayer->SetHoldSkip(st.iHoldSkip != 0);
        Toast(st.iHoldSkip ? _L("Hold volume up / down to skip songs") : _L("Volume buttons only change volume"));
        break;
    case ESkButtonTest:
        iButtonTest = !iButtonTest;
        Toast(iButtonTest ? _L("Button test on: press your headset buttons") : _L("Button test off"));
        break;
    case ESkVideoStart:
        st.iVideoStart = st.iVideoStart ? 0 : 1;
        st.Save();
        Toast(st.iVideoStart ? _L("Videos start at the song's moment") : _L("Videos start from the beginning"));
        break;
    case ESkStartOn:
        st.iStartOn = st.iStartOn ? 0 : 1;
        st.Save();
        Toast(st.iStartOn ? _L("Starts on: On this phone") : _L("Starts on: Home"));
        break;
    case ESkFake:
        {
        TEntry e;
        if (iFs.Entry(KFakeUiFlag, e) == KErrNone)
            {
            iFs.Delete(KFakeUiFlag);
            Toast(_L("UI test mode cancelled"));
            }
        else
            {
            RFile f;
            if (f.Replace(iFs, KFakeUiFlag, EFileWrite) == KErrNone) f.Close();
            Toast(_L("UI test mode on the next start (once)"));
            }
        break;
        }
    case ESkAbout:
        // name, maker, the support page and its QR code (as in the other RetroSym apps)
        if (!iAbout) iAbout = CAboutView::NewL(*this);
        break;
    case KSetMinimize: if (iHost) iHost->HostMinimize(); return;
    case KSetExit: if (iHost) iHost->HostExit(); return;
    default: break;
        }
    Notify(EChgLibrary);
    }

TBool CRealModel::UiAction(TInt aAct, TInt aArg, const CUiItem* aItem)
    {
    TInt err = KErrNone;
    switch (aAct)
        {
    case EActOpen:
        if (!aItem || aItem->iId->Left(3) != _L8("lx:")) return EFalse;
        TRAP(err, LocalOpenL(*aItem));
        break;
    case EActLib:
        if (aArg == ELibLocal || aArg == ELibHires) { TRAP(err, OpenLocalHubSoonL(aArg)); break; }
        TRAP(err, LibraryL(aArg));
        break;
    case EActSetting:
        if (aArg == KSetBench) return EFalse;       // the view's scroll test
        TRAP(err, SettingL(aArg));
        break;
    case EActAppMenu: TRAP(err, AppMenuL()); break;
    case EActSearch:
        {
        // on the phone's music pages the search button searches the phone, not YouTube Music
        TInt key = iHost && iHost->HostPageType() == EPageList ? iHost->HostPageKey() : 0;
        if (key != EKeyLocal && key != EKeyLocalHub && key != EKeyLocalSel && key != EKeyHires &&
            key != EKeyHiresHub && key != EKeyLocalFind) return EFalse;
        }
        // fall through
    case EActFindLocal:
        {
        TInt key = iHost ? iHost->HostPageKey() : 0;
        TBuf<64> q(iLocalQuery);
        if (aAct == EActFindLocal && aArg == 1 && iQuery) q.Copy(iQuery->Left(q.MaxLength()));
        else if (!QueryText(_L("Search this phone"), q)) break;
        q.Trim();
        if (q.Length() == 0) break;
        iLocalQuery.Copy(q);
        TRAP(err, OpenListL(EKeyLocalFind, key == EKeyLocalFind));
        break;
        }
    case EActChip:
        iChip = iChip == aArg ? -1 : aArg;
        LoadHome();
        break;
    case EActAvMode:
        TRAP(err, AvModeL(aArg));
        break;
    case EActOffline:
        {
        TBool on = !iSvc->Settings().iOfflineMode;
        SetSetting(ESetOfflineMode, on);
        Toast(on ? _L("Offline: only the music on this phone") : _L("Online: YouTube Music"));
        break;
        }
    default:
        return EFalse;
        }
    (void)aItem;
    if (err != KErrNone) { LogF("ui action %d: %d", aAct, err); Toast(_L("Something went wrong")); }
    return ETrue;
    }

// ------------------------------------------------------------------ local music
void CRealModel::LocalScanDone(TInt aErr)
    {
    LogF("local scan done %d: %d songs", aErr, iSvc->HasLocal() ? iSvc->Local().Count() : 0);
    if (iScanLoud)
        {
        TBuf<40> t;
        LocalSub(t);
        Toast(t);
        iScanLoud = EFalse;
        }
    AlbumFixKick();                     // folder-dump albums: their real albums
    if (iHost && iHost->HostPageKey() == EKeyLocal) TRAP_IGNORE(OpenListL(EKeyLocal, ETrue));
    if (iHost && (iHost->HostPageKey() == EKeyLocalHub || iSvc->Settings().iOfflineMode))
        TRAP_IGNORE(OpenListL(EKeyLocalHub, ETrue));      // (offline: the start page, under any page)
    Notify(EChgLibrary);
    }

// ------------------------------------------------------------------ thumbnails
void CRealModel::FetchThumb(const TDesC8& aUrl)
    {
    HBufC8* u = aUrl.Alloc();
    if (!u) return;
    if (iThumbQ.Append(u) != KErrNone) { delete u; return; }
    if (!iThumbCb->IsActive()) iThumbCb->CallBack();
    }

TInt CRealModel::ThumbCb(TAny* aSelf)
    {
    static_cast<CRealModel*>(aSelf)->ThumbPump();
    return 0;
    }

void CRealModel::ThumbPump()
    {
    // CUiThumbs asks from inside its Get(): answer later, from here. Cached answers are cheap and
    // drain at once; cutting a cover out of a song (reads up to 1.5 MB) is done one per slice, so
    // touches and redraws (higher priority than this callback) run in between.
    HB_STAGE("thumb pump");
    while (iThumbQ.Count())
        {
        HBufC8* u = iThumbQ[0];
        iThumbQ.Remove(0);
        TBool slow = EFalse;
        TFileName path;
        if (!iSvc->HasThumbs()) { if (iUiThumbs) iUiThumbs->FileFailed(*u); }
        else if (u->Left(4) == _L8("loc:"))
            {
            iSvc->Thumbs().FilePath(*u, path);              // fills path (hash.jpg) even if missing
            TBuf<24> id;
            id.Copy(*u);
            const CLocalSong* s = iSvc->HasLocal() ? iSvc->Local().FindId(id) : NULL;
            if (!s || !s->iPath) { if (iUiThumbs) iUiThumbs->FileFailed(*u); }
            else
                {
                // cache key: song path (inside the id) + the song's size and mtime. A cover cached
                // after the song was last changed is reused; a "no cover" marker likewise
                TFileName none(path);
                none.Append(_L(".no"));
                TTime songT(0), cacheT(0);
                TBool songOk = iFs.Modified(*s->iPath, songT) == KErrNone;
                TEntry ce;
                if (songOk && iFs.Entry(path, ce) == KErrNone && ce.iSize > 0 && ce.iModified >= songT)
                    { if (iUiThumbs) iUiThumbs->FileReady(*u, path); }
                else if (songOk && iFs.Modified(none, cacheT) == KErrNone && cacheT >= songT)
                    { if (iUiThumbs) iUiThumbs->FileFailed(*u); }
                else
                    {
                    TUiPerf perf("cover extract");
                    slow = ETrue;
                    if (CLocalScan::ExtractCover(iFs, *s->iPath, path))
                        { if (iUiThumbs) iUiThumbs->FileReady(*u, path); CardCover(*u); }
                    else
                        {
                        RFile nf;
                        if (nf.Replace(iFs, none, EFileWrite) == KErrNone) nf.Close();
                        if (iUiThumbs) iUiThumbs->FileFailed(*u);
                        }
                    }
                }
            }
        else if (iSvc->Thumbs().FilePath(*u, path)) { if (iUiThumbs) iUiThumbs->FileReady(*u, path); }
        else iSvc->Thumbs().Fetch(*u);
        delete u;
        if (slow)
            {
            if (iThumbQ.Count() && !iThumbCb->IsActive()) iThumbCb->CallBack();
            return;
            }
        }
    }

// ---- the home screen widget's card: the current song, its cover and whether it plays
void CRealModel::UpdateCard()
    {
    if (!iCard) return;
    const TQItem* c = iPlayer->Current();
    if (!c)
        {
        iCard->Update(KNullDesC, KNullDesC, EHsIdle, NULL, 0);
        return;
        }
    TPlayerState ps = iPlayer->State();
    THsCardState st = ps == EPlayPlaying ? EHsPlaying : ps == EPlayPaused ? EHsPaused :
                      ps == EPlayLoading ? EHsLoading : EHsIdle;
    CFbsBitmap* cover = NULL;
    TUint32 tint = 0;
    if (c->iThumb.Length() && iSvc->HasThumbs())
        {
        TFileName path;
        if (iSvc->Thumbs().FilePath(c->iThumb, path))
            cover = iSvc->Thumbs().Bitmap(c->iThumb, TSize(CHsCard::CoverSize(), CHsCard::CoverSize()));
        else if (c->iThumb.Left(4) == _L8("loc:")) FetchThumb(c->iThumb);   // the pump cuts it out
        else iSvc->Thumbs().Fetch(c->iThumb);
        if (iUiThumbs) iUiThumbs->Color(c->iThumb, tint);
        }
    iCard->Update(c->iTitle, c->iArtist, st, cover, tint);
    }

void CRealModel::CardCover(const TDesC8& aUrl)
    {
    if (!iCard) return;
    const TQItem* c = iPlayer ? iPlayer->Current() : NULL;
    if (c && c->iThumb == aUrl) UpdateCard();
    }

// ---- the graphics-chip screens
CLocalScan* CRealModel::LocalMusic() { return iSvc->HasLocal() ? &iSvc->Local() : NULL; }

CUiItem* CRealModel::LocalSongL(const TDesC8& aId)
    {
    TBuf<24> id;
    id.Copy(aId.Left(24));
    const CLocalSong* s = iSvc->HasLocal() ? iSvc->Local().FindId(id) : NULL;
    return s ? LocalItemL(*s) : NULL;
    }

TInt CRealModel::CoverSrc(const TDesC8& aId, TDes& aFile, TDes& aSong)
    {
    aSong.Zero();
    if (!iSvc->HasThumbs()) return KErrNotFound;
    TBool have = iSvc->Thumbs().FilePath(aId, aFile);       // fills the name even when it is missing
    if (aId.Left(4) != _L8("loc:"))
        {
        if (have) return KErrNone;
        iSvc->Thumbs().Fetch(aId);
        return KErrNotReady;
        }
    TBuf<24> id;
    id.Copy(aId.Left(24));
    const CLocalSong* s = iSvc->HasLocal() ? iSvc->Local().FindId(id) : NULL;
    if (!s || !s->iPath) return KErrNotFound;
    aSong.Copy(*s->iPath);
    return KErrNone;
    }

void CRealModel::ThumbReady(const TDesC8& aUrl)
    {
    if (iVideoMode) iVideoMode->ThumbReady(aUrl);   // a seek preview sheet
    CardCover(aUrl);
    TFileName path;
    if (iHost) iHost->HostCoverReady(aUrl);
    if (!iUiThumbs) return;
    if (iSvc->HasThumbs() && iSvc->Thumbs().FilePath(aUrl, path)) iUiThumbs->FileReady(aUrl, path);
    else iUiThumbs->FileFailed(aUrl);
    }

void CRealModel::ThumbFailed(const TDesC8& aUrl)
    {
    if (iUiThumbs) iUiThumbs->FileFailed(aUrl);
    }

void CRealModel::ThumbDropped(const TDesC8& aUrl)
    {
    if (iUiThumbs) iUiThumbs->FileDropped(aUrl);
    }

TInt CRealModel::NetPending()
    {
    return iSvc->Hub().Net().Pending();
    }

// While a song plays and nothing needs the network, close the Wi-Fi connection after 20 s: an idle
// but open connection keeps the Wi-Fi radio busy, and that makes Bluetooth music (earbuds) stutter.
void CRealModel::NetIdleTick()
    {
    static TInt idle = 0;
    TBool playing = iPlayer && iPlayer->State() == EPlayPlaying;
    if (!playing || NetPending() > 0)
        {
        idle = 0;
        return;
        }
    if (++idle == 20)
        iSvc->Hub().Net().DropIdleConn();
    }

// ------------------------------------------------------------------ export naming / tags
void CRealModel::FileName(const TDesC& aTitle, const TDesC& aArtist, const TDesC& /*aAlbum*/, TDes& aOut)
    {
    yt::Str n = yt::SongFilename(tc::ToUtf8(aTitle), tc::ToUtf8(aArtist), yt::Str());
    tc::ToUtf16(n, aOut);
    }

HBufC8* CRealModel::Id3HeaderL(const TDesC& aTitle, const TDesC& aArtist, const TDesC& aAlbum)
    {
    yt::Str h = yt::Id3v23Header(tc::ToUtf8(aTitle), tc::ToUtf8(aArtist), tc::ToUtf8(aAlbum));
    return tc::Ptr8(h).AllocL();
    }
