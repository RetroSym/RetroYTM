#!/bin/sh
# Compiles nettest.exe for gcce urel (S60 3.2 SDK with PyS60 2.0 plug-in = the 808 target).
# Needs retrotls/build.sh core already run (rtlscore.lib + bearssl.lib in the SDK).
# Output: build/out/nettest.exe. Use TC=.../symbian-s60v3-toolchain s60_32 (default) or SDKROOT=s60_31.
set -e
cd "$(dirname "$0")"
HERE=$(pwd)
NOKIA=${NOKIA:-/home/manoja/Dev/symbian}
TC=${TC:-$NOKIA/symbian-s60v3-toolchain}
ROOT=${ROOT:-$TC/s60_32/}
rm -rf build; mkdir -p build/w build/out
# copy so abld's per-SDK files stay out of the tree; keep the relative layout
mkdir -p build/w/native-app/tests/symbian_net_test build/w/native-app/symbian build/w/native-app/retrotls_core
cp -r group src build/w/native-app/tests/symbian_net_test/
cp ../../symbian/net.cpp ../../symbian/net.h ../../symbian/log.h build/w/native-app/symbian/
cp "$NOKIA/retrotls/core/rtls.h" build/w/native-app/retrotls_core/
cd build/w/native-app/tests/symbian_net_test/group
(
  export EPOCROOT=$ROOT
  export PATH=$TC/gnupoc-bin:$TC/csl-gcc/bin:$PATH
  flock /tmp/symbian-build.lock sh -c 'bldmake bldfiles && abld build gcce urel'
) >"$HERE/build/build.log" 2>&1 || true
cd "$HERE"
if grep -qE "\*\*\*|error:|Error:|undefined reference" build/build.log || [ ! -f "${ROOT}epoc32/release/gcce/urel/nettest.exe" ]; then
  echo "build failed:"; grep -E "\*\*\*|error|Error|undefined" build/build.log | head -40; exit 1
fi
cp "${ROOT}epoc32/release/gcce/urel/nettest.exe" build/out/
grep -c warning build/build.log || true
ls -l build/out/nettest.exe
