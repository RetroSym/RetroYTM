#!/bin/sh
# Builds hirescaps.exe for gcce urel with the S60 3.2 SDK (808 target) and packs
# dist/HiresCaps.sis (self-signed). UID 0xE7A3D511.
set -e
cd "$(dirname "$0")"
NOKIA=${NOKIA:-/home/manoja/nokia_n79}
SDK=${SDK:-$NOKIA/symbian-sdk}
TOOLS=${TOOLS:-$NOKIA/retrosend/tools}
PY=${PY:-$TOOLS/mamba/py27/bin/python2}
ENS=${ENS:-$TOOLS/ensymble/src/ensymble.py}

B=build
rm -rf "$B"; mkdir -p "$B/out"
cp -r group "$B/"
cp -r src "$B/"
mkdir -p "$B/w" && mv "$B/group" "$B/src" "$B/w/"

(
  export EPOCROOT=$SDK/s60_32/
  export PATH=$SDK/gnupoc-bin:$SDK/csl-gcc/bin:$PATH
  cd "$B/w/group"
  flock /tmp/symbian-build.lock sh -c 'bldmake bldfiles && abld build gcce urel' >"$PWD/../../build.log" 2>&1
) || true
rel="${SDK}/s60_32/epoc32/release/gcce/urel"
if grep -qE "\*\*\*|error:|Error:|undefined reference" "$B/build.log" || [ ! -f "$rel/hirescaps.exe" ]; then
  echo "build failed:"; grep -E "\*\*\*|error|Error|undefined" "$B/build.log" | head -60; exit 1
fi
cp "$rel/hirescaps.exe" "$B/out/"
echo "hirescaps.exe: $(wc -c <"$B/out/hirescaps.exe") bytes"

mkdir -p cert
if [ ! -f cert/key.pem ]; then
  openssl req -x509 -newkey rsa:1024 -sha1 -nodes -not_before 20080101000000Z -not_after 20371231000000Z \
    -subj "/CN=HiresCaps/O=RetroYTM" -keyout cert/key.pem -out cert/cert.pem 2>/dev/null
  openssl rsa -in cert/key.pem -traditional -out cert/key.pem 2>/dev/null
fi
S=build/sis
rm -rf "$S" && mkdir -p "$S/sys/bin" dist
cp "$B/out/hirescaps.exe" "$S/sys/bin/"
"$PY" "$ENS" simplesis --uid=0xE7A3D511 --version=0.1.0 --caption="Hires Caps" --vendor="RetroYTM" \
  --cert=cert/cert.pem --privkey=cert/key.pem "$S" dist/HiresCaps.sis </dev/null >build/simplesis.log 2>&1 \
  || { cat build/simplesis.log; exit 1; }
echo "dist/HiresCaps.sis: $(wc -c <dist/HiresCaps.sis) bytes"
