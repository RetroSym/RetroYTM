#!/bin/sh
# Builds RetroYTM native (retroytmn.exe, S60 3.2 SDK, gcce urel) and packs
# dist/RetroYTMn.sis (self-signed, ensymble simplesis, like retrokeys/camkey).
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
cp -r group symbian core data "$B/"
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
)
(
  export EPOCROOT
  export PATH=$SDK/gnupoc-bin:$SDK/csl-gcc/bin:$PATH
  cd "$B/group"
  flock /tmp/symbian-build.lock sh -c 'bldmake bldfiles && abld build -k gcce urel' >../build.log 2>&1
) || true
rel="${EPOCROOT}epoc32/release/gcce/urel"; z="${EPOCROOT}epoc32/data/z"
if grep -qE "\*\*\*|error:|Error:|undefined reference" "$B/build.log" || [ ! -f "$rel/retroytmn.exe" ]; then
  echo "build failed:"; grep -E "\*\*\*|error|Error|undefined" "$B/build.log" | head -60; exit 1
fi
mkdir -p "$B/out"
"$SDK/csl-gcc/bin/mifconv" "$B/out/retroytmn_aif.mif" /c32 gfx/retroytmn.svg >"$B/mifconv.log" 2>&1 || { cat "$B/mifconv.log"; exit 1; }
cp "$rel/retroytmn.exe" "$z/resource/apps/retroytmn.rsc" "$z/private/10003a3f/import/apps/retroytmn_reg.rsc" "$B/out/"
echo "retroytmn.exe: $(wc -c <"$B/out/retroytmn.exe") bytes"
sh ./pack_sis.sh "$VERSION"
