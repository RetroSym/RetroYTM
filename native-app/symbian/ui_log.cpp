// ui_log: see ui_log.h. EXE writable static data is fine on EKA2.
#include <f32file.h>
#include <hal.h>
#include <utf.h>
#include "ui_log.h"

_LIT(KUiLogE, "E:\\retroytmn_log.txt");
_LIT(KUiLogC, "C:\\data\\retroytmn_log.txt");
const TInt KUiLogMax = 256 * 1024;   // truncated on start when bigger

static RFs* gLogFs = NULL;
static RFile* gLogFile = NULL;

void UiLogOpen()
    {
    if (gLogFile) return;
    RFs* fs = new RFs;
    if (!fs) return;
    if (fs->Connect() != KErrNone) { delete fs; return; }
    RFile* f = new RFile;
    if (!f) { fs->Close(); delete fs; return; }
    TInt err = f->Open(*fs, KUiLogE, EFileWrite | EFileShareAny);
    if (err == KErrNotFound) err = f->Create(*fs, KUiLogE, EFileWrite | EFileShareAny);
    if (err != KErrNone)
        {
        err = f->Open(*fs, KUiLogC, EFileWrite | EFileShareAny);
        if (err == KErrNotFound) err = f->Create(*fs, KUiLogC, EFileWrite | EFileShareAny);
        }
    if (err != KErrNone) { delete f; fs->Close(); delete fs; return; }
    TInt size = 0;
    f->Size(size);
    if (size > KUiLogMax) { f->SetSize(0); size = 0; }
    TInt pos = 0;
    f->Seek(ESeekEnd, pos);
    gLogFs = fs;
    gLogFile = f;
    }

void UiLogClose()
    {
    if (gLogFile) { gLogFile->Close(); delete gLogFile; gLogFile = NULL; }
    if (gLogFs) { gLogFs->Close(); delete gLogFs; gLogFs = NULL; }
    }

class TUiLogOverflow : public TDes16Overflow
    {
public:
    void Overflow(TDes16&) {}
    };

void UiLog(TRefByValue<const TDesC> aFmt, ...)
    {
    if (!gLogFile) return;
    TBuf<300> line;
    TTime now;
    now.HomeTime();
    TDateTime dt = now.DateTime();
    _LIT(KStamp, "%02d:%02d:%02d.%03d ");
    line.Format(KStamp, dt.Hour(), dt.Minute(), dt.Second(), dt.MicroSecond() / 1000);
    VA_LIST list;
    VA_START(list, aFmt);
    TUiLogOverflow ov;
    line.AppendFormatList(aFmt, list, &ov);
    VA_END(list);
    if (line.Length() > line.MaxLength() - 2) line.SetLength(line.MaxLength() - 2);
    line.Append(_L("\r\n"));
    TBuf8<600> out;
    CnvUtfConverter::ConvertFromUnicodeToUtf8(out, line);
    gLogFile->Write(out);
    gLogFile->Flush();
    }

static TUint32 gLastCount = 0;
static TInt64 gAccum = 0;
static TInt gFreq = 0;
static TBool gUp = ETrue;
static TBool gInit = EFalse;

TInt64 UiNowUs()
    {
    TUint32 c = User::FastCounter();
    if (!gInit)
        {
        gInit = ETrue;
        if (HAL::Get(HALData::EFastCounterFrequency, gFreq) != KErrNone || gFreq <= 0) gFreq = 1000000;
        TInt up = 1;
        if (HAL::Get(HALData::EFastCounterCountsUp, up) == KErrNone) gUp = (up != 0);
        gLastCount = c;
        }
    TUint32 d = gUp ? (TUint32)(c - gLastCount) : (TUint32)(gLastCount - c);
    gLastCount = c;
    gAccum += d;
    return gAccum * 1000000 / gFreq;
    }
