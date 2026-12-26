// viddl: see viddl.h
#include "viddl.h"
#include "textconv.h"
#include "log.h"

static const TInt KNextTag = 1;
static const TInt KSearchTag = 2;           // + 1: the second try
static const TInt KSpare = 5 * 1024 * 1024; // room to leave on the drive

// ------------------------------------------------------------------ which video
CAvLookup::CAvLookup(CNetHub& aHub, CYtSession& aSess, MAvLookupObserver& aObs)
    : iHub(aHub), iSess(aSess), iObs(aObs) {}

CAvLookup::~CAvLookup() { Cancel(); }

void CAvLookup::Cancel()
{
    if (iTag) { iHub.CancelTag(*this, iTag); iTag = 0; }
    iSess.Forget(*this);
    iBusy = EFalse;
}

void CAvLookup::Start(const TDesC8& aId, const TDesC& aTitle, const TDesC& aArtist, TBool aIsVideo)
{
    Cancel();
    iId = aId.Left(iId.MaxLength());
    iTitle.Copy(aTitle.Left(iTitle.MaxLength()));
    iArtist.Copy(aArtist.Left(iArtist.MaxLength()));
    iIsVideo = aIsVideo;
    iBusy = ETrue;
    iSess.Ensure(*this);
}

void CAvLookup::Done(TBool aOk, const yt::AvPair& aPair)
{
    iBusy = EFalse;
    iObs.AvFound(aOk, aPair);
}

void CAvLookup::SessionReady(TInt /*aErr*/)
{
    if (!iBusy) return;
    iTag = KNextTag;
    if (iHub.Send(*this, iTag, yt::NextAvRequest(iSess.S(), tc::Str8(iId)), KNetPrioUser) < 0)
        { iTag = 0; Done(EFalse, yt::AvPair()); }
}

// /next named no video (it never does when signed out): look for it by title and artist
// (twice: the same search leaves the official video out now and then)
void CAvLookup::Search(TBool aAgain)
{
    yt::Str t = tc::ToUtf8(iTitle), a = tc::ToUtf8(iArtist);
    yt::Str q = aAgain ? a + " " + t : t + " " + a;
    iTag = aAgain ? KSearchTag + 1 : KSearchTag;
    if (iHub.Send(*this, iTag, yt::SearchRequest(iSess.S(), q, "videos"), KNetPrioUser) < 0)
        { iTag = 0; Done(EFalse, yt::AvPair()); }
}

void CAvLookup::NetReply(TInt aTag, TInt aErr, TInt aHttp, const TDesC8& aBody)
{
    if (aTag != iTag) return;
    iTag = 0;
    if (!iBusy) return;
    TBool search = aTag >= KSearchTag;
    LogF("video look: %s %d http %d, %d bytes", search ? "search" : "next", aErr, aHttp, aBody.Length());
    yt::AvPair p;
    if (aErr != KErrNone || aHttp != 200) { Done(EFalse, p); return; }
    if (search) {
        yt::Vec<yt::Item> items;
        yt::Str cont;
        if (!yt::ParseSearch(tc::Str8(aBody), items, cont)) { Done(EFalse, p); return; }
        p.videoId = yt::PickVideo(items, tc::ToUtf8(iTitle), tc::ToUtf8(iArtist));
        LogF("video look: %d found, video %s", (TInt)items.size(), p.videoId.c_str());
        if (p.videoId.empty() && aTag == KSearchTag) { Search(ETrue); return; }
        Done(ETrue, p);
        return;
    }
    if (!yt::ParseAvPair(tc::Str8(aBody), tc::Str8(iId), p)) { Done(EFalse, yt::AvPair()); return; }
    if (p.videoId.empty() && !iIsVideo) { Search(EFalse); return; }
    if (p.videoId.empty()) { p.videoId = tc::Str8(iId); p.same = true; }     // the track is a video itself
    LogF("video look: video %d chars, same %d, %d segments", (TInt)p.videoId.size(), p.same ? 1 : 0, (TInt)p.segs.size());
    Done(ETrue, p);
}

