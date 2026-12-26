#!/bin/sh
# Builds flowtest.exe (S60 3.2 SDK + the GLES 2 / sensor headers and link libraries of the Belle SDK)
# and packs dist/FlowTest.sis (self-signed). UID 0xE7A3D518.
set -e
cd "$(dirname "$0")"
NOKIA=${NOKIA:-$(cd ../../../.. && pwd)}
SDK=${SDK:-$NOKIA/symbian-sdk}
BELLE=${BELLE:-$NOKIA/symbian-s60v3-toolchain/belle_sdk/epoc32}
TOOLS=${TOOLS:-$NOKIA/retrosend/tools}
PY=${PY:-$TOOLS/mamba/py27/bin/python2}
ENS=${ENS:-$TOOLS/ensymble/src/ensymble.py}
E=$SDK/s60_32/epoc32
B=build
rm -f "$E/release/gcce/urel/flowtest.exe"
rm -rf "$B"; mkdir -p "$B/w/gl" "$B/out" dist
cp -r group src data "$B/w/"
cp -r "$BELLE/include/egl" "$B/w/gl/EGL"
cp -r "$BELLE/include/gles2" "$B/w/gl/GLES2"
[ -d "$BELLE/include/khr" ] && cp -r "$BELLE/include/khr" "$B/w/gl/KHR"
cp "$BELLE"/include/khronos_types.h "$BELLE"/include/sensrv*.h "$B/w/gl/"
# link libraries the 3.2 SDK lacks (added under new names, nothing there is replaced)
for l in libegl:libegl libGLESv2:libglesv2 sensrvclient:sensrvclient sensrvutil:sensrvutil; do
  for v in "" "{000a0000}"; do
    d="$E/release/armv5/lib/${l#*:}$v.dso"
    [ -f "$d" ] || cp "$BELLE/release/armv5/lib/${l%:*}$v.dso" "$d"
  done
done
(
  export EPOCROOT=$SDK/s60_32/
  export PATH=$SDK/gnupoc-bin:$SDK/csl-gcc/bin:$PATH
  cd "$B/w/group"
  flock /tmp/symbian-build.lock sh -c 'bldmake bldfiles && abld build -k gcce urel' >../../build.log 2>&1
) || true
rel=$E/release/gcce/urel; z=$E/data/z
if grep -qE "\*\*\*|error:|Error:|undefined reference" "$B/build.log" || [ ! -f "$rel/flowtest.exe" ]; then
  echo "build failed:"; grep -E "\*\*\*|error|Error|undefined" "$B/build.log" | head -50; exit 1
fi
mkdir -p cert
if [ ! -f cert/key.pem ]; then
  openssl req -x509 -newkey rsa:1024 -sha1 -nodes -not_before 20080101000000Z -not_after 20371231000000Z \
    -subj "/CN=FlowTest/O=RetroYTM" -keyout cert/key.pem -out cert/cert.pem 2>/dev/null
  openssl rsa -in cert/key.pem -traditional -out cert/key.pem 2>/dev/null
fi
S=$B/sis
mkdir -p "$S/sys/bin" "$S/resource/apps" "$S/private/10003a3f/import/apps"
cp "$rel/flowtest.exe" "$S/sys/bin/"
cp "$z/resource/apps/flowtest.rsc" "$S/resource/apps/"
cp "$z/private/10003a3f/import/apps/flowtest_reg.rsc" "$S/private/10003a3f/import/apps/"
"$PY" "$ENS" simplesis --uid=0xE7A3D518 --version=${1:-0.1.0} --caption="Flow test" --vendor="RetroYTM" \
  --cert=cert/cert.pem --privkey=cert/key.pem "$S" dist/FlowTest.sis </dev/null >"$B/simplesis.log" 2>&1 \
  || { cat "$B/simplesis.log"; exit 1; }
echo "flowtest.exe $(wc -c <"$rel/flowtest.exe") bytes, dist/FlowTest.sis $(wc -c <dist/FlowTest.sis) bytes"
