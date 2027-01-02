#include "localscan.h"
#include "vorbisdec.h"
#include "opusdec.h"
#include "textconv.h"
#include "id3.h"
#include "lang.h"
#include "flac_file.h"
#include "webp_cover.h"
#include "log.h"
#include "aprobe.h"
#include "level.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const TInt KId3Read = 65536 + 16;

static TBool IsListExt(const TDesC& aName)
{
    TInt dot = aName.LocateReverse('.');
    if (dot < 0) return EFalse;
    TPtrC e = aName.Mid(dot);
    return e.CompareF(_L(".m3u")) == 0 || e.CompareF(_L(".m3u8")) == 0;
}

static TBool IsMusicExt(const TDesC& aName)
{
    TInt dot = aName.LocateReverse('.');
    if (dot < 0) return EFalse;
    TPtrC e = aName.Mid(dot);
    return e.CompareF(_L(".mp3")) == 0 || e.CompareF(_L(".aac")) == 0 || e.CompareF(_L(".m4a")) == 0 ||
           e.CompareF(_L(".mp4")) == 0 || e.CompareF(_L(".wma")) == 0 || e.CompareF(_L(".amr")) == 0 ||
           e.CompareF(_L(".wav")) == 0 || e.CompareF(_L(".mid")) == 0 ||
           e.CompareF(_L(".flac")) == 0 || e.CompareF(_L(".ogg")) == 0 || e.CompareF(_L(".oga")) == 0 ||
           e.CompareF(_L(".opus")) == 0;
}

static TBool SkipDir(const TDesC& aName)
{
    if (aName.Length() == 0 || aName[0] == '.') return ETrue;
    return aName.CompareF(_L("private")) == 0 || aName.CompareF(_L("sys")) == 0 ||
           aName.CompareF(_L("system")) == 0 || aName.CompareF(_L("resource")) == 0 ||
           aName.CompareF(_L("data")) == 0 || aName.CompareF(_L("predefgallery")) == 0 ||
           aName.CompareF(_L("attachments")) == 0 || aName.CompareF(_L("cities")) == 0 ||
           aName.CompareF(_L("lifeblog")) == 0 || aName.CompareF(_L("symbigram")) == 0;
}

CLocalScan* CLocalScan::NewL(RFs& aFs, const TDesC& aIndexFile, MLocalScanObserver* aObs)
{
    CLocalScan* s = new (ELeave) CLocalScan(aFs, aObs);
    s->iIndexFile.Copy(aIndexFile);
    return s;
}

CLocalScan::~CLocalScan()
{
    delete iIdle;
    delete iRefresh;
    iSongs.ResetAndDestroy();
    iOld.ResetAndDestroy();
    iTodo.ResetAndDestroy();
    iSeen.ResetAndDestroy();
    iGone.ResetAndDestroy();
    iLists.ResetAndDestroy();
    iListsNew.ResetAndDestroy();
    iFixes.ResetAndDestroy();
}

void CLocalScan::ToItem(TInt aI, TQItem& aOut) const
{
    const CLocalSong& s = *iSongs[aI];
    aOut = TQItem();
    aOut.iId.Copy(s.iId);
    if (s.iTitle) aOut.iTitle.Copy(s.iTitle->Left(aOut.iTitle.MaxLength()));
    if (s.iArtist) aOut.iArtist.Copy(s.iArtist->Left(aOut.iArtist.MaxLength()));
    if (s.iAlbum) aOut.iAlbum.Copy(s.iAlbum->Left(aOut.iAlbum.MaxLength()));
    if (s.iPath) aOut.iPath.Copy(s.iPath->Left(aOut.iPath.MaxLength()));
    aOut.iThumb.Copy(s.iId);                               // "loc:xxxxxxxx": the cover is cut out of the file on demand
    aOut.iKind = EQSong;
}

const CLocalSong* CLocalScan::FindId(const TDesC& aId) const
{
    for (TInt i = 0; i < iSongs.Count(); i++) if (iSongs[i]->iId == aId) return iSongs[i];
    return NULL;
}

const CLocalSong* CLocalScan::FindPath(const TDesC& aPath) const
{
    for (TInt i = 0; i < iSongs.Count(); i++)
        if (iSongs[i]->iPath && iSongs[i]->iPath->CompareF(aPath) == 0) return iSongs[i];
    return NULL;
}

// the playlist files: one path per line, UTF-8, in <index file>.m3u.txt
void CLocalScan::SaveLists()
{
    TFileName p(iIndexFile);
    p.Append(_L(".m3u.txt"));
    RFile f;
    if (f.Replace(iFs, p, EFileWrite) != KErrNone) return;
    for (TInt i = 0; i < iLists.Count(); i++) {
        yt::Str s = tc::ToUtf8(*iLists[i]);
        s += "\n";
        f.Write(TPtrC8((const TUint8*)s.data(), (TInt)s.size()));
    }
    f.Close();
}

