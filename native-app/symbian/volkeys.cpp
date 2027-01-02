#include "volkeys.h"

CVolKeys::CVolKeys(MVolKeyObserver& aObs)
    : CActive(EPriorityStandard), iObs(aObs), iSel(NULL), iTarget(NULL),
      iSeen(0), iSeenTotal(0), iPresses(0), iPressesOld(0), iRestarts(0), iQn(0), iHoldTimer(NULL), iInCb(EFalse)
{
    CActiveScheduler::Add(this);
}

CVolKeys* CVolKeys::NewL(MVolKeyObserver& aObs)
{
    CVolKeys* self = new (ELeave) CVolKeys(aObs);
    TRAPD(err, self->iHoldTimer = CVolHoldTimer::NewL(*self));
    if (err != KErrNone) self->iHoldTimer = NULL;   // no timer: short presses only
    return self;
}

CVolKeys::~CVolKeys()
{
    Stop();
    delete iHoldTimer;
}

CVolHoldTimer* CVolHoldTimer::NewL(CVolKeys& aOwner)
{
    CVolHoldTimer* t = new (ELeave) CVolHoldTimer(aOwner);
    CleanupStack::PushL(t);
    t->ConstructL();
    CleanupStack::Pop(t);
    return t;
}

void CVolHoldTimer::RunL() { if (iStatus == KErrNone) iOwner.HoldFired(); }

void CVolKeys::CancelHold()
{
    if (iHoldTimer) iHoldTimer->Cancel();
    iHold.Reset();
}

// one volume step to the observer (counted as a press)
void CVolKeys::Step(TInt aDir)
{
    iPresses++;
    TBool was = iInCb;
    iInCb = ETrue;
    iObs.VolumeKey(aDir);
    iInCb = was;
}

// the volume button is still held after HoldKey::kHoldMs: skip a song
void CVolKeys::HoldFired()
{
    TInt dir = iHold.Timer();
    if (!dir) return;
    TBuf<40> t;
    t.Copy(dir > 0 ? _L("Held volume up: next song") : _L("Held volume down: previous song"));
    iInCb = ETrue;                      // Next()/Prev() restart playback: Start() must not re-register now
    iObs.KeyEvent(t);
    iObs.MediaKey(dir > 0 ? 4 : 5);
    iInCb = EFalse;
}

void CVolKeys::Describe(TDes& aOut, TRemConCoreApiOperationId aId, TRemConCoreApiButtonAction aAct)
{
    aOut.Zero();
    switch (aId) {
    case ERemConCoreApiVolumeUp:          aOut.Append(_L("Volume up")); break;
    case ERemConCoreApiVolumeDown:        aOut.Append(_L("Volume down")); break;
    case ERemConCoreApiPlay:              aOut.Append(_L("Play")); break;
    case ERemConCoreApiPause:             aOut.Append(_L("Pause")); break;
    case ERemConCoreApiStop:              aOut.Append(_L("Stop")); break;
    case ERemConCoreApiForward:           aOut.Append(_L("Next")); break;
    case ERemConCoreApiBackward:          aOut.Append(_L("Previous")); break;
    case ERemConCoreApiFastForward:       aOut.Append(_L("Fast forward")); break;
    case ERemConCoreApiRewind:            aOut.Append(_L("Rewind")); break;
    case ERemConCoreApiPausePlayFunction: aOut.Append(_L("Play/pause")); break;
    case ERemConCoreApiMute:              aOut.Append(_L("Mute")); break;
    default:
        if (aOut.MaxLength() - aOut.Length() >= 16) aOut.AppendFormat(_L("Button 0x%02x"), (TInt)aId);
        break;
    }
    if (aOut.MaxLength() - aOut.Length() < 10) return;
    switch (aAct) {
    case ERemConCoreApiButtonPress:   aOut.Append(_L(": press")); break;
    case ERemConCoreApiButtonRelease: aOut.Append(_L(": release")); break;
    default:                          aOut.Append(_L(": click")); break;
    }
}

void CVolKeys::Trace(TRemConCoreApiOperationId aId, TRemConCoreApiButtonAction aAct)
{
    TBuf<40> t;
    Describe(t, aId, aAct);
    TBool was = iInCb;
    iInCb = ETrue;
    iObs.KeyEvent(t);
    iInCb = was;
}

void CVolKeys::Stop()
{
    // closing the RemCon session completes a response still pending;
    // only then is Cancel() safe
    delete iSel;
    iSel = NULL;
    iTarget = NULL;
    iQn = 0;
    Cancel();
    CancelHold();                 // a hold in progress belongs to the old registration
    iSeenTotal += iSeen; iSeen = 0;
    iPressesOld += iPresses; iPresses = 0;
}

void CVolKeys::ConstructL()
{
    iSel = CRemConInterfaceSelector::NewL();
    iTarget = CRemConCoreApiTarget::NewL(*iSel, *this);
    iSel->OpenTargetL();
}

