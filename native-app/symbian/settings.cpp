#include "settings.h"
#include "textconv.h"
#include "log.h"
#include "uistyle.h"

_LIT(KSettingsFile, "settings.txt");
_LIT(KLikesFile, "likes.txt");
_LIT(KSearchFile, "searches.txt");
_LIT(KHistoryFile, "history.txt");
_LIT(KDownloadsFile, "downloads.txt");

static TInt ReadFile(RFs& aFs, const TDesC& aPath, RBuf8& aOut)
{
    RFile f;
    TInt e = f.Open(aFs, aPath, EFileRead | EFileShareAny);
    if (e != KErrNone) return e;
    TInt size = 0;
    f.Size(size);
    e = aOut.Create(size + 1);
    if (e == KErrNone) e = f.Read(aOut);
    f.Close();
    return e;
}

static TInt WriteFile(RFs& aFs, const TDesC& aPath, const TDesC8& aData)
{
    TFileName tmp(aPath);
    tmp.Append(_L(".new"));
    RFile f;
    TInt e = f.Replace(aFs, tmp, EFileWrite);
    if (e != KErrNone) return e;
    e = f.Write(aData);
    f.Close();
    if (e == KErrNone) {
        aFs.Delete(aPath);
        e = aFs.Rename(tmp, aPath);
    }
    return e;
}

static void AddLine(TDes8& aBuf, const char* aKey, const TDesC8& aVal)
{
    aBuf.Append(TPtrC8((const TUint8*)aKey));
    aBuf.Append('=');
    aBuf.Append(aVal);
    aBuf.Append(_L8("\n"));
}

CSettings* CSettings::NewL(RFs& aFs, const TDesC& aDir)
{
    CSettings* s = new (ELeave) CSettings(aFs);
    CleanupStack::PushL(s);
    s->iDir.Copy(aDir);
    if (s->iDir.Length() == 0 || s->iDir[s->iDir.Length() - 1] != '\\') s->iDir.Append('\\');
    aFs.MkDirAll(s->iDir);
    s->iFile.Copy(s->iDir);
    s->iFile.Append(KSettingsFile);
    s->iVolumeStep = 5; s->iRepeat = 0; s->iShuffle = EFalse; s->iAutoplay = ETrue;
    s->iRomanize = EFalse; s->iHighQuality = ETrue; s->iOmtpFix = EFalse; s->iOfflineMode = EFalse; s->iSleepMin = 0; s->iIap = 0; s->iSessionAt = 0;
    s->iStartOn = 0; s->iLastOffline = EFalse; s->iResumeMs = 0;
    s->iSortLiked = 0; s->iSortOther = 0; s->iSortSongs = 2 /* ESortTitle */; s->iRotation = -1; s->iUiScale = 0; s->iVolBar = 1; s->iVideoStart = 0; s->iHoldSkip = 1; s->iMultiPress = 1; s->iLevel = 1; s->iXfadeSecs = 0; s->iAlarmOn = 0; s->iAlarmMin = 420; s->iLyricsOffline = 1; s->iStatusBar = 1; s->iRegion = 0; s->iUiStyle = yt::StyleAsk;
    s->LoadL();
    if (s->iMusicDirs.Count() == 0) s->SetMusicDirsDefault();
    CleanupStack::Pop();
    return s;
}

TBool YtPickDataDir(RFs& aFs, TDes& aDir)
{
    const TUint16 drives[] = { 'E', 'F', 'C' };
    for (TInt i = 0; i < 3; i++) {
        TFileName d(KDataDirDefault);
        d[0] = drives[i];
        TInt e = aFs.MkDirAll(d);
        if (e != KErrNone && e != KErrAlreadyExists) continue;
        // a drive can exist and still refuse writes (locked or read-only card): prove it
        TFileName t(d);
        t.Append(_L("w.tmp"));
        RFile f;
        if (f.Replace(aFs, t, EFileWrite) != KErrNone) continue;
        f.Close();
        aFs.Delete(t);
        aDir.Copy(d);
        gYtSmallStorage = (i == 2);
        return gYtSmallStorage;
    }
    aDir.Copy(KDataDirDefault);   // nothing writable: later steps log their own errors
    return EFalse;
}

