// soundfx: the phone's own sound effects on the music player: equaliser (CAudioEqualizer),
// bass boost (CBassBoost), stereo widening (CStereoWidening) and loudness (CLoudness),
// from the S60 Audio Effects API. They run in the phone's audio path, so they cost the app
// nothing. Attach() after each CMdaAudioPlayerUtility has opened, Detach() before it closes.
// An effect the phone does not offer is simply left out (Has() tells which ones exist).
// The effect objects are made only once the sound effects are switched on, so with them off
// the player runs exactly as it did before. Every call into the phone's audio server is
// synchronous, so changes made while a finger drags a slider are sent at most every
// KFxLiveMs, at idle priority, and only what changed is sent.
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
    // aLive: the finger is still moving; send it soon (coalesced) instead of now
    void SetConfig(const yt::EqConfig& aCfg, TBool aLive = EFalse);
    void Flush();                                    // send a pending live change now
    // the IEM / headphone profile as 8 band offsets (mB at kEqHz), added to the sliders for the
    // phone's own equaliser (streamed songs). NULL = none.
    void SetProfileMb(const TInt* aMb);
    const yt::EqConfig& Config() const { return iCfg; }
    TInt Has() const { return iHas; }                // TFxHas bits, -1 = not known yet (no song opened)
    TInt PhoneBands() const { return iBands; }       // 0 = not known yet
    TInt MinMb() const { return iMin; }              // the phone's band limits (0, 0 = not known)
    TInt MaxMb() const { return iMax; }
    TInt CentreHz(TInt aBand) const { return aBand >= 0 && aBand < iBands ? iHz[aBand] : 0; }
private:
    CSoundFx() : iHas(-1), iWideLvl(-1), iHasProfile(EFalse) {}
    void ConstructL();
    void Create();                                   // make the effect objects on iPlayer
    void DropFx();                                   // delete them, keep iPlayer
    void ApplyNow();
    void Apply();
    void ApplyEq();
    static TInt LiveCb(TAny* aSelf);
    CMdaAudioPlayerUtility* iPlayer;                 // attached player (not owned)
    CPeriodic* iLive;
    TBool iMade;                                     // Create() ran for this player
    TInt iSent[yt::kEqMaxPhoneBands];                // band levels last sent
    TBool iSentOk;
    yt::EqConfig iCfg;
    TBool iHasProfile;
    TInt iProfileMb[yt::kEqBands];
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
