#ifndef FLOWLOG_H
#define FLOWLOG_H
#include <e32base.h>
void FlowLog(TRefByValue<const TDesC> aFmt, ...);   // E:\flowtest-log.txt, new at each start
TInt64 NowUs();
#endif