void CLocalScan::LoadLists()
{
    iLists.ResetAndDestroy();
    TFileName p(iIndexFile);
    p.Append(_L(".m3u.txt"));
    RFile f;
    if (f.Open(iFs, p, EFileRead | EFileShareAny) != KErrNone) return;
    TInt size = 0;
    f.Size(size);
    HBufC8* buf = size > 0 && size < 128 * 1024 ? HBufC8::New(size) : NULL;
    if (buf) {
        TPtr8 b = buf->Des();
        if (f.Read(b) == KErrNone) {
            TInt pos = 0;
            while (pos < b.Length()) {
                TPtrC8 rest = b.Mid(pos);
                TInt nl = rest.Locate('\n');
                TPtrC8 line = nl < 0 ? rest : rest.Left(nl);
                pos += nl < 0 ? rest.Length() : nl + 1;
                if (line.Length() == 0) continue;
                TFileName w;
                tc::ToUtf16(line, w);
                HBufC* h = w.Alloc();
                if (h && iLists.Append(h) != KErrNone) delete h;
            }
        }
        delete buf;
    }
    f.Close();
}

void CLocalScan::Put(HBufC*& aField, const TDesC& aText)
{
    HBufC* h = aText.Alloc();
    if (!h) return;
    delete aField;
    aField = h;
}

// tabs and line breaks would break the file's lines
static void CleanField(TDes& aText)
{
    for (TInt i = 0; i < aText.Length(); i++) if (aText[i] == '\t' || aText[i] == '\n' || aText[i] == '\r') aText[i] = ' ';
    aText.TrimAll();
}

TInt CLocalScan::SetInfo(const TDesC& aId, const TDesC& aTitle, const TDesC& aArtist, const TDesC& aAlbum)
{
    CLocalSong* s = NULL;
    for (TInt i = 0; i < iSongs.Count(); i++) if (iSongs[i]->iId == aId) { s = iSongs[i]; break; }
    if (!s || !s->iPath) return KErrNotFound;
    TBuf<128> t(aTitle.Left(128)), a(aArtist.Left(128)), al(aAlbum.Left(128));
    CleanField(t); CleanField(a); CleanField(al);
    CSongFix* f = NULL;
    for (TInt i = 0; i < iFixes.Count(); i++) if (iFixes[i]->iPath->CompareF(*s->iPath) == 0) { f = iFixes[i]; break; }
    if (!f) {
        f = new CSongFix;
        if (!f) return KErrNoMemory;
        f->iPath = s->iPath->Alloc();
        if (!f->iPath || iFixes.Append(f) != KErrNone) { delete f; return KErrNoMemory; }
    }
    Put(f->iTitle, t);
    Put(f->iArtist, a);
    Put(f->iAlbum, al);
    if (t.Length()) Put(s->iTitle, t);
    if (a.Length()) Put(s->iArtist, a);
    if (al.Length()) { Put(s->iAlbum, al); delete s->iAlbumFix; s->iAlbumFix = NULL; }
    iGen++;
    SaveFixes();
    SortSongs();
    SaveIndex();
    return KErrNone;
}

TBool CLocalScan::Edited(const TDesC& aId) const
{
    const CLocalSong* s = FindId(aId);
    if (!s || !s->iPath) return EFalse;
    for (TInt i = 0; i < iFixes.Count(); i++) if (iFixes[i]->iPath->CompareF(*s->iPath) == 0) return ETrue;
    return EFalse;
}

void CLocalScan::ApplyFixes()
{
    for (TInt i = 0; i < iFixes.Count(); i++) {
        const CSongFix& f = *iFixes[i];
        for (TInt k = 0; k < iSongs.Count(); k++) {
            CLocalSong* s = iSongs[k];
            if (!s->iPath || s->iPath->CompareF(*f.iPath) != 0) continue;
            if (f.iTitle && f.iTitle->Length()) Put(s->iTitle, *f.iTitle);
            if (f.iArtist && f.iArtist->Length()) Put(s->iArtist, *f.iArtist);
            if (f.iAlbum && f.iAlbum->Length()) { Put(s->iAlbum, *f.iAlbum); delete s->iAlbumFix; s->iAlbumFix = NULL; }
            break;
        }
    }
}

// path \t title \t artist \t album, UTF-8, one song a line
void CLocalScan::SaveFixes()
{
    TFileName p(iIndexFile);
    p.Append(_L(".edit.txt"));
    RFile f;
    if (f.Replace(iFs, p, EFileWrite) != KErrNone) return;
    for (TInt i = 0; i < iFixes.Count(); i++) {
        const CSongFix& x = *iFixes[i];
        yt::Str l = tc::ToUtf8(*x.iPath);
        l += '\t'; if (x.iTitle) l += tc::ToUtf8(*x.iTitle);
        l += '\t'; if (x.iArtist) l += tc::ToUtf8(*x.iArtist);
        l += '\t'; if (x.iAlbum) l += tc::ToUtf8(*x.iAlbum);
        l += '\n';
        f.Write(TPtrC8((const TUint8*)l.data(), (TInt)l.size()));
    }
    f.Close();
}

