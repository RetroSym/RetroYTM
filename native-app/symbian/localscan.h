// localscan.h: music files on the phone (F:\Music, E:\Music ...). Async walk (one folder per idle
// step, so the UI keeps running), ID3 tags via core id3 (mp3 only), 'loc:xxxxxxxx' ids, an index
// cache (localindex.txt: path, size, mtime, tags) so a rescan only reads new/changed files.
// Also folder-browse helpers for the folder picker.
#ifndef YT_LOCALSCAN_H
#define YT_LOCALSCAN_H
#include <e32base.h>
#include <f32file.h>
#include "queue.h"
#include "flac.h"

class RFlacInput;

class CLocalSong : public CBase
{
public:
    ~CLocalSong() { delete iPath; delete iTitle; delete iArtist; delete iAlbum; delete iAlbumFix; }
    HBufC* iPath; HBufC* iTitle; HBufC* iArtist; HBufC* iAlbum;
    HBufC* iAlbumFix;            // the real album looked up online when the tag only names the folder (NULL = none)
    const TDesC& AlbumName() const { return iAlbumFix ? *iAlbumFix : (iAlbum ? (const TDesC&)*iAlbum : KNullDesC()); }
    TBuf<16> iId;                // "loc:%08x"
    TBuf<20> iLang;              // guessed language name (core/lang.h), "Other" when unknown
    TInt iSize, iMtime;          // change detection
    TInt iRate, iBits, iChannels; // FLAC STREAMINFO / file header (0 when unknown)
    TInt iKbps;                  // average bitrate (MP3, AAC, M4A, Ogg, WAV; 0 unknown, -1 not read yet)
    TInt iCodec;                 // yt::Codec (core/aprobe.h); 0 = from the file name
    // hi-res: 24-bit or above 48 kHz, as before (ALAC and WAV specs are labels only: the app's
    // hi-res player path is for FLAC)
    // higher = better, for the Quality sort: lossless (FLAC, ALAC, WAV) first by bit depth, then
    // sample rate; then lossy by bitrate, then sample rate; 0 = not known
    TInt QualityScore() const
    {
        TBool lossless = iCodec == 1 /*Flac*/ || iCodec == 4 /*Alac*/ || iCodec == 7 /*Wav*/ ||
                         (iCodec == 0 && iBits > 0 && iKbps <= 0);
        if (lossless && (iBits > 0 || iRate > 0))
            return 1000000000 + Min(iBits, 64) * 10000000 + Min(iRate, 999999) / 10 * 10 + Min(iChannels, 9);
        if (iKbps > 0) return Min(iKbps, 99999) * 1000 + Min(iRate, 999999) / 1000;
        return iRate > 0 ? Min(iRate, 999999) / 1000 : 0;
    }
    TBool HiRes() const { return iCodec != 4 /*CodecAlac*/ && iCodec != 7 /*CodecWav*/ && (iBits > 16 || iRate > 48000); }
    CLocalSong() : iPath(NULL), iTitle(NULL), iArtist(NULL), iAlbum(NULL), iSize(0), iMtime(0),
                   iRate(0), iBits(0), iChannels(0), iKbps(0), iCodec(0) { iAlbumFix = NULL; }
};

class MLocalScanObserver
{
public:
    virtual void LocalScanProgress(TInt /*aFound*/) {}
    virtual void LocalScanDone(TInt aErr) = 0;      // list is final (sorted by title)
};

// the song info that was edited in the app (the file keeps its own tags)
class CSongFix : public CBase
{
public:
    ~CSongFix() { delete iPath; delete iTitle; delete iArtist; delete iAlbum; }
    HBufC* iPath; HBufC* iTitle; HBufC* iArtist; HBufC* iAlbum;
};

