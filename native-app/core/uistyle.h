// uistyle.h: the interface picked on the first start, one line of settings.txt ("ui_style=modern").
#ifndef YT_UISTYLE_H
#define YT_UISTYLE_H
namespace yt {
enum UiStyle { StyleAsk = 0, StyleModern = 1, StyleClassic = 2 };   // StyleAsk: not picked yet
UiStyle UiStyleOf(const char* text, int len);   // the whole file; no line or an unknown value: StyleAsk
const char* UiStyleName(int style);             // "modern" / "classic", 0 for StyleAsk (no line is written)
}
#endif
