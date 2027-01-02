// C interface to the Belle homescreen publisher, so widget_main.cpp never includes Open C++ headers
// (they clash with the FP2 base headers). From RetroSym/belle-hswidget-gcce (MIT), with item events.
#ifndef HSBRIDGE_H
#define HSBRIDGE_H
extern "C" {
typedef void (*hs_event_cb)(int aEvent, void* aCtx);                       // Hs::IHsDataObserver::EEvent
typedef void (*hs_item_cb)(const char* aItem, int aEvent, void* aCtx);     // EItemEvent on an item
int hs_init(hs_event_cb aCb, hs_item_cb aItemCb, void* aCtx);   // 0 on success
int hs_publish_image(const char* aPath);                        // 0 on success
void hs_close();
void hs_log(const char* aText);                                 // defined in widget_main.cpp
}
#endif