void CLocalScan::LoadFixes()
{
    iFixes.ResetAndDestroy();
    TFileName p(iIndexFile);
    p.Append(_L(".edit.txt"));
    RFile f;
    if (f.Open(iFs, p, EFileRead | EFileShareAny) != KErrNone) return;
    TInt size = 0;
    f.Size(size);
    HBufC8* buf = size > 0 && size < 256 * 1024 ? HBufC8::New(size) : NULL;
    if (buf) {
        TPtr8 b = buf->Des();
        if (f.Read(b) == KErrNone) {
            TInt pos = 0;
            while (pos < b.Length()) {
                TPtrC8 rest = b.Mid(pos);
                TInt nl = rest.Locate('\n');
                TPtrC8 line = nl < 0 ? rest : rest.Left(nl);
                pos += nl < 0 ? rest.Length() : nl + 1;
                TPtrC8 fld[4];
                TInt n = 0;
                TPtrC8 r = line;
                while (n < 4) {
                    TInt t = r.Locate('\t');
                    if (t < 0) { fld[n++].Set(r); break; }
                    fld[n++].Set(r.Left(t));
                    r.Set(r.Mid(t + 1));
                }
                if (n < 4 || fld[0].Length() == 0) continue;
                CSongFix* x = new CSongFix;
                if (!x) break;
                TFileName w;
                TBuf<128> v;
                tc::ToUtf16(fld[0], w); x->iPath = w.Alloc();
                tc::ToUtf16(fld[1], v); x->iTitle = v.Alloc();
                tc::ToUtf16(fld[2], v); x->iArtist = v.Alloc();
                tc::ToUtf16(fld[3], v); x->iAlbum = v.Alloc();
                if (!x->iPath || !x->iTitle || !x->iArtist || !x->iAlbum || iFixes.Append(x) != KErrNone) delete x;
            }
        }
        delete buf;
    }
    f.Close();
}

TInt CLocalScan::RemoveId(const TDesC& aId)
{
    if (Scanning() || iRefresh) return KErrInUse;
    for (TInt i = 0; i < iSongs.Count(); i++)
        if (iSongs[i]->iId == aId) {
            TInt err = iGone.Append(iSongs[i]);
            if (err != KErrNone) return err;
            iSongs.Remove(i);
            iGen++;
            SaveIndex();
            return KErrNone;
        }
    return KErrNotFound;
}

// ------------------------------------------------------------------ index file
// one line per song: path \t size \t mtime \t title \t artist \t album \t rate \t bits \t channels \t language (UTF-8)
void CLocalScan::SaveIndex()
{
    RFile f;
    if (f.Replace(iFs, iIndexFile, EFileWrite) != KErrNone) return;
    yt::Str buf;
    for (TInt i = 0; i < iSongs.Count(); i++) {
        const CLocalSong& s = *iSongs[i];
        buf += tc::ToUtf8(*s.iPath); buf += '\t';
        char n[64];
        sprintf(n, "%d\t%d\t", s.iSize, s.iMtime);
        buf += n;
        buf += tc::ToUtf8(*s.iTitle); buf += '\t';
        buf += tc::ToUtf8(*s.iArtist); buf += '\t';
        buf += tc::ToUtf8(*s.iAlbum); buf += '\t';
        sprintf(n, "%d\t%d\t%d\t", s.iRate, s.iBits, s.iChannels);
        buf += n;
        buf += tc::ToUtf8(s.iLang); buf += '\t';
        sprintf(n, "%d\t%d\n", s.iKbps, s.iCodec);
        buf += n;
        if (buf.size() > 8192 || i == iSongs.Count() - 1) {
            if (f.Write(tc::Ptr8(buf)) != KErrNone) break;
            buf.clear();
        }
    }
    f.Close();
}

static void SplitTabs(const yt::Str& aLine, yt::Vec<yt::Str>& aOut)
{
    size_t a = 0;
    for (;;) {
        size_t t = aLine.find('\t', a);
        if (t == yt::Str::npos) { aOut.push_back(aLine.substr(a)); break; }
        aOut.push_back(aLine.substr(a, t - a));
        a = t + 1;
    }
}

static HBufC* U16(const yt::Str& s) { HBufC* h = NULL; TRAP_IGNORE(h = tc::ToUtf16L(s)); return h; }   // NULL on OOM: callers check

