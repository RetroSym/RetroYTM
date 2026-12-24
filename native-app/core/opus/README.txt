libopus v1.5.2 (https://github.com/xiph/opus, BSD-3, see COPYING), unmodified files:
the fixed-point decoder subset only (src/opus.c, src/opus_decoder.c, celt, silk; no encoder, float API, asm or DNN).
Built by native-app/build.sh as opusdec.lib with OPUS_BUILD FIXED_POINT DISABLE_FLOAT_API NONTHREADSAFE_PSEUDOSTACK.
