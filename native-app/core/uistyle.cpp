#include "uistyle.h"
#include <string.h>

namespace yt {

const char* UiStyleName(int style) {
    return style == StyleModern ? "modern" : style == StyleClassic ? "classic" : 0;
}

UiStyle UiStyleOf(const char* text, int len) {
    static const char kKey[] = "ui_style=";
    const int k = (int)sizeof(kKey) - 1;
    for (int at = 0; at < len; ) {
        int end = at;
        while (end < len && text[end] != '\n') end++;
        int stop = end;
        while (stop > at && (text[stop - 1] == '\r' || text[stop - 1] == ' ')) stop--;
        if (stop - at > k && memcmp(text + at, kKey, k) == 0)
            for (int s = StyleModern; s <= StyleClassic; s++) {
                const char* n = UiStyleName(s);
                if ((int)strlen(n) == stop - at - k && memcmp(text + at + k, n, stop - at - k) == 0) return (UiStyle)s;
            }
        at = end + 1;
    }
    return StyleAsk;
}

}