TInt CLocalScan::LoadIndex()
{
    LoadLists();
    LoadFixes();
    RFile f;
    TInt e = f.Open(iFs, iIndexFile, EFileRead | EFileShareAny);
    if (e != KErrNone) return KErrNotFound;
    TInt size = 0;
    f.Size(size);
    HBufC8* h = size > 0 ? HBufC8::New(size) : NULL;
    if (!h) { f.Close(); return KErrNotFound; }
    TPtr8 p = h->Des();
    f.Read(p);
    f.Close();
    iSongs.ResetAndDestroy();
    iGen++;
    TInt pos = 0;
    TBool oldIndex = EFalse;
    while (pos < p.Length()) {
        TPtrC8 rest = p.Mid(pos);
        TInt nl = rest.Locate('\n');
        TPtrC8 line = nl < 0 ? rest : rest.Left(nl);
        pos += nl < 0 ? rest.Length() : nl + 1;
        yt::Vec<yt::Str> f6;
        SplitTabs(tc::Str8(line), f6);
        if (f6.size() < 6) continue;
        if (f6.size() < 10) { oldIndex = ETrue; continue; }  // older cache: rescan to read audio specs and the language
        CLocalSong* s = new CLocalSong;
        if (!s) break;
        s->iPath = U16(f6[0]); s->iTitle = U16(f6[3]); s->iArtist = U16(f6[4]); s->iAlbum = U16(f6[5]);
        s->iSize = atoi(f6[1].c_str()); s->iMtime = atoi(f6[2].c_str());
        s->iRate = atoi(f6[6].c_str()); s->iBits = atoi(f6[7].c_str()); s->iChannels = atoi(f6[8].c_str());
        tc::ToUtf16(f6[9], s->iLang);
        if (s->iLang.Length() == 0) s->iLang.Copy(_L("Other"));
        if (f6.size() >= 12) { s->iKbps = atoi(f6[10].c_str()); s->iCodec = atoi(f6[11].c_str()); }
        else {
            // 0.2.39 and older: no bitrate yet. FLAC needs none (its specs are there already);
            // the rest is read again by the rescan this asks for
            TBool flac = s->iPath && s->iPath->Length() > 5 && s->iPath->Right(5).CompareF(_L(".flac")) == 0;
            s->iKbps = flac ? 0 : -1;
            s->iCodec = flac ? yt::CodecFlac : 0;
            if (!flac) iNeedRefresh = ETrue;
        }
        yt::Str id = yt::MakeId(f6[0]);
        tc::ToUtf16(id, s->iId);
        if (!s->iPath || !s->iTitle || !s->iArtist || !s->iAlbum || iSongs.Append(s) != KErrNone) delete s;
    }
    delete h;
    if (oldIndex) { iSongs.ResetAndDestroy(); iGen++; return KErrNotFound; }
    ApplyFixes();
    return KErrNone;
}

// ------------------------------------------------------------------ scan
CLocalSong* CLocalScan::FindOld(const TDesC& aPath)
{
    for (TInt i = 0; i < iOld.Count(); i++) if (iOld[i]->iPath->Compare(aPath) == 0) return iOld[i];
    return NULL;
}

void CLocalScan::StartRefreshL()
{
    if (iRefresh || iIdle) return;
    iRefreshAt = 0;
    iRefresh = CIdle::NewL(CActive::EPriorityIdle);
    iRefresh->Start(TCallBack(RefreshCb, this));
}

TInt CLocalScan::RefreshCb(TAny* aPtr) { return ((CLocalScan*)aPtr)->RefreshStep(); }

TInt CLocalScan::RefreshStep()
{
    for (TInt k = 0; k < 4 && iRefreshAt < iSongs.Count(); iRefreshAt++) {
        CLocalSong* s = iSongs[iRefreshAt];
        if (s->iKbps >= 0 || !s->iPath) continue;
        yt::FlacInfo fi;
        fi.sampleRate = (unsigned int)Max(0, s->iRate);
        fi.bitsPerSample = (unsigned int)Max(0, s->iBits);
        fi.channels = (unsigned int)Max(0, s->iChannels);
        ProbeSpecs(*s->iPath, s->iSize, fi, s);
        k++;
    }
    if (iRefreshAt < iSongs.Count()) return 1;
    delete iRefresh;
    iRefresh = NULL;
    iNeedRefresh = EFalse;
    iGen++;
    SaveIndex();
    LogF("localscan: bitrates read for %d songs", iSongs.Count());
    if (iObs) iObs->LocalScanDone(KErrNone);
    return 0;
}

void CLocalScan::StartL(const RPointerArray<HBufC>& aDirs)
{
    Cancel();
    // the previous list is the cache for this scan
    iOld.ResetAndDestroy();
    iGen++;
    for (TInt i = 0; i < iSongs.Count(); i++) iOld.Append(iSongs[i]);
    iSongs.Reset();
    iTodo.ResetAndDestroy();
    iSeen.ResetAndDestroy();
    iListsNew.ResetAndDestroy();
    for (TInt i = 0; i < aDirs.Count(); i++) {
        HBufC* d = aDirs[i]->AllocLC();
        TPtr dp = d->Des();
        if (dp.Length() && dp[dp.Length() - 1] != '\\') {
            d = d->ReAllocL(d->Length() + 1);
            CleanupStack::Pop();
            CleanupStack::PushL(d);
            d->Des().Append('\\');
        }
        User::LeaveIfError(iTodo.Append(d));
        CleanupStack::Pop();
    }
    iIdle = CIdle::NewL(CActive::EPriorityIdle);
    iIdle->Start(TCallBack(IdleCb, this));
}

void CLocalScan::Cancel()
{
    delete iIdle; iIdle = NULL;
    delete iRefresh; iRefresh = NULL;
    iTodo.ResetAndDestroy();
    // an interrupted scan leaves the partial list; the old entries are kept in it only if rescanned
    iOld.ResetAndDestroy();
    iGen++;
}

TInt CLocalScan::IdleCb(TAny* aPtr) { return ((CLocalScan*)aPtr)->Step(); }

