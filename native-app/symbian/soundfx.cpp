// soundfx: see soundfx.h. Every call into the effects API is trapped: a failure leaves
// that effect off and is logged once, playback never stops because of it.
#include "soundfx.h"
#include <mdaaudiosampleplayer.h>
#include <AudioEqualizerBase.h>
#include <BassBoostBase.h>
#include <StereoWideningBase.h>
#include <LoudnessBase.h>
#include "log.h"

CSoundFx* CSoundFx::NewL()
{
    CSoundFx* s = new (ELeave) CSoundFx;
    yt::EqDefaults(s->iCfg);
    return s;
}

CSoundFx::~CSoundFx()
{
    Detach();
}

void CSoundFx::Detach()
{
    delete iEq; iEq = NULL;
    delete iBass; iBass = NULL;
    delete iWide; iWide = NULL;
    delete iLoud; iLoud = NULL;
    iEqOn = iBassOn = iWideOn = iLoudOn = EFalse;
    iWideLvl = -1;
}

void CSoundFx::Attach(CMdaAudioPlayerUtility& aPlayer)
{
    Detach();
    TInt has = 0;
    TRAPD(e1, iEq = CAudioEqualizer::NewL(aPlayer));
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
    } else iEq = NULL;
    TRAPD(e2, iBass = CBassBoost::NewL(aPlayer));
    if (e2 == KErrNone && iBass) has |= EFxBass; else iBass = NULL;
    TRAPD(e3, iWide = CStereoWidening::NewL(aPlayer));
    if (e3 == KErrNone && iWide) has |= EFxWide; else iWide = NULL;
    TRAPD(e4, iLoud = CLoudness::NewL(aPlayer));
    if (e4 == KErrNone && iLoud) has |= EFxLoud; else iLoud = NULL;
    if (has != iHas)
        LogF("soundfx: eq %d (%d bands, %d..%d mB), bass %d, wide %d, loud %d",
             e1, iBands, iMin, iMax, e2, e3, e4);
    iHas = has;
    // a new effect object may already be on (a phone-wide setting): start from what it says
    iEqOn = iEq && iEq->IsEnabled();
    iBassOn = iBass && iBass->IsEnabled();
    iWideOn = iWide && iWide->IsEnabled();
    iLoudOn = iLoud && iLoud->IsEnabled();
    Apply();
}

void CSoundFx::SetConfig(const yt::EqConfig& aCfg)
{
    iCfg = aCfg;
    Apply();
}

void CSoundFx::ApplyEq()
{
    if (!iEq) return;
    TBool want = iCfg.on;
    TInt err = KErrNone;
    if (want) {
        TInt lv[yt::kEqBands];
        yt::EqLevels(iCfg, lv);
        TInt out[yt::kEqMaxPhoneBands];
        yt::EqMap(lv, iBands, iHz, iMin, iMax, out);
        for (TInt i = 0; i < iBands && err == KErrNone; i++)
            TRAP(err, iEq->SetBandLevelL((TInt8)(i + 1), out[i]));
    }
    if (err == KErrNone && want != iEqOn) {
        if (want) { TRAP(err, iEq->EnableL()); } else { TRAP(err, iEq->DisableL()); }
        if (err == KErrNone) iEqOn = want;
    }
    if (err == KErrNone) TRAP(err, iEq->ApplyL());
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
