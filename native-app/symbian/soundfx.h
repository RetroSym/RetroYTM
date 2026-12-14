// soundfx: the phone's own sound effects on the music player: equaliser (CAudioEqualizer),
// bass boost (CBassBoost), stereo widening (CStereoWidening) and loudness (CLoudness),
// from the S60 Audio Effects API. They run in the phone's audio path, so they cost the app
// nothing. Attach() after each CMdaAudioPlayerUtility has opened, Detach() before it closes.
// An effect the phone does not offer is simply left out (Has() tells which ones exist).
#ifndef YT_SOUNDFX_H
#define YT_SOUNDFX_H
#include <e32base.h>
#include "eq.h"

class CMdaAudioPlayerUtility;
class CAudioEqualizer;
class CBassBoost;
class CStereoWidening;
class CLoudness;

enum TFxHas { EFxBands = 1, EFxBass = 2, EFxWide = 4, EFxLoud = 8 };

class CSoundFx : public CBase
{
public:
    static CSoundFx* NewL();
    ~CSoundFx();
    void Attach(CMdaAudioPlayerUtility& aPlayer);
    void Detach();
    void SetConfig(const yt::EqConfig& aCfg);       // applies at once when attached
    const yt::EqConfig& Config() const { return iCfg; }
    TInt Has() const { return iHas; }                // TFxHas bits, -1 = not known yet (no song opened)
    TInt PhoneBands() const { return iBands; }       // 0 = not known yet
    TInt MinMb() const { return iMin; }              // the phone's band limits (0, 0 = not known)
    TInt MaxMb() const { return iMax; }
    TInt CentreHz(TInt aBand) const { return aBand >= 0 && aBand < iBands ? iHz[aBand] : 0; }
private:
    CSoundFx() : iHas(-1), iWideLvl(-1) {}
    void Apply();
    void ApplyEq();
    yt::EqConfig iCfg;
    CAudioEqualizer* iEq;
    CBassBoost* iBass;
    CStereoWidening* iWide;
    CLoudness* iLoud;
    TInt iHas;
    TInt iBands;
    TInt iHz[yt::kEqMaxPhoneBands];
    TInt iMin, iMax;
    TBool iEqOn, iBassOn, iWideOn, iLoudOn;          // what the phone was last told (no repeat Enable/Disable)
    TInt iWideLvl;                                   // the stereo width last sent (-1 none)
};
#endif
