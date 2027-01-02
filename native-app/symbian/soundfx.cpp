// soundfx: see soundfx.h. Every call into the effects API is trapped: a failure leaves
// that effect off and is logged, playback never stops because of it.
#include "soundfx.h"
#include <mdaaudiosampleplayer.h>
#include <AudioEqualizerBase.h>
#include <BassBoostBase.h>
#include <StereoWideningBase.h>
#include <LoudnessBase.h>
#include "log.h"

const TInt KFxLiveMs = 150;      // a slider being dragged sends at most this often

CSoundFx* CSoundFx::NewL()
{
    CSoundFx* s = new (ELeave) CSoundFx;
    CleanupStack::PushL(s);
    s->ConstructL();
    CleanupStack::Pop(s);
    return s;
}

void CSoundFx::ConstructL()
{
    yt::EqDefaults(iCfg);
    iLive = CPeriodic::NewL(CActive::EPriorityLow);    // after drawing, input and the volume keys
}

CSoundFx::~CSoundFx()
{
    Detach();
    delete iLive;
}

void CSoundFx::DropFx()
{
    delete iEq; iEq = NULL;
    delete iBass; iBass = NULL;
    delete iWide; iWide = NULL;
    delete iLoud; iLoud = NULL;
    iEqOn = iBassOn = iWideOn = iLoudOn = EFalse;
    iWideLvl = -1;
    iSentOk = EFalse;
    iMade = EFalse;
}

void CSoundFx::Detach()
{
    if (iLive) iLive->Cancel();
    DropFx();
    iPlayer = NULL;
}

void CSoundFx::Attach(CMdaAudioPlayerUtility& aPlayer)
{
    Detach();
    iPlayer = &aPlayer;
    if (iCfg.on) ApplyNow();     // off: nothing is made, the player runs as before
}

void CSoundFx::Create()
{
    if (!iPlayer || iMade) return;
    iMade = ETrue;
    TUint t0 = User::NTickCount();
    TInt has = 0;
    TRAPD(e1, iEq = CAudioEqualizer::NewL(*iPlayer));
    if (e1 == KErrNone && iEq) {
        TInt n = iEq->NumberOfBands();
        if (n > yt::kEqMaxPhoneBands) n = yt::kEqMaxPhoneBands;
        TInt32 mn = 0, mx = 0;
        iEq->DbLevelLimits(mn, mx);
        iMin = mn; iMax = mx;
        iBands = n;
        for (TInt i = 0; i < n; i++) iHz[i] = iEq->CenterFrequency((TUint8)(i + 1));   // bands are 1-based
        if (n > 0) has |= EFxBands;
        else { delete iEq; iEq = NULL; }
    } else { delete iEq; iEq = NULL; }
    TRAPD(e2, iBass = CBassBoost::NewL(*iPlayer));
    if (e2 == KErrNone && iBass) has |= EFxBass; else { delete iBass; iBass = NULL; }
    TRAPD(e3, iWide = CStereoWidening::NewL(*iPlayer));
    if (e3 == KErrNone && iWide) has |= EFxWide; else { delete iWide; iWide = NULL; }
    TRAPD(e4, iLoud = CLoudness::NewL(*iPlayer));
    if (e4 == KErrNone && iLoud) has |= EFxLoud; else { delete iLoud; iLoud = NULL; }
    LogF("soundfx: eq %d (%d bands, %d..%d mB), bass %d, wide %d, loud %d, %d ms",
         e1, iBands, iMin, iMax, e2, e3, e4, (TInt)(User::NTickCount() - t0));
    iHas = has;
    // a new effect object may already be on (a phone-wide setting): start from what it says
    iEqOn = iEq && iEq->IsEnabled();
    iBassOn = iBass && iBass->IsEnabled();
    iWideOn = iWide && iWide->IsEnabled();
    iLoudOn = iLoud && iLoud->IsEnabled();
    iSentOk = EFalse;
}

void CSoundFx::SetConfig(const yt::EqConfig& aCfg, TBool aLive)
{
    iCfg = aCfg;
    if (!iPlayer) return;                    // no song open: applied when the next one opens
    if (aLive) {
        if (!iLive->IsActive())
            iLive->Start(KFxLiveMs * 1000, KFxLiveMs * 1000, TCallBack(LiveCb, this));
        return;
    }
    ApplyNow();
}

