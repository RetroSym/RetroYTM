// about_view: the About screen over any interface (Modern, the new look, Symbian Classic): name and
// version, the maker, the support page of the GitHub repository and its QR code, like the other
// RetroSym apps. A tap or any key closes it.
#ifndef YT_ABOUT_VIEW_H
#define YT_ABOUT_VIEW_H
#include <coecntrl.h>

class MAboutObserver
{
public:
    virtual void AboutClosed() = 0;      // delete the view now (called from a callback, not from its events)
};

class CAboutView : public CCoeControl
{
public:
    static CAboutView* NewL(MAboutObserver& aObs);
    ~CAboutView();
private:
    CAboutView(MAboutObserver& aObs);
    void ConstructL();
    void Draw(const TRect& aRect) const;
    void HandlePointerEventL(const TPointerEvent& aEvent);
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType);
    void HandleResourceChange(TInt aType);
    void Close();
    static TInt CloseCb(TAny* aSelf);
    MAboutObserver& iObs;
    CAsyncCallBack* iCloser;
    TBool iStacked;
};
#endif
