// Hi-res 808 step 2: query CMMFDevSound capabilities and write E:\hires_caps.txt.
// Also probes which individual rates/encodings SetConfigL accepts so we know
// whether 88.2/96 kHz or 24-bit PCM can be used directly.
#include <e32base.h>
#include <e32std.h>
#include <f32file.h>
#include <mmf/server/sounddevice.h>
#include <mmf/common/mmfbase.h>

_LIT(KOut, "E:\\hires_caps.txt");

static const TInt KRates[12] = { 8000, 11025, 12000, 16000, 22050, 24000,
                                 32000, 44100, 48000, 64000, 88200, 96000 };
static const TUint KRateBits[12] = {
    EMMFSampleRate8000Hz, EMMFSampleRate11025Hz, EMMFSampleRate12000Hz,
    EMMFSampleRate16000Hz, EMMFSampleRate22050Hz, EMMFSampleRate24000Hz,
    EMMFSampleRate32000Hz, EMMFSampleRate44100Hz, EMMFSampleRate48000Hz,
    EMMFSampleRate64000Hz, EMMFSampleRate88200Hz, EMMFSampleRate96000Hz
};
static const TInt KEncBits[4] = {
    EMMFSoundEncoding8BitPCM, EMMFSoundEncoding16BitPCM,
    EMMFSoundEncoding8BitALaw, EMMFSoundEncoding8BitMuLaw
};

class TCapOverflow8 : public TDes8Overflow
{
public:
    void Overflow(TDes8&) {}
};

class CCaps : public CBase, public MDevSoundObserver
{
public:
    CCaps(RFs& aFs) : iFs(aFs), iDs(NULL), iTimer(NULL), iDone(EFalse) {}
    ~CCaps() { delete iTimer; delete iDs; }

    void ConstructL()
    {
        iTimer = CPeriodic::NewL(CActive::EPriorityStandard);
        iDs = CMMFDevSound::NewL();
    }

    void StartL()
    {
        out.Append(_L8("RetroYTM hires_caps (DevSound capabilities probe)\r\n"));
        // watchdog so the test exe always exits even if InitializeL never calls back
        iTimer->Start(15000000, 15000000, TCallBack(TimerCb, this));
        TRAPD(e, iDs->InitializeL(*this, EMMFStatePlaying));
        if (e != KErrNone) {
            Line("InitializeL leave %d", e);
            Finish();
        }
    }

    void Finish()
    {
        if (iDone) return;
        iDone = ETrue;
        if (iTimer) iTimer->Cancel();
        RFile f;
        TInt e = f.Replace(iFs, KOut, EFileWrite);
        if (e == KErrNone) {
            e = f.Write(out);
            f.Close();
        }
        CActiveScheduler::Stop();
    }

private:
    static TInt TimerCb(TAny* p)
    {
        CCaps* c = (CCaps*)p;
        if (!c->iDone) {
            c->Line("TIMEOUT waiting for InitializeComplete");
            c->Finish();
        }
        return 0;
    }

    void Line(const char* aFmt, ...)
    {
        TBuf8<256> l;
        TPtrC8 fmt((const TUint8*)aFmt);
        VA_LIST list;
        VA_START(list, aFmt);
        l.AppendFormatList(fmt, list, &iOv);
        VA_END(list);
        l.Append(_L8("\r\n"));
        if (out.Length() + l.Length() <= out.MaxLength()) out.Append(l);
    }

    void ListRates(const char* aTag, TUint aBits)
    {
        Line("%s rate bits=0x%x", aTag, aBits);
        for (TInt i = 0; i < 12; i++)
            if (aBits & KRateBits[i])
                Line("  rate %d Hz supported (bit 0x%x)", KRates[i], KRateBits[i]);
        for (TInt i = 0; i < 12; i++)
            if (!(aBits & KRateBits[i]))
                Line("  rate %d Hz NOT supported", KRates[i]);
    }

    void ListEnc(const char* aTag, TUint aBits)
    {
        Line("%s encoding bits=0x%x", aTag, aBits);
        if (aBits & EMMFSoundEncoding8BitPCM) Line("  8-bit PCM supported");
        if (aBits & EMMFSoundEncoding16BitPCM) Line("  16-bit PCM supported");
        if (aBits & EMMFSoundEncoding8BitALaw) Line("  8-bit A-law supported");
        if (aBits & EMMFSoundEncoding8BitMuLaw) Line("  8-bit mu-law supported");
        if (!(aBits & EMMFSoundEncoding16BitPCM)) Line("  16-bit PCM NOT supported");
        Line("  (S60 3.2 TMMFSoundEncoding has no 24-bit PCM value)");
    }

    void ListChannels(const char* aTag, TUint aBits)
    {
        Line("%s channel bits=0x%x mono=%d stereo=%d", aTag, aBits,
             (aBits & EMMFMono) ? 1 : 0, (aBits & EMMFStereo) ? 1 : 0);
    }

