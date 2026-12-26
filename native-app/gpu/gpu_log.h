// GpuLogF: a line in the app's log
#ifndef GPU_LOG_H
#define GPU_LOG_H
#include "gpu_if.h"
void GpuLogF(MGpuHost& aHost, TRefByValue<const TDesC> aFmt, ...);
#endif