TInt YtUiStyle(RFs& aFs)
{
    TFileName dir;
    YtPickDataDir(aFs, dir);
    CSettings* s = NULL;
    TRAPD(e, s = CSettings::NewL(aFs, dir));
    TInt style = e == KErrNone ? s->iUiStyle : yt::StyleAsk;
    delete s;
    return style;
}

TInt YtSetUiStyle(RFs& aFs, TInt aStyle)
{
    TFileName dir;
    YtPickDataDir(aFs, dir);
    CSettings* s = NULL;
    TRAPD(e, s = CSettings::NewL(aFs, dir));
    if (e != KErrNone) return e;
    s->iUiStyle = aStyle;
    e = s->Save();
    delete s;
    return e;
}

CSettings::~CSettings() { iMusicDirs.ResetAndDestroy(); }

void CSettings::SetMusicDirsDefault()
{
    iMusicDirs.ResetAndDestroy();
    iMusicDirs.Append(_L("F:\\Music\\").Alloc());
    iMusicDirs.Append(_L("E:\\Music\\").Alloc());
    iMusicDirs.Append(_L("E:\\Sounds\\Digital\\").Alloc());
    iMusicDirs.Append(_L("C:\\Music\\").Alloc());
    iMusicDirs.Append(_L("C:\\Data\\Sounds\\Digital\\").Alloc());
}

void CSettings::AddMusicDirL(const TDesC& aDir)
{
    for (TInt i = 0; i < iMusicDirs.Count(); i++)
        if (iMusicDirs[i]->CompareF(aDir) == 0) return;
    HBufC* h = HBufC::NewLC(aDir.Length() + 1);
    h->Des().Copy(aDir);
    if (h->Length() && (*h)[h->Length() - 1] != '\\') h->Des().Append('\\');
    User::LeaveIfError(iMusicDirs.Append(h));
    CleanupStack::Pop();
}

void CSettings::RemoveMusicDir(TInt aI)
{
    if (aI < 0 || aI >= iMusicDirs.Count()) return;
    delete iMusicDirs[aI];
    iMusicDirs.Remove(aI);
}

static TBool KeyIs(const TDesC8& aK, const char* aName) { return aK == TPtrC8((const TUint8*)aName); }

