// kf_retrovol.pyd: the phone's volume keys for PyS60 2.0 apps (RetroYTM).
// On Symbian^3/Belle the volume rocker is not a key event: it comes through
// the Remote Control framework (RemCon) to a core API *target*. Python calls
//   retrovol.start() -> 0 on success, else a Symbian error code. Calling it
//                       again re-registers (the newest registered target gets
//                       the keys, so do it when playback starts)
//   retrovol.poll()  -> net volume steps since the last call
//   retrovol.seen()  -> volume commands received in total (-1 = not started)
//   retrovol.stop(); retrovol.version() -> 2
// MIT licence.

#include <e32base.h>
#include <e32std.h>
#include <remconcoreapitarget.h>
#include <remconcoreapitargetobserver.h>
#include <remconinterfaceselector.h>
#include <remconcoreapi.h>

#include "Python.h"
#include "symbian_python_ext_util.h"

class CVol : public CActive, public MRemConCoreApiTargetObserver
{
public:
    CVol() : CActive(EPriorityStandard), iSel(NULL), iTarget(NULL), iSteps(0), iSeen(0), iQn(0) { CActiveScheduler::Add(this); }
    ~CVol()
    {
        // closing the RemCon session completes a response still pending;
        // only then is Cancel() safe (an empty DoCancel would hang or panic)
        delete iSel; iSel = NULL; iTarget = NULL;
        Cancel();
    }
    void ConstructL()
    {
        iSel = CRemConInterfaceSelector::NewL();
        iTarget = CRemConCoreApiTarget::NewL(*iSel, *this);
        iSel->OpenTargetL();
    }
    // Every command must be answered, one response at a time: an unanswered
    // command makes RemCon panic the client a few seconds later.
    void Reply(TRemConCoreApiOperationId aId)
    {
        if (iQn < KQ) iQ[iQn++] = aId;
        if (!IsActive()) SendNext();
    }
    void SendNext()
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
    void RunL() { SendNext(); }
    void DoCancel()
    {
        // after the session is gone a pending response is normally complete;
        // if not, complete it ourselves so Cancel() cannot hang
        if (iStatus == KRequestPending) { TRequestStatus* s = &iStatus; User::RequestComplete(s, KErrCancel); }
    }
    virtual void MrccatoCommand(TRemConCoreApiOperationId aId, TRemConCoreApiButtonAction aAct)
    {
        if (aId != ERemConCoreApiVolumeUp && aId != ERemConCoreApiVolumeDown) return;
        if (aAct != ERemConCoreApiButtonRelease)
            iSteps += (aId == ERemConCoreApiVolumeUp) ? 1 : -1;
        iSeen++;
        Reply(aId);
    }
    virtual void MrccatoPlay(TRemConCoreApiPlaybackSpeed, TRemConCoreApiButtonAction) {}
    virtual void MrccatoTuneFunction(TBool, TUint, TUint, TUint, TRemConCoreApiButtonAction) {}
    virtual void MrccatoSelectDiskFunction(TUint, TRemConCoreApiButtonAction) {}
    virtual void MrccatoSelectAvInputFunction(TUint8, TRemConCoreApiButtonAction) {}
    virtual void MrccatoSelectAudioInputFunction(TUint8, TRemConCoreApiButtonAction) {}

    CRemConInterfaceSelector* iSel;
    CRemConCoreApiTarget* iTarget;
    TInt iSteps;
    TInt iSeen;
    enum { KQ = 32 };
    TRemConCoreApiOperationId iQ[KQ];
    TInt iQn;
};

static CVol* g_vol;
static TInt g_seenTotal;

static PyObject* rv_start(PyObject*, PyObject*)
{
    if (g_vol) { g_seenTotal += g_vol->iSeen; delete g_vol; g_vol = NULL; }
    CVol* v = new CVol;
    if (!v) return Py_BuildValue("i", KErrNoMemory);
    TRAPD(err, v->ConstructL());
    if (err != KErrNone) { delete v; return Py_BuildValue("i", err); }
    g_vol = v;
    return Py_BuildValue("i", 0);
}
static PyObject* rv_poll(PyObject*, PyObject*)
{
    int n = 0;
    if (g_vol) { n = g_vol->iSteps; g_vol->iSteps = 0; }
    return Py_BuildValue("i", n);
}
static PyObject* rv_seen(PyObject*, PyObject*)
{
    return Py_BuildValue("i", g_vol ? g_seenTotal + g_vol->iSeen : -1);
}
static PyObject* rv_stop(PyObject*, PyObject*)
{
    if (g_vol) { g_seenTotal += g_vol->iSeen; delete g_vol; g_vol = NULL; }
    Py_INCREF(Py_None);
    return Py_None;
}
static PyObject* rv_version(PyObject*, PyObject*) { return Py_BuildValue("i", 2); }

static const PyMethodDef rv_methods[] = {
    {"start", (PyCFunction)rv_start, METH_VARARGS, NULL},
    {"poll", (PyCFunction)rv_poll, METH_VARARGS, NULL},
    {"seen", (PyCFunction)rv_seen, METH_VARARGS, NULL},
    {"stop", (PyCFunction)rv_stop, METH_VARARGS, NULL},
    {"version", (PyCFunction)rv_version, METH_VARARGS, NULL},
    {NULL, NULL, 0, NULL}
};

extern "C" {
DL_EXPORT(void) initretrovol(void) { Py_InitModule("retrovol", (PyMethodDef*)rv_methods); }
}