TInt CLocalScan::Step()
{
    if (iTodo.Count() == 0 || iSongs.Count() >= KMaxFiles) { Finish(KErrNone); return 0; }
    HBufC* d = iTodo[0];
    iTodo.Remove(0);
    TBool seen = EFalse;
    for (TInt i = 0; i < iSeen.Count(); i++) if (iSeen[i]->CompareF(*d) == 0) seen = ETrue;
    if (!seen) {
        iSeen.Append(d);          // owned by iSeen from here
        ScanDir(*d);
        if (iObs) iObs->LocalScanProgress(iSongs.Count());
    } else delete d;
    return 1;     // call again
}

void CLocalScan::ScanDir(const TDesC& aDir)
{
    CDir* files = NULL;
    CDir* dirs = NULL;
    if (iFs.GetDir(aDir, KEntryAttNormal, ESortByName, files, dirs) != KErrNone) { delete files; delete dirs; return; }
    if (dirs) {
        for (TInt i = 0; i < dirs->Count(); i++) {
            const TEntry& e = (*dirs)[i];
            if (SkipDir(e.iName)) continue;
            HBufC* p = HBufC::New(aDir.Length() + e.iName.Length() + 1);
            if (!p) break;
            p->Des().Copy(aDir);
            p->Des().Append(e.iName);
            p->Des().Append('\\');
            if (iTodo.Append(p) != KErrNone) delete p;
        }
    }
    if (files) {
        for (TInt i = 0; i < files->Count() && iSongs.Count() < KMaxFiles; i++) {
            const TEntry& e = (*files)[i];
            if (e.iName.Length() && e.iName[0] != '.' && IsMusicExt(e.iName)) AddFile(aDir, e);
            else if (e.iName.Length() && e.iName[0] != '.' && IsListExt(e.iName) && iListsNew.Count() < 200) {
                HBufC* p = HBufC::New(aDir.Length() + e.iName.Length());
                if (p) {
                    p->Des().Copy(aDir);
                    p->Des().Append(e.iName);
                    if (iListsNew.Append(p) != KErrNone) delete p;
                }
            }
        }
    }
    delete files;
    delete dirs;
}

TInt CLocalScan::FileGainCb(RFs& aFs, const TDesC& aPath)
{
    yt::Tags tg;
    yt::FlacInfo fi;
    if (aPath.Length() > 5 && aPath.Right(5).CompareF(_L(".flac")) == 0) {
        RFlacInput in;
        if (in.Open(aFs, aPath) == KErrNone) { yt::FlacReadTags(&in, tg, NULL, &fi); in.Close(); }
    } else if (aPath.Length() > 4 && (aPath.Right(4).CompareF(_L(".ogg")) == 0 || aPath.Right(4).CompareF(_L(".oga")) == 0 ||
                                      aPath.Right(5).CompareF(_L(".opus")) == 0)) {
        RFlacInput in;
        if (in.Open(aFs, aPath) == KErrNone) {
            if (yt::OggIsOpus(&in)) yt::OpusReadTags(&in, tg, &fi);
            else yt::OggReadTags(&in, tg, &fi);
            in.Close();
        }
    } else if (aPath.Length() > 4 && aPath.Right(4).CompareF(_L(".mp3")) == 0) {
        RFile f;
        if (f.Open(aFs, aPath, EFileRead | EFileShareAny) == KErrNone) {
            HBufC8* b = HBufC8::New(KId3Read);
            if (b) {
                TPtr8 bp = b->Des();
                if (f.Read(bp) == KErrNone && bp.Length() >= 10 && bp[0] == 'I' && bp[1] == 'D' && bp[2] == '3')
                    yt::ReadTagsV2(bp.Ptr(), (size_t)bp.Length(), tg);
                delete b;
            }
            f.Close();
        }
    }
    return tg.hasGain ? tg.gainCb : (TInt)yt::kLevelNone;
}