class CLocalScan : public CBase
{
public:
    // aIndexFile: full path of the index cache. aObs may be NULL.
    static CLocalScan* NewL(RFs& aFs, const TDesC& aIndexFile, MLocalScanObserver* aObs);
    // volume levelling: the ReplayGain track gain of a file on the phone (FLAC, Ogg, Opus, MP3),
    // in 1/100 dB towards -18 LUFS, or yt::kLevelNone when it has none. Reads only the tags.
    static TInt FileGainCb(RFs& aFs, const TDesC& aPath);
    ~CLocalScan();
    void SetObserver(MLocalScanObserver* aObs) { iObs = aObs; }
    TInt LoadIndex();                                       // from the cache file (instant); KErrNotFound if none
    void StartL(const RPointerArray<HBufC>& aDirs);         // rescan (supersedes a running scan)
    void Cancel();
    TBool Scanning() const { return iIdle != NULL; }
    TInt Gen() const { return iGen; }
    // the index came from an older version without bitrates: a rescan reads them (only the
    // files that need it are opened again)
    TBool NeedsRefresh() const { return iNeedRefresh; }
    void StartRefreshL();                                   // reads those specs in place, a few files a step                        // changes whenever the song list (and the song objects) change
    TInt Count() const { return iSongs.Count(); }
    const CLocalSong& At(TInt aI) const { return *iSongs[aI]; }
    void ToItem(TInt aI, TQItem& aOut) const;               // iPath set = file on the phone
    const CLocalSong* FindId(const TDesC& aId) const;
    // a song whose file was deleted: out of the list (the object lives on until the app ends, so a
    // pointer someone still holds stays good); KErrInUse while a scan runs
    TInt RemoveId(const TDesC& aId);
    const CLocalSong* FindPath(const TDesC& aPath) const;   // case ignored
    // "Edit song info": title, artist and album shown for a song, kept in <index file>.edit.txt and
    // put on the song again after every scan; the file itself is not changed. An empty field
    // leaves that name as it is.
    TInt SetInfo(const TDesC& aId, const TDesC& aTitle, const TDesC& aArtist, const TDesC& aAlbum);
    TBool Edited(const TDesC& aId) const;
    // playlists (.m3u / .m3u8) found in the music folders, by full path; kept beside the index
    TInt ListCount() const { return iLists.Count(); }
    const TDesC& ListPath(TInt aI) const { return *iLists[aI]; }
    static const TInt KMaxFiles = 3000;

    // folder picker helpers
    static void ListDrives(RFs& aFs, RPointerArray<HBufC>& aOut);                  // "C:\\", "E:\\", "F:\\" (present)
    static void ListFolders(RFs& aFs, const TDesC& aPath, RPointerArray<HBufC>& aNames);   // sub folder names, sorted, no slash
    // Copies the embedded ID3v2 cover (APIC/PIC, jpeg or png) of a song to aOut. EFalse = none.
    static TBool ExtractCover(RFs& aFs, const TDesC& aSong, const TDesC& aOut);
    static TBool ParentOf(const TDesC& aPath, TDes& aParent);   // "E:\\Music\\Rock\\" -> "E:\\Music\\"; EFalse at a drive root
private:
    CLocalScan(RFs& aFs, MLocalScanObserver* aObs) : iFs(aFs), iObs(aObs), iIdle(NULL), iGen(1), iNeedRefresh(EFalse), iRefresh(NULL), iRefreshAt(0) {}
    static TInt IdleCb(TAny* aPtr);
    TInt Step();
    void ScanDir(const TDesC& aDir);
    void AddFile(const TDesC& aDir, const TEntry& aEntry);
    void ProbeSpecs(const TDesC& aPath, TInt aSize, const yt::FlacInfo& aFi, CLocalSong* aS);
    TBool ProbeIsOpus(RFlacInput& aIn);
    TInt iGen;
    TBool iNeedRefresh;
    CIdle* iRefresh;
    TInt iRefreshAt;
    static TInt RefreshCb(TAny* aPtr);
    TInt RefreshStep();
    void Finish(TInt aErr);
    void SaveIndex();
    void SortSongs();
    CLocalSong* FindOld(const TDesC& aPath);
    RFs& iFs;
    MLocalScanObserver* iObs;
    TFileName iIndexFile;
    CIdle* iIdle;
    RPointerArray<CLocalSong> iSongs;
    RPointerArray<CLocalSong> iOld;
    RPointerArray<CLocalSong> iGone;    // removed by RemoveId
    RPointerArray<HBufC> iLists;        // playlist files
    RPointerArray<HBufC> iListsNew;     // found by the scan under way
    void SaveLists();
    void LoadLists();
    RPointerArray<CSongFix> iFixes;
    void LoadFixes();
    void SaveFixes();
    void ApplyFixes();
    static void Put(HBufC*& aField, const TDesC& aText);
    RPointerArray<HBufC> iTodo;
    RPointerArray<HBufC> iSeen;
};
#endif
