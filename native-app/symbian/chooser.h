// chooser: "Choose the interface", shown once before the main view. A standard list with the phone's
// theme; the pick comes back through MChooserObserver.
#ifndef CHOOSER_H
#define CHOOSER_H
#include <coecntrl.h>
#include <eiklbo.h>
class CAknDoubleLargeStyleListBox;
class CAknsBasicBackgroundControlContext;

class MChooserObserver
    {
public:
    virtual void StylePicked(TInt aStyle) = 0;      // yt::UiStyle; the chooser may not be deleted in here
    };

class CStyleChooser : public CCoeControl, public MEikListBoxObserver
    {
public:
    static CStyleChooser* NewL(const TRect& aRect, MObjectProvider* aParent, MChooserObserver& aObs);
    ~CStyleChooser();
    void Pick();                                    // the highlighted row
    TKeyResponse OfferKeyEventL(const TKeyEvent& aKey, TEventCode aType);
private:
    CStyleChooser(MChooserObserver& aObs) : iObs(aObs) {}
    void ConstructL(const TRect& aRect, MObjectProvider* aParent);
    void SizeChanged();
    TInt CountComponentControls() const;
    CCoeControl* ComponentControl(TInt aI) const;
    void Draw(const TRect& aRect) const;
    TTypeUid::Ptr MopSupplyObject(TTypeUid aId);
    void HandleListBoxEventL(CEikListBox* aList, TListBoxEvent aEvent);
    MChooserObserver& iObs;
    CAknDoubleLargeStyleListBox* iList;
    CAknsBasicBackgroundControlContext* iBg;
    TBool iPicked;
    };
#endif
