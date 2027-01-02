// Back up and restore what is yours in RetroYTM: settings, liked songs, search history, play
// history, play counts, listening stats, bookmarks, the albums found for folder dumps, the alarm
// and the equaliser profiles. Not the sign-in cookie, not caches or downloaded songs.
// The backup is a folder beside the app's data: <drive>:\Data\RetroYTM backup\ (copy it to a PC
// to keep it). A restore is staged in <data dir>restore\ and finished at the next start, before
// anything is loaded, so nothing in memory writes over it.
#ifndef BACKUP_H
#define BACKUP_H
#include <e32base.h>
#include <f32file.h>

class YtBackup
    {
public:
    static void BackupDir(const TDesC& aDataDir, TDes& aOut);    // "E:\Data\RetroYTM backup\"
    static TInt BackupL(RFs& aFs, const TDesC& aDataDir, TInt& aFiles);
    static TBool HasBackup(RFs& aFs, const TDesC& aDataDir, TTime& aWhen);
    static TInt StageRestoreL(RFs& aFs, const TDesC& aDataDir, TInt& aFiles);
    static void FinishRestore(RFs& aFs, const TDesC& aDataDir); // at start: staged files into place
    };
#endif