TInt CVolKeys::Start()
{
    if (iInCb) return KErrNone;   // we are the target and just got a command: already registered
    Stop();                       // delete selector first, then Cancel (inside Stop)
    TRAPD(err, ConstructL());
    if (err != KErrNone) {
        delete iSel;
        iSel = NULL;
        iTarget = NULL;
        return err;
    }
    iRestarts++;
    return KErrNone;
}

// Every command must be answered, one response at a time: an unanswered
// command makes RemCon panic the client a few seconds later.
void CVolKeys::Reply(TRemConCoreApiOperationId aId)
{
    if (iQn < KQ) iQ[iQn++] = aId;
    if (!IsActive()) SendNext();
}

void CVolKeys::SendNext()
{
    if (iQn <= 0 || !iTarget) return;
    TRemConCoreApiOperationId id = iQ[0];
    for (TInt i = 1; i < iQn; i++) iQ[i - 1] = iQ[i];
    iQn--;
    iStatus = KRequestPending;
    switch (id) {
    case ERemConCoreApiVolumeUp:         iTarget->VolumeUpResponse(iStatus, KErrNone); break;
    case ERemConCoreApiPlay:             iTarget->PlayResponse(iStatus, KErrNone); break;
    case ERemConCoreApiPause:            iTarget->PauseResponse(iStatus, KErrNone); break;
    case ERemConCoreApiStop:             iTarget->StopResponse(iStatus, KErrNone); break;
    case ERemConCoreApiForward:          iTarget->ForwardResponse(iStatus, KErrNone); break;
    case ERemConCoreApiBackward:         iTarget->BackwardResponse(iStatus, KErrNone); break;
    case ERemConCoreApiFastForward:      iTarget->FastForwardResponse(iStatus, KErrNone); break;
    case ERemConCoreApiRewind:           iTarget->RewindResponse(iStatus, KErrNone); break;
    case ERemConCoreApiPausePlayFunction: iTarget->PausePlayFunctionResponse(iStatus, KErrNone); break;
    default:                             iTarget->VolumeDownResponse(iStatus, KErrNone); break;
    }
    SetActive();
}

void CVolKeys::RunL() { SendNext(); }

void CVolKeys::DoCancel()
{
    // after the session is gone a pending response is normally complete;
    // if not, complete it ourselves so Cancel() cannot hang
    if (iStatus == KRequestPending) {
        TRequestStatus* s = &iStatus;
        User::RequestComplete(s, KErrCancel);
    }
}

void CVolKeys::MrccatoPlay(TRemConCoreApiPlaybackSpeed, TRemConCoreApiButtonAction aAct)
{
    Trace(ERemConCoreApiPlay, aAct);
    iInCb = ETrue;
    if (aAct != ERemConCoreApiButtonRelease) iObs.MediaKey(1);   // act on press/click only
    iInCb = EFalse;
    Reply(ERemConCoreApiPlay);
}

void CVolKeys::MrccatoCommand(TRemConCoreApiOperationId aId, TRemConCoreApiButtonAction aAct)
{
    Trace(aId, aAct);
    TInt media = 0;
    switch (aId) {
    case ERemConCoreApiPause:             media = 2; break;
    case ERemConCoreApiStop:              media = 3; break;
    case ERemConCoreApiForward:           media = 4; break;
    case ERemConCoreApiBackward:          media = 5; break;
    case ERemConCoreApiPausePlayFunction: media = 6; break;
    case ERemConCoreApiFastForward:       media = 0; break;   // answered, ignored
    case ERemConCoreApiRewind:            media = 0; break;
    default: break;
    }
    if (aId == ERemConCoreApiFastForward || aId == ERemConCoreApiRewind || media) {
        iInCb = ETrue;
        if (media && aAct != ERemConCoreApiButtonRelease) iObs.MediaKey(media);
        iInCb = EFalse;
        Reply(aId);
        return;
    }
    if (aId != ERemConCoreApiVolumeUp && aId != ERemConCoreApiVolumeDown) return;
    iSeen++;
    TInt dir = aId == ERemConCoreApiVolumeUp ? 1 : -1;
    if (!iHoldTimer || !iHold.On()) {
        if (aAct != ERemConCoreApiButtonRelease) Step(dir);   // as before: a step per press/click
    } else {
        TInt act = aAct == ERemConCoreApiButtonPress ? yt::HoldKey::ActPress
                 : (aAct == ERemConCoreApiButtonRelease ? yt::HoldKey::ActRelease : yt::HoldKey::ActClick);
        TInt out = iHold.Key(dir, act);
        if (out & yt::HoldKey::OutCancelTimer) iHoldTimer->Cancel();
        if (out & yt::HoldKey::OutStartTimer) {
            iHoldTimer->Cancel();
            iHoldTimer->After(yt::HoldKey::kHoldMs * 1000);
        }
        if (out & yt::HoldKey::OutStep) Step(dir);
    }
    Reply(aId);
}