void CSettings::LoadL()
{
    RBuf8 b;
    if (ReadFile(iFs, iFile, b) != KErrNone) return;
    CleanupClosePushL(b);
    iUiStyle = yt::UiStyleOf((const char*)b.Ptr(), b.Length());
    iMusicDirs.ResetAndDestroy();
    TInt pos = 0;
    while (pos < b.Length()) {
        TPtrC8 rest = b.Mid(pos);
        TInt nl = rest.Locate('\n');
        TPtrC8 line = nl < 0 ? rest : rest.Left(nl);
        pos += nl < 0 ? rest.Length() : nl + 1;
        while (line.Length() && (line[line.Length() - 1] == '\r' || line[line.Length() - 1] == ' '))
            line.Set(line.Left(line.Length() - 1));
        TInt eq = line.Locate('=');
        if (eq < 1) continue;
        TPtrC8 k = line.Left(eq), v = line.Mid(eq + 1);
        TInt n = 0;
        TLex8 lex(v);
        lex.Val(n);
        if (KeyIs(k, "volume")) iVolumeStep = Max(0, Min(10, n));
        else if (KeyIs(k, "repeat")) iRepeat = Max(0, Min(2, n));
        else if (KeyIs(k, "shuffle")) iShuffle = n != 0;
        else if (KeyIs(k, "autoplay")) iAutoplay = n != 0;
        else if (KeyIs(k, "romanize")) iRomanize = n != 0;
        else if (KeyIs(k, "hq")) iHighQuality = n != 0;
        else if (KeyIs(k, "omtp")) iOmtpFix = n != 0;
        else if (KeyIs(k, "offline_mode")) iOfflineMode = n != 0;
        else if (KeyIs(k, "sleep")) iSleepMin = Max(0, n);
        else if (KeyIs(k, "iap")) iIap = Max(0, n);
        else if (KeyIs(k, "session_at")) iSessionAt = n;
        else if (KeyIs(k, "start_on")) iStartOn = n == 1 ? 1 : 0;
        else if (KeyIs(k, "last_offline")) iLastOffline = n != 0;
        else if (KeyIs(k, "resume_ms")) iResumeMs = Max(0, n);
        else if (KeyIs(k, "sort_liked")) iSortLiked = Max(0, Min(6, n));
        else if (KeyIs(k, "sort_other")) iSortOther = Max(0, Min(6, n));
        else if (KeyIs(k, "sort_songs")) iSortSongs = Max(2, Min(6, n));
        else if (KeyIs(k, "rotation")) iRotation = Max(-1, Min(2, n));
        else if (KeyIs(k, "ui_scale")) iUiScale = Max(0, Min(2, n));
        else if (KeyIs(k, "status_bar")) iStatusBar = n != 0;
        else if (KeyIs(k, "video_start")) iVideoStart = n == 1 ? 1 : 0;
        else if (KeyIs(k, "hold_skip")) iHoldSkip = n == 0 ? 0 : 1;
        else if (KeyIs(k, "multi_press")) iMultiPress = n == 0 ? 0 : 1;
        else if (KeyIs(k, "level")) iLevel = n == 0 ? 0 : 1;
        else if (KeyIs(k, "xfade")) iXfadeSecs = n < 0 ? 0 : (n > 10 ? 10 : n);
        else if (KeyIs(k, "alarm_on")) iAlarmOn = n ? 1 : 0;
        else if (KeyIs(k, "alarm_min")) iAlarmMin = n < 0 ? 0 : (n > 1439 ? 1439 : n);
        else if (KeyIs(k, "lyrics_offline")) iLyricsOffline = n == 0 ? 0 : 1;
        else if (KeyIs(k, "vol_mode")) iVolBar = Max(0, Min(1, n));
        else if (KeyIs(k, "region")) iRegion = Max(0, Min(63, n));
        else if (KeyIs(k, "resume_id")) { iResumeId.Zero(); tc::ToUtf16(v.Left(24), iResumeId); }
        else if (KeyIs(k, "download_dir")) { iDownloadDir.Zero(); tc::ToUtf16(v, iDownloadDir); }
        else if (KeyIs(k, "eq")) iEq = v.Left(iEq.MaxLength());
        else if (KeyIs(k, "eq_profile")) { iEqProfile.Zero(); tc::ToUtf16(v.Left(120), iEqProfile); }
        else if (KeyIs(k, "lb_token")) iLbToken = tc::Str8(v);
        else if (KeyIs(k, "visitor")) iVisitor = tc::Str8(v);
        else if (KeyIs(k, "client_version")) iClientVersion = tc::Str8(v);
        else if (KeyIs(k, "music_dir")) {
            TFileName d;
            tc::ToUtf16(v, d);
            if (d.Length()) iMusicDirs.Append(d.Alloc());
        }
    }
    CleanupStack::PopAndDestroy(&b);
}

TInt CSettings::Save()
{
    TRAPD(e, SaveL());
    if (e != KErrNone) LogF("settings save failed %d", e);
    return e;
}

