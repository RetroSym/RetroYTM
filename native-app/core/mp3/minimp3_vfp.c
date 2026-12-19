/* minimp3 built a second time with the ARM11 hardware FPU (VFP, softfp ABI) for the
 * Nokia 808. The names are changed so the soft-float copy (minimp3_impl.c) can stay
 * as the fallback. build.sh compiles this with arm-none-symbianelf-gcc into mp3vfp.lib. */
#define mp3dec_init mp3dec_init_vfp
#define mp3dec_decode_frame mp3dec_decode_frame_vfp
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

/* Runs in a throw-away thread: if user-mode VFP is off the first instruction panics
 * the thread and the caller falls back to the soft-float decoder. */
int mp3_vfp_probe(void)
{
    volatile float a = 3.0f, b = 0.5f;
    float c = a * b + 0.25f;
    return c > 1.74f && c < 1.76f;
}