    void DumpCaps(const char* aTag, const TMMFCapabilities& c)
    {
        Line("%s: iRate=0x%x iEncoding=0x%x iChannels=0x%x iBufferSize=%d",
             aTag, c.iRate, c.iEncoding, c.iChannels, c.iBufferSize);
        ListRates(aTag, c.iRate);
        ListEnc(aTag, c.iEncoding);
        ListChannels(aTag, c.iChannels);
    }

    // MDevSoundObserver
    virtual void InitializeComplete(TInt aError)
    {
        Line("InitializeComplete error=%d", aError);
        if (aError != KErrNone) {
            Finish();
            return;
        }
        TMMFCapabilities caps = iDs->Capabilities();
        Line("---- Capabilities ----");
        DumpCaps("Capabilities", caps);
        TMMFCapabilities cfg = iDs->Config();
        Line("---- Config (default) ----");
        DumpCaps("Config", cfg);
        Line("MaxVolume=%d Volume=%d MaxGain=%d Gain=%d",
             iDs->MaxVolume(), iDs->Volume(), iDs->MaxGain(), iDs->Gain());

        Line("---- SetConfigL probes (16-bit stereo) ----");
        for (TInt i = 0; i < 12; i++) {
            TMMFCapabilities c;
            c.iRate = KRateBits[i];
            c.iEncoding = EMMFSoundEncoding16BitPCM;
            c.iChannels = EMMFStereo;
            c.iBufferSize = 0;
            TRAPD(e, iDs->SetConfigL(c));
            if (e != KErrNone) {
                Line("  %d Hz 16-bit stereo -> SetConfigL leave/error %d", KRates[i], e);
            } else {
                TMMFCapabilities got = iDs->Config();
                Line("  %d Hz 16-bit stereo -> ok, Config rate=0x%x enc=0x%x ch=0x%x buf=%d",
                     KRates[i], got.iRate, got.iEncoding, got.iChannels, got.iBufferSize);
            }
        }

        Line("---- SetConfigL probes (44100 Hz stereo, each encoding) ----");
        for (TInt i = 0; i < 4; i++) {
            TMMFCapabilities c;
            c.iRate = EMMFSampleRate44100Hz;
            c.iEncoding = KEncBits[i];
            c.iChannels = EMMFStereo;
            c.iBufferSize = 0;
            TRAPD(e, iDs->SetConfigL(c));
            if (e != KErrNone) {
                Line("  44100 Hz enc=0x%x -> SetConfigL leave/error %d", KEncBits[i], e);
            } else {
                TMMFCapabilities got = iDs->Config();
                Line("  44100 Hz enc=0x%x -> ok, Config rate=0x%x enc=0x%x ch=0x%x",
                     KEncBits[i], got.iRate, got.iEncoding, got.iChannels);
            }
        }

        // Try an unknown high rate bit (192 kHz is not in the enum) to see if it leaves.
        {
            TMMFCapabilities c;
            c.iRate = 0x1000;
            c.iEncoding = EMMFSoundEncoding16BitPCM;
            c.iChannels = EMMFStereo;
            c.iBufferSize = 0;
            TRAPD(e, iDs->SetConfigL(c));
            Line("  probe unknown rate bit 0x1000 (192 kHz not in enum) -> err %d", e);
        }
        Finish();
    }
    virtual void ToneFinished(TInt) {}
    virtual void BufferToBeFilled(CMMFBuffer*) {}
    virtual void PlayError(TInt aError) { Line("PlayError %d", aError); }
    virtual void BufferToBeEmptied(CMMFBuffer*) {}
    virtual void RecordError(TInt) {}
    virtual void ConvertError(TInt) {}
    virtual void DeviceMessage(TUid, const TDesC8&) {}

    RFs& iFs;
    CMMFDevSound* iDs;
    CPeriodic* iTimer;
    TBool iDone;
    TBuf8<4096> out;
    TCapOverflow8 iOv;
};

static void RunL()
{
    RFs fs;
    User::LeaveIfError(fs.Connect());
    CleanupClosePushL(fs);
    CActiveScheduler* sched = new (ELeave) CActiveScheduler;
    CleanupStack::PushL(sched);
    CActiveScheduler::Install(sched);
    CCaps* c = new (ELeave) CCaps(fs);
    CleanupStack::PushL(c);
    c->ConstructL();
    c->StartL();
    CActiveScheduler::Start();
    CleanupStack::PopAndDestroy(3);
}

GLDEF_C TInt E32Main()
{
    __UHEAP_MARK;
    CTrapCleanup* cleanup = CTrapCleanup::New();
    TRAPD(err, RunL());
    delete cleanup;
    __UHEAP_MARKEND;
    return err;
}