// ------------------------------------------------------------------ downloads
CVideoDl* CVideoDl::NewL(CNetHub& aHub, CYtSession& aSess, RFs& aFs, const TDesC& aDataDir, MVideoDlObserver& aObs)
{
    CVideoDl* d = new (ELeave) CVideoDl(aHub, aSess, aFs, aObs);
    CleanupStack::PushL(d);
    d->ConstructL(aDataDir);
    CleanupStack::Pop(d);
    return d;
}

CVideoDl::CVideoDl(CNetHub& aHub, CYtSession& aSess, RFs& aFs, MVideoDlObserver& aObs)
    : iFs(aFs), iHub(aHub), iSess(aSess), iObs(aObs) { iAskObs.iDl = this; }

void CVideoDl::ConstructL(const TDesC& aDataDir)
{
    iLook = new (ELeave) CAvLookup(iHub, iSess, *this);
    iAsk = CVideoFetch::NewL(iHub, iSess, iFs, iAskObs);
    iFetch = CVideoFetch::NewL(iHub, iSess, iFs, *this);
    iFile = aDataDir;
    iFile.Append(_L("videos.txt"));
    TRAPD(e, TItemFile::LoadL(iFs, iFile, iList));
    if (e != KErrNone) { LogF("videos: list %d", e); iList.Reset(); }
    for (TInt i = 0; i < iList.Count(); i++) User::LeaveIfError(iSizes.Append(0));
    Rename();
}

CVideoDl::~CVideoDl()
{
    delete iLook;
    delete iAsk;
    delete iFetch;
    iList.Close();
    iSizes.Close();
}

void CVideoDl::Save()
{
    TRAPD(e, TItemFile::SaveL(iFs, iFile, iList));
    if (e != KErrNone) LogF("videos: save %d", e);
}

// ---- what there is
void CVideoDl::CancelProbe()
{
    iAsking = EFalse;
    iLook->Cancel();
    iAsk->Cancel();
}

TInt CVideoDl::Probe(const TQItem& aSong, const TDesC8& aVideoId)
{
    CancelProbe();
    if (aSong.iId.Length() == 0 || aSong.iId.Length() > iSongVid.MaxLength()) return KErrArgument;
    iSong = aSong;
    iSongVid = aVideoId.Left(iSongVid.MaxLength());
    iAsking = ETrue;
    if (iSongVid.Length())
        {
        TInt e = iAsk->Probe(iSongVid);
        if (e != KErrNone) iAsking = EFalse;
        return e;
        }
    TBuf8<16> id;
    id.Copy(aSong.iId);
    iLook->Start(id, aSong.iTitle, aSong.iArtist, aSong.iKind == EQVideo);
    return KErrNone;
}

void CVideoDl::AvFound(TBool aOk, const yt::AvPair& aPair)
{
    if (!iAsking) return;
    if (!aOk) { Asked(KErrNotReady, _L("Could not reach YouTube Music for the video")); return; }
    if (aPair.videoId.empty() || aPair.videoId.size() > (size_t)iSongVid.MaxLength())
        { Asked(KErrNotFound, _L("No video for this song")); return; }
    iSongVid.Copy(tc::Ptr8(aPair.videoId));
    TInt e = iAsk->Probe(iSongVid);
    if (e != KErrNone) Asked(e, _L("Could not get this video"));
}

void CVideoDl::Asked(TInt aErr, const TDesC& aMsg)
{
    if (!iAsking) return;
    iAsking = EFalse;
    iObs.VdProbed(aErr, aMsg);
}

// ---- the list
TInt CVideoDl::Find(const TDesC& aSongId) const
{
    for (TInt i = 0; i < iList.Count(); i++) if (iList[i].iId == aSongId) return i;
    return -1;
}

// "<video>_360|F:\YT\Song name.mp4"; before 0.4.29 "F:\YT\<video>_360p.mp4"
TPtrC CVideoDl::File(TInt aI) const
{
    const TFileName& p = iList[aI].iPath;
    return p.Mid(p.Locate('|') + 1);
}

TInt CVideoDl::Height(TInt aI) const
{
    const TFileName& p = iList[aI].iPath;
    TInt bar = p.Locate('|'), h = 0;
    TPtrC key(bar < 0 ? TPtrC(p) : p.Left(bar));
    TInt u = key.LocateReverse('_');
    if (u < 0) return 0;
    TLex l(key.Mid(u + 1));
    return l.Val(h) == KErrNone ? h : 0;
}

