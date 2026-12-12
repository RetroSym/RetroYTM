// ui_log: E:\retroytmn_log.txt (C:\data\ when there is no card) + a microsecond clock.
#ifndef UI_LOG_H
#define UI_LOG_H
#include <e32base.h>

void UiLogOpen();
void UiLogClose();
void UiLog(TRefByValue<const TDesC> aFmt, ...);
// monotonic microseconds from the fast counter (wraps handled)
TInt64 UiNowUs();
#endif