void CLocalScan::AddFile(const TDesC& aDir, const TEntry& aEntry)
{
    TFileName path(aDir);
    path.Append(aEntry.iName);
    TTime epoch(TDateTime(2000, EJanuary, 0, 0, 0, 0, 0));
    TTimeIntervalSeconds secs;
    aEntry.iModified.SecondsFrom(epoch, secs);
    CLocalSong* old = FindOld(path);
    CLocalSong* s = NULL;
    if (old && old->iSize == aEntry.iSize && old->iMtime == secs.Int() && old->iKbps >= 0) {
        s = old;
        for (TInt i = 0; i < iOld.Count(); i++) if (iOld[i] == old) { iOld.Remove(i); break; }
        if (iSongs.Append(s) != KErrNone) delete s;
        return;
    }
    s = new CLocalSong;
    if (!s) return;
    yt::Str path8 = tc::ToUtf8(path);
    yt::Tags tg;
    yt::FlacInfo fi;
    if (path.Length() > 5 && path.Right(5).CompareF(_L(".flac")) == 0) {
        RFlacInput in;
        if (in.Open(iFs, path) == KErrNone) {
            yt::FlacReadTags(&in, tg, NULL, &fi);
            in.Close();
        }
    } else if (path.Length() > 4 && (path.Right(4).CompareF(_L(".ogg")) == 0 || path.Right(4).CompareF(_L(".oga")) == 0 ||
                                     path.Right(5).CompareF(_L(".opus")) == 0)) {
        RFlacInput in;
        if (in.Open(iFs, path) == KErrNone) {
            if (yt::OggIsOpus(&in)) yt::OpusReadTags(&in, tg, &fi);
            else yt::OggReadTags(&in, tg, &fi);
            in.Close();
        }
    } else if (path.Length() > 4 && path.Right(4).CompareF(_L(".mp3")) == 0) {
        RFile f;
        if (f.Open(iFs, path, EFileRead | EFileShareAny) == KErrNone) {
            HBufC8* b = HBufC8::New(KId3Read);
            if (b) {
                TPtr8 bp = b->Des();
                if (f.Read(bp) == KErrNone && bp.Length() >= 10 && bp[0] == 'I' && bp[1] == 'D' && bp[2] == '3')
                    yt::ReadTagsV2(bp.Ptr(), (size_t)bp.Length(), tg);
                if (tg.title.empty() && tg.artist.empty() && aEntry.iSize > 128) {
                    TInt pos = aEntry.iSize - 128;
                    TBuf8<128> t;
                    if (f.Seek(ESeekStart, pos) == KErrNone && f.Read(t) == KErrNone && t.Length() == 128)
                        yt::ReadTagsV1(t.Ptr(), tg);
                }
                delete b;
            }
            f.Close();
        }
    }
    ProbeSpecs(path, aEntry.iSize, fi, s);
    yt::Str na, nt;
    yt::NameParts(tc::ToUtf8(aEntry.iName), na, nt);
    yt::Str title = tg.title.empty() ? nt : tg.title;
    yt::Str artist = tg.artist.empty() ? na : tg.artist;
    if (artist.empty()) {
        // parent folder name as the artist, except generic ones
        TPtrC d = aDir.Left(aDir.Length() - 1);
        TInt sl = d.LocateReverse('\\');
        TPtrC parent = sl >= 0 ? d.Mid(sl + 1) : d;
        if (parent.Length() > 2 && parent.CompareF(_L("Music")) != 0 && parent.CompareF(_L("Sounds")) != 0 &&
            parent.CompareF(_L("Digital")) != 0 && parent.CompareF(_L("Songs")) != 0)
            artist = tc::ToUtf8(parent);
    }
    if (artist.empty()) artist = "Unknown artist";
    s->iPath = path.Alloc();
    s->iTitle = U16(title); s->iArtist = U16(artist); s->iAlbum = U16(tg.album);
    s->iSize = aEntry.iSize; s->iMtime = secs.Int();
    if (s->iCodec == yt::CodecFlac || s->iCodec == yt::CodecVorbis || s->iCodec == yt::CodecOpus || s->iRate == 0) {
        s->iRate = (TInt)fi.sampleRate; s->iBits = (TInt)fi.bitsPerSample; s->iChannels = (TInt)fi.channels;
    }
    tc::ToUtf16(yt::GuessLanguage(tg.lang, tg.genre, tg.album, artist, path8, title), s->iLang);
    tc::ToUtf16(yt::MakeId(path8), s->iId);
    if (!s->iPath || !s->iTitle || !s->iArtist || !s->iAlbum || iSongs.Append(s) != KErrNone) delete s;
}

// The quality label's specs (core/aprobe): codec, bitrate, and for the formats the tag reader
// above does not cover, the sample rate, bits and channels. A few small reads per file, at scan
// time only (the index keeps them).
void CLocalScan::ProbeSpecs(const TDesC& aPath, TInt aSize, const yt::FlacInfo& aFi, CLocalSong* aS)
{
    aS->iKbps = 0;
    aS->iCodec = 0;
    TInt dot = aPath.LocateReverse('.');
    if (dot < 0) return;
    TPtrC e = aPath.Mid(dot);
    if (e.CompareF(_L(".flac")) == 0) { aS->iCodec = yt::CodecFlac; return; }
    TBool mp3 = e.CompareF(_L(".mp3")) == 0, aac = e.CompareF(_L(".aac")) == 0;
    TBool m4a = e.CompareF(_L(".m4a")) == 0 || e.CompareF(_L(".mp4")) == 0;
    TBool ogg = e.CompareF(_L(".ogg")) == 0 || e.CompareF(_L(".oga")) == 0 || e.CompareF(_L(".opus")) == 0;
    TBool wav = e.CompareF(_L(".wav")) == 0;
    if (!mp3 && !aac && !m4a && !ogg && !wav) return;
    RFlacInput in;
    if (in.Open(iFs, aPath) != KErrNone) return;
    unsigned long long size = (unsigned long long)Max(0, aSize);
    yt::AudioSpec sp;
    if (mp3 || aac) {
        unsigned char head[10];
        unsigned long start = 0;
        if (in.Read(head, 10) == 10) start = yt::Id3v2Size(head, 10);
        if (mp3 ? yt::ProbeMp3(&in, start, size, sp) : yt::ProbeAdts(&in, start, size, sp)) {
            aS->iCodec = sp.codec; aS->iKbps = sp.kbps; aS->iRate = sp.rate; aS->iChannels = sp.channels;
        }
    } else if (m4a) {
        if (yt::ProbeMp4(&in, size, sp)) {
            aS->iCodec = sp.codec ? sp.codec : yt::CodecAac;
            aS->iKbps = sp.kbps; aS->iRate = sp.rate; aS->iChannels = sp.channels;
            if (sp.codec == yt::CodecAlac) aS->iBits = sp.bits;
        }
    } else if (wav) {
        if (yt::ProbeWav(&in, sp)) {
            aS->iCodec = yt::CodecWav; aS->iKbps = sp.kbps; aS->iRate = sp.rate; aS->iBits = sp.bits;
            aS->iChannels = sp.channels;
        }
    } else if (aFi.sampleRate > 0) {
        // Ogg: the tag reader above found Vorbis (its rate) or Opus (48 kHz)
        TBool opus = ProbeIsOpus(in);
        aS->iCodec = opus ? yt::CodecOpus : yt::CodecVorbis;
        TInt nominal = 0;
        if (!opus) {
            unsigned char head[256];
            in.Seek(0);
            size_t n = in.Read(head, sizeof(head));
            for (size_t i = 0; i + 7 <= n; i++)
                if (head[i] == 1 && memcmp(head + i + 1, "vorbis", 6) == 0) { nominal = yt::VorbisNominalKbps(head + i, n - i); break; }
        }
        aS->iKbps = nominal > 0 ? nominal : yt::OggAvgKbps(&in, size, opus ? 48000 : (TInt)aFi.sampleRate, opus ? 312 : 0);
    }
    in.Close();
    if (aS->iKbps < 0) aS->iKbps = 0;
}