void CVideoDl::VideoId(TInt aI, TDes8& aOut) const
{
    aOut.Zero();
    const TFileName& p = iList[aI].iPath;
    TInt bar = p.Locate('|');
    TPtrC key(bar < 0 ? TPtrC(p) : p.Left(bar));
    TInt s = key.LocateReverse('\\') + 1, u = key.LocateReverse('_');
    if (u > s && u - s <= aOut.MaxLength()) aOut.Copy(key.Mid(s, u - s));
}

TBool CVideoDl::KeptVideo(const TDesC8& aVideoId, TInt& aHeight, TDes& aPath)
{
    for (TInt i = 0; i < iList.Count(); i++) {
        TBuf8<16> vid;
        VideoId(i, vid);
        if (vid != aVideoId || State(i) != ESaved) continue;
        aHeight = Height(i);
        aPath = File(i);
        return ETrue;
    }
    return EFalse;
}

// the list's entry for a video whose file has its title for a name; "(2)" when that is taken
void CVideoDl::NameFile(const TDesC& aTitle, const TDesC8& aVideoId, TInt aHeight, TDes& aOut) const
{
    _LIT(KBad, "\\/:*?\"<>|");
    TBuf<100> name;
    for (TInt i = 0; i < aTitle.Length() && name.Length() < name.MaxLength(); i++)
        name.Append(aTitle[i] < ' ' || KBad().Locate(aTitle[i]) >= 0 ? TChar(' ') : TChar(aTitle[i]));
    name.TrimAll();
    while (name.Length() && (name[name.Length() - 1] == '.' || name[name.Length() - 1] == ' ')) name.SetLength(name.Length() - 1);
    if (name.Length() == 0) name.Copy(aVideoId);
    TFileName dir;
    CVideoFetch::YtDir(iFs, dir);
    for (TInt n = 1; ; n++) {
        TFileName f(dir);
        f.Append(name);
        if (n > 1) f.AppendFormat(_L(" (%d)"), n);
        f.Append(_L(".mp4"));
        TEntry e;
        TBool taken = iFs.Entry(f, e) == KErrNone;
        for (TInt i = 0; !taken && i < iList.Count(); i++) taken = File(i).CompareF(f) == 0;
        if (taken) continue;
        aOut.Copy(aVideoId);
        aOut.AppendFormat(_L("_%d|"), aHeight);
        aOut.Append(f);
        return;
    }
}

// the ones saved before 0.4.29 get their names too
void CVideoDl::Rename()
{
    TBool any = EFalse;
    for (TInt i = 0; i < iList.Count(); i++) {
        if (iList[i].iPath.Locate('|') >= 0) continue;
        TBuf8<16> vid;
        VideoId(i, vid);
        if (vid.Length() == 0) continue;
        TFileName p;
        NameFile(iList[i].iTitle, vid, Height(i), p);
        TInt e = iFs.Rename(iList[i].iPath, p.Mid(p.Locate('|') + 1));
        LogF("videos: named %d", e);
        if (e != KErrNone && e != KErrNotFound && e != KErrPathNotFound) continue;      // in use: next time
        iList[i].iPath = p;
        any = ETrue;
    }
    if (any) Save();
}

CVideoDl::TState CVideoDl::State(TInt aI) const
{
    if (iNow.Length() && iList[aI].iId == iNow) return ELoading;
    TEntry e;
    if (iFs.Entry(File(aI), e) == KErrNone && e.iSize > 0) return ESaved;
    return iSizes[aI] < 0 ? EFailed : EWaiting;
}

TInt CVideoDl::Bytes(TInt aI) const
{
    TEntry e;
    if (iFs.Entry(File(aI), e) == KErrNone && e.iSize > 0) return e.iSize;
    return Max(0, iSizes[aI]);
}

TInt CVideoDl::Permille(TInt aI) const { return iList[aI].iId == iNow ? iFetch->Permille() : 0; }