void CSoundFx::SetProfileMb(const TInt* aMb)
{
    iHasProfile = aMb != NULL;
    for (TInt b = 0; b < yt::kEqBands; b++) iProfileMb[b] = aMb ? aMb[b] : 0;
    iSentOk = EFalse;
    if (iPlayer) ApplyNow();
}

void CSoundFx::Flush()
{
    if (iLive && iLive->IsActive()) ApplyNow();
}

TInt CSoundFx::LiveCb(TAny* aSelf)
{
    static_cast<CSoundFx*>(aSelf)->ApplyNow();
    return 0;
}

void CSoundFx::ApplyNow()
{
    if (iLive) iLive->Cancel();
    if (!iPlayer) return;
    if (iCfg.on && !iMade) Create();
    if (!iMade) return;                      // never switched on for this song: nothing to undo
    TUint t0 = User::NTickCount();
    Apply();
    TInt ms = (TInt)(User::NTickCount() - t0);
    if (ms > 100) LogF("soundfx: slow apply %d ms", ms);
}

void CSoundFx::ApplyEq()
{
    if (!iEq) return;
    TBool want = iCfg.on;
    TInt err = KErrNone;
    TBool changed = EFalse;
    if (want) {
        TInt lv[yt::kEqBands];
        yt::EqLevels(iCfg, lv);
        if (iHasProfile) for (TInt b = 0; b < yt::kEqBands; b++) lv[b] += iProfileMb[b];   // EqMap clamps
        TInt out[yt::kEqMaxPhoneBands];
        yt::EqMap(lv, iBands, iHz, iMin, iMax, out);
        for (TInt i = 0; i < iBands && err == KErrNone; i++) {
            if (iSentOk && out[i] == iSent[i]) continue;
            TRAP(err, iEq->SetBandLevelL((TInt8)(i + 1), out[i]));
            if (err == KErrNone) { iSent[i] = out[i]; changed = ETrue; }
        }
        if (err == KErrNone) iSentOk = ETrue;
        else iSentOk = EFalse;
    }
    if (err == KErrNone && want != iEqOn) {
        if (want) { TRAP(err, iEq->EnableL()); } else { TRAP(err, iEq->DisableL()); }
        if (err == KErrNone) { iEqOn = want; changed = ETrue; }
    }
    if (err == KErrNone && changed) TRAP(err, iEq->ApplyL());
    if (err != KErrNone) LogF("soundfx: eq apply %d", err);
}

void CSoundFx::Apply()
{
    ApplyEq();
    TInt err = KErrNone;
    if (iBass) {
        TBool want = iCfg.on && iCfg.bass;
        if (want != iBassOn) {
            if (want) { TRAP(err, iBass->EnableL()); } else { TRAP(err, iBass->DisableL()); }
            if (err == KErrNone) { iBassOn = want; TRAP(err, iBass->ApplyL()); }
            if (err != KErrNone) LogF("soundfx: bass %d", err);
        }
    }
    if (iWide) {
        err = KErrNone;
        TBool want = iCfg.on && iCfg.wide > 0;
        TBool level = want && iCfg.wide != iWideLvl;
        if (level) TRAP(err, iWide->SetStereoWideningLevelL((TUint8)iCfg.wide));
        if (err == KErrNone && level) iWideLvl = iCfg.wide;
        TBool flip = err == KErrNone && want != iWideOn;
        if (flip) {
            if (want) { TRAP(err, iWide->EnableL()); } else { TRAP(err, iWide->DisableL()); }
            if (err == KErrNone) iWideOn = want;
        }
        if (err == KErrNone && (level || flip)) TRAP(err, iWide->ApplyL());
        if (err != KErrNone) LogF("soundfx: wide %d", err);
    }
    if (iLoud) {
        err = KErrNone;
        TBool want = iCfg.on && iCfg.loud;
        if (want != iLoudOn) {
            if (want) { TRAP(err, iLoud->EnableL()); } else { TRAP(err, iLoud->DisableL()); }
            if (err == KErrNone) { iLoudOn = want; TRAP(err, iLoud->ApplyL()); }
            if (err != KErrNone) LogF("soundfx: loud %d", err);
        }
    }
}
