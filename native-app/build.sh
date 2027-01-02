#!/bin/sh
# Builds RetroYTM native (retroytmn.exe, S60 3.2 SDK, gcce urel) and packs
# dist/RetroYTM.sis (self-signed, ensymble simplesis, like retrokeys/camkey).
# Every bldmake/abld run holds /tmp/symbian-build.lock (one toolchain, 7.5 GB RAM).
set -e
cd "$(dirname "$0")"
NOKIA=$(cd ../.. && pwd)
SDK=${SDK:-$NOKIA/symbian-sdk}
TOOLS=${TOOLS:-$NOKIA/retrosend/tools}
PY=${PY:-$TOOLS/mamba/py27/bin/python2}
ENS=${ENS:-$TOOLS/ensymble/src/ensymble.py}
VERSION=$(sed -n 's/^#define RYTMN_VERSION "\([0-9.]*\)".*/\1/p' symbian/app.hrh)
echo "RetroYTM native $VERSION"

B=build/fp2
rm -rf "$B"; mkdir -p "$B"
cp -r group symbian core data gpu eabi "$B/"
# OpenGL ES 2.0 / sensor headers and link libraries of the Belle SDK, for retroytmgl.dll
# (the 3.2 SDK lacks them; the libraries are added under new names, nothing there is replaced)
BELLE=${BELLE:-$NOKIA/symbian-s60v3-toolchain/belle_sdk/epoc32}
mkdir -p "$B/gl"
cp -r "$BELLE/include/egl" "$B/gl/EGL"
cp -r "$BELLE/include/gles2" "$B/gl/GLES2"
if [ -d "$BELLE/include/khr" ]; then cp -r "$BELLE/include/khr" "$B/gl/KHR"; fi
cp "$BELLE"/include/khronos_types.h "$BELLE"/include/sensrv*.h "$B/gl/"
for l in libegl:libegl libGLESv2:libglesv2 sensrvclient:sensrvclient sensrvutil:sensrvutil; do
  for v in "" "{000a0000}"; do
    d="$SDK/s60_32/epoc32/release/armv5/lib/${l#*:}$v.dso"
    [ -f "$d" ] || cp "$BELLE/release/armv5/lib/${l%:*}$v.dso" "$d"
  done
done
rm -f "$SDK/s60_32/epoc32/release/gcce/urel/retroytmn.exe" "$SDK/s60_32/epoc32/release/gcce/urel/retroytmgl.dll"
rm -rf "$B/symbian/service_test"
cp "$NOKIA/retrotls/core/rtls.h" "$B/symbian/"
EPOCROOT=$SDK/s60_32/
# minimp3 with the hardware FPU (VFP, softfp ABI): C compiled directly, linked as mp3vfp.lib
(
  export PATH=$SDK/csl-gcc/bin:$PATH
  gccinc=$(dirname "$(arm-none-symbianelf-gcc -print-libgcc-file-name)")/include
  vo="$B/vfp"; mkdir -p "$vo"
  arm-none-symbianelf-gcc -std=gnu99 -O3 -fno-unit-at-a-time -mcpu=arm1136jf-s -mfpu=vfp -mfloat-abi=softfp \
    -pipe -Wall -nostdinc -include "$EPOCROOT/epoc32/include/gcce/gcce.h" -I"$EPOCROOT/epoc32/include" -I"$EPOCROOT/epoc32/include/stdapis" -I"$gccinc" -Icore/mp3 -DNDEBUG \
    -D__SYMBIAN32__ -D__GCCE__ -D__EPOC32__ -D__MARM__ -D__EABI__ -D__MARM_ARMV5__ \
    -c core/mp3/minimp3_vfp.c -o "$vo/minimp3_vfp.o"
  arm-none-symbianelf-ar rcs "${EPOCROOT}epoc32/release/armv5/urel/mp3vfp.lib" "$vo/minimp3_vfp.o"
  # libopus decoder (BSD-3, core/opus): fixed point, no float API, no asm, scratch on a heap pseudo-stack
  # (never alloca / VLAs on the 64 KB thread stack); own include paths, so its main.h / debug.h / config
  # stay out of the app's USERINCLUDE. Linked as opusdec.lib.
  oo="$B/opus"; mkdir -p "$oo"
  for c in core/opus/src/*.c core/opus/celt/*.c core/opus/silk/*.c; do
    arm-none-symbianelf-gcc -std=gnu89 -O2 -fno-unit-at-a-time -march=armv5te -mtune=arm1136j-s -msoft-float \
      -pipe -Wall -nostdinc -include "$EPOCROOT/epoc32/include/gcce/gcce.h" -I"$EPOCROOT/epoc32/include" -I"$EPOCROOT/epoc32/include/stdapis" -I"$gccinc" \
      -Icore/opus/include -Icore/opus/celt -Icore/opus/silk -DNDEBUG -DOPUS_BUILD -DFIXED_POINT -DDISABLE_FLOAT_API -DNONTHREADSAFE_PSEUDOSTACK \
      -D__SYMBIAN32__ -D__GCCE__ -D__EPOC32__ -D__MARM__ -D__EABI__ -D__MARM_ARMV5__ \
      -c "$c" -o "$oo/$(basename "$c" .c).o" 2>>"$oo/warn.log"
  done
  rm -f "${EPOCROOT}epoc32/release/armv5/urel/opusdec.lib"
  arm-none-symbianelf-ar rcs "${EPOCROOT}epoc32/release/armv5/urel/opusdec.lib" "$oo"/*.o
)
(
  export EPOCROOT
  export PATH=$SDK/gnupoc-bin:$SDK/csl-gcc/bin:$PATH
  cd "$B/group"
  flock /tmp/symbian-build.lock sh -c 'bldmake bldfiles && abld build -k gcce urel' >../build.log 2>&1
) || true
rel="${EPOCROOT}epoc32/release/gcce/urel"; z="${EPOCROOT}epoc32/data/z"
if grep -v "Unhandled parameter ignorenoncallable" "$B/build.log" | grep -qE "\*\*\*|error:|Error:|undefined reference" || [ ! -f "$rel/retroytmn.exe" ] || [ ! -f "$rel/retroytmgl.dll" ]; then
  echo "build failed:"; grep -E "\*\*\*|error|Error|undefined" "$B/build.log" | head -60; exit 1
fi
mkdir -p "$B/out"
"$SDK/csl-gcc/bin/mifconv" "$B/out/retroytmn_aif.mif" /c32 gfx/retroytmn.svg >"$B/mifconv.log" 2>&1 || { cat "$B/mifconv.log"; exit 1; }
cp "$rel/retroytmn.exe" "$rel/retroytmgl.dll" "$z/resource/apps/retroytmn.rsc" "$z/private/10003a3f/import/apps/retroytmn_reg.rsc" "$B/out/"
echo "retroytmn.exe: $(wc -c <"$B/out/retroytmn.exe") bytes, retroytmgl.dll: $(wc -c <"$B/out/retroytmgl.dll") bytes"
# the interface chooser's previews, and the Symbian Classic interface (Belle SDK)
PATH="$SDK/gnupoc-bin:$PATH" EPOCROOT="$EPOCROOT" bmconv "$B/out/retroytmn_style.mbm" /c24gfx/style/modern.bmp /c24gfx/style/classic.bmp >"$B/bmconv.log" 2>&1 || { cat "$B/bmconv.log"; exit 1; }
sh classic/build.sh
sh widget/build.sh       # the home screen widget's helper (skipped without the Belle publisher files)
sh ./pack_sis.sh "$VERSION"