void CSettings::SaveL()
{
    RBuf8 out;
    out.CreateL(4096);
    CleanupClosePushL(out);
    TBuf8<32> num;
    #define PUTN(key, val) { num.Num((TInt)(val)); out.ReAllocL(out.Length() + 64 + num.Length()); AddLine(out, key, num); }
    out.ReAllocL(out.Length() + 16);
    PUTN("volume", iVolumeStep); PUTN("repeat", iRepeat); PUTN("shuffle", iShuffle ? 1 : 0);
    PUTN("autoplay", iAutoplay ? 1 : 0); PUTN("romanize", iRomanize ? 1 : 0); PUTN("hq", iHighQuality ? 1 : 0); PUTN("omtp", iOmtpFix ? 1 : 0); PUTN("offline_mode", iOfflineMode ? 1 : 0);
    PUTN("sleep", iSleepMin); PUTN("iap", iIap); PUTN("session_at", iSessionAt);
    PUTN("start_on", iStartOn); PUTN("last_offline", iLastOffline ? 1 : 0); PUTN("resume_ms", iResumeMs);
    PUTN("sort_liked", iSortLiked); PUTN("sort_other", iSortOther); PUTN("sort_songs", iSortSongs); PUTN("rotation", iRotation); PUTN("ui_scale", iUiScale); PUTN("vol_mode", iVolBar); PUTN("video_start", iVideoStart); PUTN("hold_skip", iHoldSkip); PUTN("multi_press", iMultiPress); PUTN("level", iLevel); PUTN("xfade", iXfadeSecs); PUTN("alarm_on", iAlarmOn); PUTN("alarm_min", iAlarmMin); PUTN("lyrics_offline", iLyricsOffline); PUTN("status_bar", iStatusBar); PUTN("region", iRegion);
    #undef PUTN
    if (yt::UiStyleName(iUiStyle)) {
        out.ReAllocL(out.Length() + 32);
        AddLine(out, "ui_style", TPtrC8((const TUint8*)yt::UiStyleName(iUiStyle)));
    }
    yt::Str u = tc::ToUtf8(iDownloadDir);
    yt::Str pn = tc::ToUtf8(iEqProfile);
    // room for every line up to the resume id (ReAllocL can also shrink the buffer, so one call)
    out.ReAllocL(out.Length() + u.size() + iLbToken.size() + iVisitor.size() + iClientVersion.size()
                 + iEq.Length() + pn.size() + 190);
    AddLine(out, "download_dir", tc::Ptr8(u));
    AddLine(out, "lb_token", tc::Ptr8(iLbToken));
    AddLine(out, "eq", iEq);
    AddLine(out, "eq_profile", tc::Ptr8(pn));
    AddLine(out, "visitor", tc::Ptr8(iVisitor));
    AddLine(out, "client_version", tc::Ptr8(iClientVersion));
    {
        TBuf8<24> rid;
        rid.Copy(iResumeId);
        out.ReAllocL(out.Length() + rid.Length() + 16);
        AddLine(out, "resume_id", rid);
    }
    for (TInt i = 0; i < iMusicDirs.Count(); i++) {
        yt::Str d = tc::ToUtf8(*iMusicDirs[i]);
        out.ReAllocL(out.Length() + d.size() + 16);
        AddLine(out, "music_dir", tc::Ptr8(d));
    }
    User::LeaveIfError(WriteFile(iFs, iFile, out));
    CleanupStack::PopAndDestroy(&out);
}

// ------------------------------------------------------------------ library
CLibrary* CLibrary::NewL(RFs& aFs, const TDesC& aDir)
{
    CLibrary* l = new (ELeave) CLibrary(aFs);
    CleanupStack::PushL(l);
    l->iDir.Copy(aDir);
    if (l->iDir.Length() == 0 || l->iDir[l->iDir.Length() - 1] != '\\') l->iDir.Append('\\');
    aFs.MkDirAll(l->iDir);
    l->LoadL();
    CleanupStack::Pop();
    return l;
}

CLibrary::~CLibrary() { iLikes.Close(); iSearches.ResetAndDestroy(); }

