// viddl: the music videos kept on the phone.
//   CAvLookup   which video goes with a song: YouTube Music's /next answer (core/vmap), else two
//               searches by title and artist. Used by the Song / Video switch and by the downloads.
//   CVideoDl    the saved videos and the ones on their way, one at a time, by a CVideoFetch of its
//               own (a watch has another, so both can run). The list is a TItemFile, videos.txt: the
//               song's own entry, iPath = "<video id>_<height>|<file>", the file named after the video. The file is there only when it is whole,
//               so what is saved needs no other mark.
// All callbacks run on the UI thread's active scheduler.
#ifndef VIDDL_H
#define VIDDL_H
#include <e32base.h>
#include "adapters.h"
#include "vfetch.h"
#include "vmap.h"
#include "queue.h"

class MAvLookupObserver
{
public:
    // aOk EFalse: no answer. aPair.videoId "" = the song has no video.
    virtual void AvFound(TBool aOk, const yt::AvPair& aPair) = 0;
};

class CAvLookup : public CBase, public MNetClient, public MSessionWaiter
{
public:
    CAvLookup(CNetHub& aHub, CYtSession& aSess, MAvLookupObserver& aObs);
    ~CAvLookup();
    void Start(const TDesC8& aId, const TDesC& aTitle, const TDesC& aArtist, TBool aIsVideo);
    void Cancel();
    TBool Busy() const { return iBusy; }
private:
    void NetReply(TInt aTag, TInt aErr, TInt aHttp, const TDesC8& aBody);
    void SessionReady(TInt aErr);
    void Search(TBool aAgain);
    void Done(TBool aOk, const yt::AvPair& aPair);
    CNetHub& iHub;
    CYtSession& iSess;
    MAvLookupObserver& iObs;
    TInt iTag;                  // the request in flight (0 none)
    TBool iBusy, iIsVideo;
    TBuf8<16> iId;
    TBuf<160> iTitle, iArtist;
};

class MVideoDlObserver
{
public:
    // the choices for the song of Probe are known: Heights() / SizeAt(). aMsg: why there are none
    virtual void VdProbed(TInt aErr, const TDesC& aMsg) = 0;
    virtual void VdProgress() = 0;
    virtual void VdDone(const TQItem& aSong, TInt aErr, const TDesC& aMsg) = 0;
};

class CVideoDl : public CBase, public MAvLookupObserver, public MVideoFetchObserver, public MKeptVideos
{
public:
    enum TState { ENone = 0, EWaiting, ELoading, EFailed, ESaved };
    static CVideoDl* NewL(CNetHub& aHub, CYtSession& aSess, RFs& aFs, const TDesC& aDataDir, MVideoDlObserver& aObs);
    ~CVideoDl();
    // ---- what a song's video can be had in
    TInt Probe(const TQItem& aSong, const TDesC8& aVideoId);     // aVideoId: known already, or empty
    void CancelProbe();
    TBool Probing() const { return iAsking; }
    const RArray<TInt>& Heights() const { return iAsk->Qualities(); }
    TInt SizeAt(TInt aHeight) const { return iAsk->SizeAt(aHeight); }
    // ---- the list, newest first
    TInt Get(TInt aHeight);                 // the video of the last Probe. KErrDiskFull: no room
    TInt Count() const { return iList.Count(); }
    const TQItem& At(TInt aI) const { return iList[aI]; }
    TInt Find(const TDesC& aSongId) const;                       // -1 not there
    TPtrC File(TInt aI) const;              // "F:\YT\Song name.mp4"
    TState State(TInt aI) const;
    TBool IsLoading(TInt aI) const { return iNow.Length() && iList[aI].iId == iNow; }   // (asks no file)
    TInt Now() const { return iNow.Length() ? Find(iNow) : -1; }     // the one that loads
    TInt Height(TInt aI) const;
    TInt Bytes(TInt aI) const;              // of a saved one, or of what is expected (0 unknown)
    TInt Permille(TInt aI) const;           // of the one loading
    void VideoId(TInt aI, TDes8& aOut) const;
    TInt SavedCount() const;
    TInt NextSaved(TInt aFrom) const;       // -1 no more
    void Remove(TInt aI);                   // stops it when it loads, deletes its file
    TInt Retry();                           // how many failed ones start again
    void SetOffline(TBool aOn);
    TBool KeptVideo(const TDesC8& aVideoId, TInt& aHeight, TDes& aPath);
private:
    CVideoDl(CNetHub& aHub, CYtSession& aSess, RFs& aFs, MVideoDlObserver& aObs);
    void ConstructL(const TDesC& aDataDir);
    void AvFound(TBool aOk, const yt::AvPair& aPair);
    void FetchProgress(TInt aStage, TInt aPermille);
    void FetchDone(TInt aErr, const TDesC& aPath, const TDesC& aMsg);
    void Pump();
    void NameFile(const TDesC& aTitle, const TDesC8& aVideoId, TInt aHeight, TDes& aOut) const;
    void Rename();
    void Save();
    // the answers of iAsk come here, those of iFetch to CVideoDl itself
    class TAsk : public MVideoFetchObserver
    {
    public:
        void FetchProgress(TInt, TInt) {}
        void FetchDone(TInt aErr, const TDesC&, const TDesC& aMsg) { iDl->Asked(aErr, aMsg); }
        CVideoDl* iDl;
    };
    friend class TAsk;
    void Asked(TInt aErr, const TDesC& aMsg);

    RFs& iFs;
    CNetHub& iHub;
    CYtSession& iSess;
    MVideoDlObserver& iObs;
    CAvLookup* iLook;
    CVideoFetch* iAsk;
    CVideoFetch* iFetch;
    TAsk iAskObs;
    TBool iAsking, iOffline;
    TQItem iSong;               // of the last Probe
    TBuf8<16> iSongVid;
    TFileName iFile;
    RQItemArray iList;
    RArray<TInt> iSizes;        // beside iList: bytes expected, -1 failed
    TBuf<24> iNow;              // the song whose video loads ("" none)
};
#endif
