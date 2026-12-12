#include "volkeys.h"

CVolKeys::CVolKeys(MVolKeyObserver& aObs)
    : CActive(EPriorityStandard), iObs(aObs), iSel(NULL), iTarget(NULL),
      iSeen(0), iSeenTotal(0), iPresses(0), iPressesOld(0), iRestarts(0)
{
    CActiveScheduler::Add(this);
}

CVolKeys* CVolKeys::NewL(MVolKeyObserver& aObs)
{
    return new (ELeave) CVolKeys(aObs);
}

CVolKeys::~CVolKeys()
{
    Stop();
}

void CVolKeys::Stop()
{
    // closing the RemCon session completes a response still pending;
    // only then is Cancel() safe
    delete iSel;
    iSel = NULL;
    iTarget = NULL;
    Cancel();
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

void CVolKeys::Reply(TRemConCoreApiOperationId aId)
{
    if (IsActive() || !iTarget) return;
    iStatus = KRequestPending;
    if (aId == ERemConCoreApiVolumeUp) iTarget->VolumeUpResponse(iStatus, KErrNone);
    else iTarget->VolumeDownResponse(iStatus, KErrNone);
    SetActive();
}

void CVolKeys::DoCancel()
{
    // after the session is gone a pending response is normally complete;
    // if not, complete it ourselves so Cancel() cannot hang
    if (iStatus == KRequestPending) {
        TRequestStatus* s = &iStatus;
        User::RequestComplete(s, KErrCancel);
    }
}

void CVolKeys::MrccatoCommand(TRemConCoreApiOperationId aId, TRemConCoreApiButtonAction aAct)
{
    if (aId != ERemConCoreApiVolumeUp && aId != ERemConCoreApiVolumeDown) return;
    iSeen++;
    if (aAct != ERemConCoreApiButtonRelease) {
        iPresses++;
        iObs.VolumeKey(aId == ERemConCoreApiVolumeUp ? 1 : -1);
    }
    Reply(aId);
}