void CLibrary::LoadL()
{
    TFileName p(iDir);
    p.Append(KLikesFile);
    TRAPD(e, TItemFile::LoadL(iFs, p, iLikes));
    if (e != KErrNone) iLikes.Reset();
    p.Copy(iDir);
    p.Append(KSearchFile);
    RBuf8 b;
    if (ReadFile(iFs, p, b) != KErrNone) return;
    CleanupClosePushL(b);
    TInt pos = 0;
    while (pos < b.Length() && iSearches.Count() < 10) {
        TPtrC8 rest = b.Mid(pos);
        TInt nl = rest.Locate('\n');
        TPtrC8 line = nl < 0 ? rest : rest.Left(nl);
        pos += nl < 0 ? rest.Length() : nl + 1;
        while (line.Length() && line[line.Length() - 1] == '\r') line.Set(line.Left(line.Length() - 1));
        if (line.Length()) {
            HBufC* h = tc::ToUtf16L((const char*)line.Ptr(), line.Length());
            iSearches.Append(h);
        }
    }
    CleanupStack::PopAndDestroy(&b);
}

TBool CLibrary::IsLiked(const TDesC& aId) const
{
    for (TInt i = 0; i < iLikes.Count(); i++) if (iLikes[i].iId == aId) return ETrue;
    return EFalse;
}

void CLibrary::SaveLikes()
{
    TFileName p(iDir);
    p.Append(KLikesFile);
    TRAPD(e, TItemFile::SaveL(iFs, p, iLikes));
    if (e != KErrNone) LogF("likes save failed %d", e);
}

TBool CLibrary::AddLikeL(const TQItem& aItem)
{
    if (aItem.iId.Length() == 0 || IsLiked(aItem.iId)) return EFalse;
    User::LeaveIfError(iLikes.Insert(aItem, 0));
    SaveLikes();
    return ETrue;
}

TBool CLibrary::RemoveLike(const TDesC& aId)
{
    for (TInt i = 0; i < iLikes.Count(); i++)
        if (iLikes[i].iId == aId) { iLikes.Remove(i); SaveLikes(); return ETrue; }
    return EFalse;
}

TBool CLibrary::ToggleLikeL(const TQItem& aItem)
{
    if (RemoveLike(aItem.iId)) return EFalse;
    AddLikeL(aItem);
    return ETrue;
}

void CLibrary::SaveSearches()
{
    RBuf8 out;
    if (out.Create(2048) != KErrNone) return;
    for (TInt i = 0; i < iSearches.Count(); i++) {
        yt::Str u = tc::ToUtf8(*iSearches[i]);
        if (out.ReAlloc(out.Length() + u.size() + 2) != KErrNone) break;
        out.Append(tc::Ptr8(u));
        out.Append('\n');
    }
    TFileName p(iDir);
    p.Append(KSearchFile);
    WriteFile(iFs, p, out);
    out.Close();
}

void CLibrary::AddSearchL(const TDesC& aQuery)
{
    if (aQuery.Length() == 0) return;
    for (TInt i = 0; i < iSearches.Count(); i++)
        if (iSearches[i]->CompareF(aQuery) == 0) { delete iSearches[i]; iSearches.Remove(i); break; }
    HBufC* h = aQuery.AllocLC();
    User::LeaveIfError(iSearches.Insert(h, 0));
    CleanupStack::Pop();
    while (iSearches.Count() > 10) { delete iSearches[10]; iSearches.Remove(10); }
    SaveSearches();
}

void CLibrary::ClearSearches() { iSearches.ResetAndDestroy(); SaveSearches(); }

void CLibrary::LoadHistoryL(RQItemArray& aOut)
{
    TFileName p(iDir);
    p.Append(KHistoryFile);
    TItemFile::LoadL(iFs, p, aOut);
}

void CLibrary::LoadOfflineL(RQItemArray& aOut)
{
    TFileName p(iDir);
    p.Append(KDownloadsFile);
    TItemFile::LoadL(iFs, p, aOut);
}
