// On-phone test for symbian/net.cpp. No UI: runs, logs to E:\retroytmn_log.txt, exits.
// Optional E:\retroytmn_test_url.txt: one https URL of a media segment (default: music.youtube.com again).
#include <e32base.h>
#include <e32std.h>
#include <f32file.h>
#include "net.h"
#include "log.h"

_LIT(KPage, "E:\\retroytmn_test_page.html");
_LIT(KSeg, "E:\\retroytmn_test_seg.bin");
_LIT(KUrlFile, "E:\\retroytmn_test_url.txt");
_LIT8(KHome, "https://music.youtube.com/");
_LIT8(KHdr, "User-Agent: Mozilla/5.0 (Linux; Android 4.4) AppleWebKit/537.36\r\nAccept-Language: en");

class CTest : public MNetObserver
{
public:
    CNet* iNet;
    TInt iStep, iPending, iStart, iIdA, iIdB;
    TBuf8<512> iSegUrl;
    void NetDone(TInt aId, TInt aErr, TInt aHttp, const TDesC8& aBody)
    {
        LogF("TEST done id %d err %d http %d body %d net-ms %d reused %d total-since-start %d ms",
            aId, aErr, aHttp, aBody.Length(), iNet->LastMs(), iNet->LastReused(),
            (TInt)((User::NTickCount() - iStart)));
        if (--iPending > 0) return;
        Next();
    }
    void Next()
    {
        iStep++;
        switch (iStep) {
        case 1: iPending = 1; iNet->Get(KHome, KHdr, KNetPrioUser); break;                  // cold: TLS handshake
        case 2: iPending = 1; iNet->Get(KHome, KHdr, KNetPrioUser); break;                  // keep-alive reuse
        case 3: iPending = 1; iNet->GetToFile(KHome, KHdr, KPage, EFalse, KNetPrioPlayback); break;
        case 4: iPending = 2;                                                                // append in two ranges
            iNet->GetToFile(iSegUrl, KHdr, KSeg, EFalse, KNetPrioPlayback, 0);
            iIdB = iNet->GetToFile(iSegUrl, KHdr, KSeg, ETrue, KNetPrioPlayback, 0);
            iNet->Cancel(iIdB); iPending = 1; break;                                         // cancel path: no callback
        case 5: iPending = 3;                                                                // priorities + preempt
            iIdA = iNet->Get(KHome, KHdr, KNetPrioThumb);
            iNet->Get(KHome, KHdr, KNetPrioPrefetch);
            iNet->Get(KHome, KHdr, KNetPrioUser);
            break;
        default: LogLine("TEST all done"); CActiveScheduler::Stop(); break;
        }
    }
};

static void RunL()
{
    CActiveScheduler* as = new (ELeave) CActiveScheduler;
    CleanupStack::PushL(as);
    CActiveScheduler::Install(as);
    CTest* t = new (ELeave) CTest;
    CleanupStack::PushL(t);
    t->iStep = 0; t->iPending = 0; t->iStart = 0; t->iIdA = 0; t->iIdB = 0; t->iNet = NULL;
    t->iSegUrl.Copy(KHome);
    RFs fs; User::LeaveIfError(fs.Connect());
    RFile f;
    if (f.Open(fs, KUrlFile, EFileRead) == KErrNone) {
        TBuf8<512> b; f.Read(b);
        f.Close();
        while (b.Length() && b[b.Length() - 1] <= ' ') b.SetLength(b.Length() - 1);
        if (b.Length()) t->iSegUrl.Copy(b);
    }
    fs.Close();
    LogLine("TEST start");
    t->iNet = CNet::NewL(*t);
    CleanupStack::PushL(t->iNet);
    t->iStart = User::NTickCount();
    t->Next();
    CActiveScheduler::Start();
    CleanupStack::PopAndDestroy(t->iNet);
    CleanupStack::PopAndDestroy(t);
    CleanupStack::PopAndDestroy(as);
}

TInt E32Main()
{
    __UHEAP_MARK;
    CTrapCleanup* cleanup = CTrapCleanup::New();
    TRAPD(err, RunL());
    if (err) LogF("TEST failed %d", err);
    delete cleanup;
    __UHEAP_MARKEND;
    return 0;
}
