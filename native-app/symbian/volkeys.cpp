#include "volkeys.h"

CVolKeys::CVolKeys(MVolKeyObserver& aObs)
    : CActive(EPriorityStandard), iObs(aObs), iSel(NULL), iTarget(NULL),
      iSeen(0), iSeenTotal(0), iPresses(0), iPressesOld(0), iRestarts(0), iQn(0)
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
    iQn = 0;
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
    if (id == ERemConCoreApiVolumeUp) iTarget->VolumeUpResponse(iStatus, KErrNone);
    else iTarget->VolumeDownResponse(iStatus, KErrNone);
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
