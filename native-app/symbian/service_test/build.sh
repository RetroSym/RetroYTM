#!/bin/sh
# Builds svctest.exe (gcce urel, S60 3.2 SDK = the 808 target; TC/ROOT as nettest). Output: build/out/svctest.exe
set -e
cd "$(dirname "$0")"
HERE=$(pwd)
APP=$(cd ../.. && pwd)
NOKIA=${NOKIA:-/home/manoja/Dev/symbian}
TC=${TC:-$NOKIA/symbian-s60v3-toolchain}
ROOT=${ROOT:-$TC/s60_32/}
rm -rf build; mkdir -p build/w/src build/w/group build/out
cp group/* build/w/group/
cp src/*.cpp build/w/src/
cp "$APP"/symbian/*.h "$APP"/symbian/*.cpp build/w/src/ 2>/dev/null || true
rm -f build/w/src/ui*.h build/w/src/ui*.cpp build/w/src/app*.h build/w/src/app*.cpp
cp "$APP"/core/*.h "$APP"/core/*.cpp build/w/src/
cp "$NOKIA/retrotls/core/rtls.h" build/w/src/
cd build/w/group
(
  export EPOCROOT=$ROOT
  export PATH=$TC/gnupoc-bin:$TC/csl-gcc/bin:$PATH
  flock /tmp/symbian-build.lock sh -c 'bldmake bldfiles && abld build gcce urel'
) >"$HERE/build/build.log" 2>&1 || true
cd "$HERE"
if grep -qE "\*\*\*|error:|Error:|undefined reference" build/build.log || [ ! -f "${ROOT}epoc32/release/gcce/urel/svctest.exe" ]; then
  echo "build failed:"; grep -E "\*\*\*|error|Error|undefined" build/build.log | head -60; exit 1
fi
cp "${ROOT}epoc32/release/gcce/urel/svctest.exe" build/out/
ls -l build/out/svctest.exe