TBool CLocalScan::ProbeIsOpus(RFlacInput& aIn)
{
    aIn.Seek(0);
    return yt::OggIsOpus(&aIn);
}

static TInt SongCmp(const CLocalSong& a, const CLocalSong& b)
{
    TInt r = a.iTitle->CompareC(*b.iTitle);
    return r ? r : a.iArtist->CompareC(*b.iArtist);
}

void CLocalScan::SortSongs()
{
    iSongs.Sort(TLinearOrder<CLocalSong>(SongCmp));
}

void CLocalScan::Finish(TInt aErr)
{
    if (aErr == KErrNone) iNeedRefresh = EFalse;
    delete iIdle; iIdle = NULL;
    iTodo.ResetAndDestroy();
    iSeen.ResetAndDestroy();
    iOld.ResetAndDestroy();
    iGen++;
    ApplyFixes();
    SortSongs();
    SaveIndex();
    if (aErr == KErrNone) {
        iLists.ResetAndDestroy();
        for (TInt i = 0; i < iListsNew.Count(); i++) if (iLists.Append(iListsNew[i]) != KErrNone) delete iListsNew[i];
        iListsNew.Reset();
        SaveLists();
    }
    LogF("local scan: %d songs, %d playlists", iSongs.Count(), iLists.Count());
    if (iObs) iObs->LocalScanDone(aErr);
}

// ------------------------------------------------------------------ folder helpers
void CLocalScan::ListDrives(RFs& aFs, RPointerArray<HBufC>& aOut)
{
    TDriveList dl;
    if (aFs.DriveList(dl) != KErrNone) return;
    for (TInt d = 0; d < KMaxDrives; d++) {
        if (!dl[d]) continue;
        TChar c;
        aFs.DriveToChar(d, c);
        TUint ch = (TUint)c;
        if (ch != 'C' && ch != 'E' && ch != 'F' && ch != 'D') continue;
        TVolumeInfo vi;
        if (aFs.Volume(vi, d) != KErrNone) continue;
        TBuf<4> n;
        n.Append(TChar(ch));
        n.Append(_L(":\\"));
        HBufC* h = n.Alloc();
        if (h && aOut.Append(h) != KErrNone) delete h;
    }
}

void CLocalScan::ListFolders(RFs& aFs, const TDesC& aPath, RPointerArray<HBufC>& aNames)
{
    CDir* files = NULL;
    CDir* dirs = NULL;
    if (aFs.GetDir(aPath, KEntryAttNormal, ESortByName, files, dirs) == KErrNone && dirs) {
        for (TInt i = 0; i < dirs->Count(); i++) {
            const TEntry& e = (*dirs)[i];
            if (e.iName.Length() && e.iName[0] != '.') {
                HBufC* h = e.iName.Alloc();
                if (h && aNames.Append(h) != KErrNone) delete h;
            }
        }
    }
    delete files;
    delete dirs;
}

TBool CLocalScan::ParentOf(const TDesC& aPath, TDes& aParent)
{
    TPtrC p(aPath);
    if (p.Length() && p[p.Length() - 1] == '\\') p.Set(p.Left(p.Length() - 1));
    TInt sl = p.LocateReverse('\\');
    if (sl < 0) return EFalse;
    aParent.Copy(p.Left(sl + 1));
    return ETrue;
}

// ---- embedded cover art
static TUint32 SyncSafe(const TUint8* p) { return ((TUint32)(p[0] & 0x7F) << 21) | ((TUint32)(p[1] & 0x7F) << 14) | ((TUint32)(p[2] & 0x7F) << 7) | (p[3] & 0x7F); }

