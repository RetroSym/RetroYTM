/* stb_vorbis (public domain / MIT, see COPYING) compiled as C: the rest of the app is C++98.
   No stdio, no push-data API; temporary memory comes from the caller's buffer (the Symbian
   thread stack is only 64 KB, so alloca must never be used for the big per-frame arrays). */
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#define STB_VORBIS_MAX_CHANNELS 2
#ifndef alloca
#define alloca __builtin_alloca
#endif
#include "stb_vorbis.c"