TInt CVideoDl::SavedCount() const
{
    TInt n = 0;
    for (TInt i = 0; i < iList.Count(); i++) if (State(i) == ESaved) n++;
    return n;
}

TInt CVideoDl::NextSaved(TInt aFrom) const
{
    for (TInt i = aFrom + 1; i < iList.Count(); i++) if (State(i) == ESaved) return i;
    return -1;
}

TInt CVideoDl::Get(TInt aHeight)
{
    if (iSongVid.Length() == 0) return KErrNotReady;
    TInt old = Find(iSong.iId), h;
    TFileName path;
    if (KeptVideo(iSongVid, h, path) && h == aHeight) return KErrAlreadyExists;     // perhaps with another song
    if (old >= 0 && State(old) != EFailed) return KErrAlreadyExists;
    if (old >= 0) Remove(old);              // chosen again after it failed
    TInt bytes = SizeAt(aHeight);
    TQItem q = iSong;
    NameFile(iSong.iTitle, iSongVid, aHeight, path);
    q.iPath = path;
    // the pieces and the joined file are there together for a moment
    TInt drive;
    TVolumeInfo v;
    if (RFs::CharToDrive(path[path.Locate('|') + 1], drive) == KErrNone && iFs.Volume(v, drive) == KErrNone &&
        v.iFree < (TInt64)bytes * 2 + KSpare) return KErrDiskFull;
    TInt e = iSizes.Insert(bytes, 0);
    if (e != KErrNone) return e;
    e = iList.Insert(q, 0);
    if (e != KErrNone) { iSizes.Remove(0); return e; }
    Save();
    Pump();
    return KErrNone;
}

void CVideoDl::Remove(TInt aI)
{
    if (aI < 0 || aI >= iList.Count()) return;
    if (iList[aI].iId == iNow) { iFetch->Cancel(); iNow.Zero(); }
    TInt e = iFs.Delete(File(aI));
    if (e != KErrNone && e != KErrNotFound && e != KErrPathNotFound) LogF("videos: delete %d", e);
    iList.Remove(aI);
    iSizes.Remove(aI);
    Save();
    Pump();
}

TInt CVideoDl::Retry()
{
    TInt n = 0;
    for (TInt i = 0; i < iSizes.Count(); i++) if (iSizes[i] < 0) { iSizes[i] = 0; n++; }
    Pump();
    return n;
}

void CVideoDl::SetOffline(TBool aOn)
{
    iOffline = aOn;
    if (!aOn) { Pump(); return; }
    CancelProbe();
    iFetch->Cancel();           // starts again from the beginning when online
    iNow.Zero();
}

// the oldest one that waits
void CVideoDl::Pump()
{
    if (iOffline || iFetch->Busy()) return;
    for (TInt i = iList.Count() - 1; i >= 0; i--) {
        if (State(i) != EWaiting) continue;
        TBuf8<16> vid;
        VideoId(i, vid);
        iFetch->SaveAs(File(i));
        TInt e = iFetch->Start(vid, Height(i), ETrue);
        LogF("videos: start %dp, %d", Height(i), e);
        if (e == KErrNone) { iNow = iList[i].iId; return; }
        iSizes[i] = -1;
    }
}

void CVideoDl::FetchProgress(TInt /*aStage*/, TInt /*aPermille*/) { iObs.VdProgress(); }

void CVideoDl::FetchDone(TInt aErr, const TDesC& /*aPath*/, const TDesC& aMsg)
{
    TInt i = Find(iNow);
    iNow.Zero();
    if (i >= 0) {
        // the stream had another height than the list said
        if (aErr == KErrNone && iFetch->Height() > 0 && iFetch->Height() != Height(i)) {
            TBuf8<16> vid;
            VideoId(i, vid);
            TFileName f(File(i)), p;
            p.Copy(vid);
            p.AppendFormat(_L("_%d|"), iFetch->Height());
            p.Append(f.Left(p.MaxLength() - p.Length()));
            iList[i].iPath = p;
            Save();
        }
        if (aErr != KErrNone) iSizes[i] = -1;
        LogF("videos: done %d", aErr);
        TQItem q = iList[i];
        iObs.VdDone(q, aErr, aMsg);
    }
    Pump();
}
