#include "../core/uistyle.h"
#include "check.h"
#include <string.h>
using namespace yt;
static int Of(const char* t) { return UiStyleOf(t, (int)strlen(t)); }
int main() {
    // missing: a new install, and settings.txt of 0.4.47 and older
    CHECK(Of("") == StyleAsk);
    CHECK(Of("volume=5\nstatus_bar=1\nmusic_dir=E:\\Music\\\n") == StyleAsk);
    // valid
    CHECK(Of("volume=5\nui_style=modern\nregion=0\n") == StyleModern);
    CHECK(Of("ui_style=classic\r\nregion=0\r\n") == StyleClassic);
    CHECK(Of("region=0\nui_style=classic") == StyleClassic);
    // invalid: asked again
    CHECK(Of("ui_style=\n") == StyleAsk);
    CHECK(Of("ui_style=1\n") == StyleAsk);
    CHECK(Of("ui_style=classical\n") == StyleAsk);
    CHECK(Of("ui_style=Modern\n") == StyleAsk);
    CHECK(Of("x_ui_style=modern\n") == StyleAsk);
    CHECK(Of("music_dir=E:\\ui_style=modern\\\n") == StyleAsk);
    // what is written is read back; nothing is written before a pick
    CHECK(UiStyleName(StyleAsk) == 0);
    for (int s = StyleModern; s <= StyleClassic; s++) {
        char b[40] = "ui_style=";
        strcat(b, UiStyleName(s));
        CHECK(Of(b) == s);
    }
    TEST_DONE("uistyle");
}
