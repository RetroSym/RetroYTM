#include "backup.h"
#include "log.h"

_LIT(KFiles, "settings.txt|likes.txt|searches.txt|history.txt|plays.txt|plays_n.txt|stats.txt|bookmarks.txt|albums.txt|alarm.txt");

void YtBackup::BackupDir(const TDesC& aDataDir, TDes& aOut)
    {
    aOut.Zero();
    aOut.Append(aDataDir.Length() ? aDataDir[0] : TText('E'));
    aOut.Append(_L(":\\Data\\RetroYTM backup\\"));
    }

static TInt CopyFile(RFs& aFs, const TDesC& aFrom, const TDesC& aTo)
    {
    CFileMan* fm = NULL;
    TRAPD(err, fm = CFileMan::NewL(aFs));
    if (err != KErrNone) return err;
    err = fm->Copy(aFrom, aTo, CFileMan::EOverWrite);
    delete fm;
    return err;
    }

// the listed files, and the .txt files of the eq folder
static TInt CopySet(RFs& aFs, const TDesC& aFrom, const TDesC& aTo, TInt& aFiles)
    {
    aFiles = 0;
    TInt err = aFs.MkDirAll(aTo);
    if (err != KErrNone && err != KErrAlreadyExists) return err;
    TPtrC rest(KFiles);
    while (rest.Length())
        {
        TInt bar = rest.Locate('|');
        TPtrC name(bar < 0 ? rest : rest.Left(bar));
        rest.Set(bar < 0 ? TPtrC() : rest.Mid(bar + 1));
        TFileName a(aFrom), b(aTo);
        a.Append(name);
        b.Append(name);
        TEntry e;
        if (aFs.Entry(a, e) != KErrNone) continue;
        TInt c = CopyFile(aFs, a, b);
        if (c != KErrNone) { LogF("backup: copy %d", c); return c; }
        aFiles++;
        }
    TFileName eqa(aFrom), eqb(aTo);
    eqa.Append(_L("eq\\"));
    eqb.Append(_L("eq\\"));
    CDir* d = NULL;
    TFileName pat(eqa);
    pat.Append(_L("*.txt"));
    if (aFs.GetDir(pat, KEntryAttNormal, ESortNone, d) == KErrNone && d)
        {
        aFs.MkDirAll(eqb);
        for (TInt i = 0; i < d->Count(); i++)
            {
            TFileName a(eqa), b(eqb);
            a.Append((*d)[i].iName);
            b.Append((*d)[i].iName);
            if (CopyFile(aFs, a, b) == KErrNone) aFiles++;
            }
        }
    delete d;
    return KErrNone;
    }

TInt YtBackup::BackupL(RFs& aFs, const TDesC& aDataDir, TInt& aFiles)
    {
    TFileName dir;
    BackupDir(aDataDir, dir);
    TInt err = CopySet(aFs, aDataDir, dir, aFiles);
    if (err == KErrNone)
        {
        TFileName stamp(dir);
        stamp.Append(_L("backup.txt"));
        RFile f;
        if (f.Replace(aFs, stamp, EFileWrite) == KErrNone)
            {
            f.Write(_L8("RetroYTM backup. Restore: Settings > Back up or restore > Restore.\n"));
            f.Close();
            }
        }
    LogF("backup: %d files, err %d", aFiles, err);
    return err;
    }

TBool YtBackup::HasBackup(RFs& aFs, const TDesC& aDataDir, TTime& aWhen)
    {
    TFileName p;
    BackupDir(aDataDir, p);
    p.Append(_L("backup.txt"));
    TEntry e;
    if (aFs.Entry(p, e) != KErrNone) return EFalse;
    aWhen = e.iModified;
    return ETrue;
    }

TInt YtBackup::StageRestoreL(RFs& aFs, const TDesC& aDataDir, TInt& aFiles)
    {
    TFileName dir, stage(aDataDir);
    BackupDir(aDataDir, dir);
    stage.Append(_L("restore\\"));
    TInt err = CopySet(aFs, dir, stage, aFiles);
    LogF("restore staged: %d files, err %d", aFiles, err);
    return err;
    }

void YtBackup::FinishRestore(RFs& aFs, const TDesC& aDataDir)
    {
    TFileName stage(aDataDir);
    stage.Append(_L("restore\\"));
    TEntry e;
    if (aFs.Entry(stage, e) != KErrNone) return;
    TInt n = 0;
    TInt err = CopySet(aFs, stage, aDataDir, n);
    LogF("restore: %d files into place, err %d", n, err);
    CFileMan* fm = NULL;
    TRAPD(ce, fm = CFileMan::NewL(aFs));
    if (ce == KErrNone)
        {
        fm->RmDir(stage);
        delete fm;
        }
    }
