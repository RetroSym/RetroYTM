#!/bin/sh
# Builds rytmptest.exe (gcce urel) for FP1 (S60 3.1 toolchain) and FP2 (S60 3.2 SDK) and packs dist/RytmPTest.sis.
set -e
cd "$(dirname "$0")"
HERE=$(pwd)
APP=$(cd ../../symbian && pwd)
NOKIA=$(cd ../../../.. && pwd)
SDK=${SDK:-$NOKIA/symbian-sdk}
TC=${TC:-$NOKIA/symbian-s60v3-toolchain}
TOOLS=${TOOLS:-$NOKIA/retrosend/tools}
PY=${PY:-$TOOLS/mamba/py27/bin/python2}
ENS=${ENS:-$TOOLS/ensymble/src/ensymble.py}

build_with() {   # label epocroot pathprefix
  label=$1
  rm -rf "build/$label"; mkdir -p "build/$label/src"
  cp -r group "build/$label/"
  cp src/*.cpp "build/$label/src/"
  cp "$APP"/player.h "$APP"/player.cpp "$APP"/player_io.h "$APP"/queue.h "$APP"/queue.cpp \
     "$APP"/cache.h "$APP"/cache.cpp "$APP"/volkeys.h "$APP"/volkeys.cpp "$APP"/../core/holdkey.h "$APP"/log.h \
     "$APP"/soundfx.h "$APP"/soundfx.cpp "$APP"/../core/eq.h "$APP"/../core/eq.cpp "build/$label/src/"
  (
    export EPOCROOT=$2
    export PATH=$3:$PATH
    cd "build/$label/group"
    flock /tmp/symbian-build.lock sh -c 'bldmake bldfiles >../build.log 2>&1 && abld build gcce urel >>../build.log 2>&1'
  ) || true
  rel="$2epoc32/release/gcce/urel"
  if grep -qE "\*\*\*|error:|Error:|undefined reference" "build/$label/build.log" || [ ! -f "$rel/rytmptest.exe" ]; then
    echo "$label build failed:"; grep -E "\*\*\*|error|Error|undefined" "build/$label/build.log" | head -60; exit 1
  fi
  mkdir -p "build/$label/out"
  cp "$rel/rytmptest.exe" "build/$label/out/"
  echo "$label: $(ls -l build/$label/out/rytmptest.exe | awk '{print $5}') bytes"
}
build_with fp1 "$TC/s60_31/" "$TC/gnupoc-bin:$TC/csl-gcc/bin"
build_with fp2 "$SDK/s60_32/" "$SDK/gnupoc-bin:$SDK/csl-gcc/bin"

mkdir -p cert
if [ ! -f cert/key.pem ]; then
  openssl req -x509 -newkey rsa:1024 -sha1 -nodes -not_before 20080101000000Z -not_after 20371231000000Z \
    -subj "/CN=RytmPTest/O=RytmPTest" -keyout cert/key.pem -out cert/cert.pem 2>/dev/null
  openssl rsa -in cert/key.pem -traditional -out cert/key.pem 2>/dev/null
fi
rm -rf build/sis && mkdir -p build/sis/sys/bin
cp build/fp1/out/rytmptest.exe build/sis/sys/bin/
mkdir -p dist
"$PY" "$ENS" simplesis --uid=0xE7A3D507 --version=0.1.0 --caption="RytmPTest" --vendor="RetroYTM" \
  --cert=cert/cert.pem --privkey=cert/key.pem build/sis dist/RytmPTest.sis </dev/null >build/simplesis.log 2>&1 || { cat build/simplesis.log; exit 1; }
ls -la dist
