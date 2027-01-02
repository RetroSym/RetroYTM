// Calls the Belle homescreen publisher (std::string API). Kept apart from the Symbian code so the
// Open C++ headers only meet the GCCE prefix header. From RetroSym/belle-hswidget-gcce (MIT),
// verified on an 808 in RetroBattery; item events added here.

#include <string>
#include <hswidgetpublisher.h>
#include <hswidget.h>
#include <hsdataobserver.h>
#include <hsexception.h>
#include <stdio.h>
#include "hsbridge.h"

static const char KTemplate[] = "wideimage";
static const char KWidgetName[] = "RetroYTM";
static const char KWidgetId[] = "0xE7A3D5B7_1";

class Observer : public Hs::IHsDataObserver
    {
public:
    hs_event_cb iCb;
    hs_item_cb iItemCb;
    void* iCtx;
    void handleEvent(std::string, Hs::IHsDataObserver::EEvent aEvent)
        {
        if (iCb) iCb((int)aEvent, iCtx);
        }
    void handleItemEvent(std::string, std::string aItem, Hs::IHsDataObserver::EItemEvent aEvent)
        {
        if (iItemCb) iItemCb(aItem.c_str(), (int)aEvent, iCtx);
        }
    };

static Observer* gObs = 0;
static Hs::HsWidgetPublisher* gPub = 0;
static Hs::HsWidget* gWidget = 0;

extern "C" int hs_init(hs_event_cb aCb, hs_item_cb aItemCb, void* aCtx)
    {
    try
        {
        gObs = new Observer;
        if (!gObs) return -1;
        gObs->iCb = aCb;
        gObs->iItemCb = aItemCb;
        gObs->iCtx = aCtx;
        gPub = new Hs::HsWidgetPublisher(gObs);
        }
    catch (...)
        {
        hs_log("bridge: publisher threw");
        gPub = 0;
        }
    return gPub ? 0 : -2;
    }

// Created once per process and kept: getHsWidget/createHsWidget throw when the widget is
// missing/present, and exceptions from the Belle libraries do not unwind through GCCE-built code.
extern "C" int hs_publish_image(const char* aPath)
    {
    if (!gPub) return -1;
    try
        {
        if (!gWidget) gWidget = &gPub->createHsWidget(KTemplate, KWidgetName, KWidgetId);
        gWidget->setItem("image1", std::string(aPath));
        gPub->publishHsWidget(*gWidget);
        return 0;
        }
    catch (Hs::HsException& e)
        {
        char b[96];
        sprintf(b, "publish: HsException %d (normal until the widget is on the homescreen)", e.getReason());
        hs_log(b);
        }
    catch (...)
        {
        hs_log("bridge: other exception");
        }
    return -3;
    }

extern "C" void hs_close()
    {
    delete gPub;
    gPub = 0;
    gWidget = 0;
    delete gObs;
    gObs = 0;
    }