TBool CLocalScan::ExtractCover(RFs& aFs, const TDesC& aSong, const TDesC& aOut)
{
    if (aSong.Length() > 5 && aSong.Right(5).CompareF(_L(".flac")) == 0) {
        RFlacInput in;
        if (in.Open(aFs, aSong) == KErrNone) {
            yt::Tags tg;
            yt::Vec<unsigned char> pic;
            yt::FlacReadTags(&in, tg, &pic);
            in.Close();
            if (pic.size() >= 8) {
                const unsigned char* p = &pic[0];
                TBool jpg = p[0] == 0xFF && p[1] == 0xD8, png = p[0] == 0x89 && p[1] == 'P';
                TBool webp = pic.size() >= 12 && p[0] == 'R' && p[1] == 'I' && p[2] == 'F' && p[3] == 'F' &&
                             p[8] == 'W' && p[9] == 'E' && p[10] == 'B' && p[11] == 'P';
                if (webp) {
                    yt::Vec<unsigned char> pngv;
                    if (yt::WebpToPng(p, pic.size(), pngv, true) && !pngv.empty()) {
                        RFile o;
                        if (o.Replace(aFs, aOut, EFileWrite) == KErrNone) {
                            TInt werr = o.Write(TPtrC8(&pngv[0], (TInt)pngv.size()));
                            o.Close();
                            if (werr == KErrNone) return ETrue;
                            aFs.Delete(aOut);
                        }
                    }
                    return EFalse;
                }
                if (jpg || png) {
                    RFile o;
                    if (o.Replace(aFs, aOut, EFileWrite) == KErrNone) {
                        TInt werr = o.Write(TPtrC8(p, (TInt)pic.size()));
                        o.Close();
                        if (werr == KErrNone) return ETrue;
                        aFs.Delete(aOut);
                    }
                }
            }
        }
    }
    RFile f;
    if (f.Open(aFs, aSong, EFileRead | EFileShareAny) != KErrNone) return EFalse;
    TBuf8<10> hd;
    if (f.Read(hd) != KErrNone || hd.Length() != 10 || hd.Left(3) != _L8("ID3")) { f.Close(); return EFalse; }
    TInt ver = hd[3];
    TUint32 size = SyncSafe(hd.Ptr() + 6);
    if ((ver < 2 || ver > 4) || (hd[5] & 0x80) || size < 20 || size > 1500000) { f.Close(); return EFalse; }
    HBufC8* body = HBufC8::New((TInt)size);
    if (!body) { f.Close(); return EFalse; }
    TPtr8 bp = body->Des();
    TInt rerr = f.Read(bp, (TInt)size);
    f.Close();
    if (rerr != KErrNone) { delete body; return EFalse; }
    const TUint8* b = bp.Ptr();
    TInt n = bp.Length(), pos = 0;
    if ((hd[5] & 0x40) && ver >= 3 && n >= 4)           // extended header
        pos = (ver == 4) ? (TInt)SyncSafe(b) : (TInt)(((TUint32)b[0] << 24) | (b[1] << 16) | (b[2] << 8) | b[3]) + 4;
    TInt hl = ver == 2 ? 6 : 10;
    TBool ok = EFalse;
    while (!ok && pos + hl <= n && b[pos] != 0)
    {
        TUint32 fs;
        if (ver == 2) fs = ((TUint32)b[pos + 3] << 16) | (b[pos + 4] << 8) | b[pos + 5];
        else if (ver == 3) fs = ((TUint32)b[pos + 4] << 24) | (b[pos + 5] << 16) | (b[pos + 6] << 8) | b[pos + 7];
        else fs = SyncSafe(b + pos + 4);
        TInt start = pos + hl;
        if (fs > (TUint32)(n - start)) break;
        TBool pic = (ver == 2) ? (b[pos] == 'P' && b[pos + 1] == 'I' && b[pos + 2] == 'C')
                               : (b[pos] == 'A' && b[pos + 1] == 'P' && b[pos + 2] == 'I' && b[pos + 3] == 'C');
        pos = start + (TInt)fs;
        if (!pic || fs < 8) continue;
        TInt q = start, end = start + (TInt)fs;
        TInt enc = b[q++];
        if (ver == 2) q += 3;
        else { while (q < end && b[q] != 0) q++; q++; }        // mime
        q++;                                                    // picture type
        if (enc == 1 || enc == 2) { while (q + 1 < end && !(b[q] == 0 && b[q + 1] == 0)) q += 2; q += 2; }
        else { while (q < end && b[q] != 0) q++; q++; }          // description
        if (q + 8 > end) continue;
        TBool jpg = b[q] == 0xFF && b[q + 1] == 0xD8, png = b[q] == 0x89 && b[q + 1] == 'P';
        if (!jpg && !png) continue;
        RFile o;
        if (o.Replace(aFs, aOut, EFileWrite) != KErrNone) break;
        TInt werr = o.Write(TPtrC8(b + q, end - q));
        o.Close();
        if (werr == KErrNone) ok = ETrue; else aFs.Delete(aOut);
    }
    delete body;
    return ok;
}
