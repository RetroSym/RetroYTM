// flac_file.h: RFile-backed yt::FlacInput for streaming FLAC playback/tag reads.
#ifndef YT_FLAC_FILE_H
#define YT_FLAC_FILE_H
#include <f32file.h>
#include "flac.h"

class RFlacInput : public yt::FlacInput
{
public:
    RFlacInput() : iOpen(EFalse) {}
    virtual ~RFlacInput() { Close(); }
    TInt Open(RFs& aFs, const TDesC& aPath)
    {
        Close();
        TInt e = iFile.Open(aFs, aPath, EFileRead | EFileShareAny);
        if (e == KErrNone) iOpen = ETrue;
        return e;
    }
    void Close()
    {
        if (iOpen) { iFile.Close(); iOpen = EFalse; }
    }
    virtual size_t Read(unsigned char* aDst, size_t aLen)
    {
        if (!iOpen || aLen == 0) return 0;
        TPtr8 p(aDst, (TInt)aLen, (TInt)aLen);
        TInt e = iFile.Read(p);
        if (e != KErrNone) return 0;
        return (size_t)p.Length();
    }
    virtual bool Seek(unsigned long long aPos)
    {
        if (!iOpen) return false;
        TInt pos = (TInt)aPos;
        if ((unsigned long long)pos != aPos) return false;
        return iFile.Seek(ESeekStart, pos) == KErrNone;
    }
    virtual unsigned long long Tell() const
    {
        if (!iOpen) return 0;
        TInt pos = 0;
        const_cast<RFile&>(iFile).Seek(ESeekCurrent, pos);
        return (unsigned long long)pos;
    }
    virtual unsigned long long SizeBytes() const { return (unsigned long long)Size(); }
    TInt Size() const
    {
        TInt sz = 0;
        if (iOpen) const_cast<RFile&>(iFile).Size(sz);
        return sz;
    }
private:
    RFile iFile;
    TBool iOpen;
};
#endif
