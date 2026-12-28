#!/bin/sh
# Builds classictest.exe against the Belle SDK (gcce urel) and packs dist/ClassicTest.sis (self-signed).
set -e
cd "$(dirname "$0")"
NOKIA=${NOKIA:-$(cd ../../../.. && pwd)}
. "$NOKIA/symbian-s60v3-toolchain/env-belle.sh"
TOOLS=${TOOLS:-$NOKIA/retrosend/tools}
E=${EPOCROOT}epoc32; B=build
rm -f "$E/release/gcce/urel/classictest.exe"
rm -rf "$B"; mkdir -p "$B/w" dist cert
cp -r group src data "$B/w/"
python3 ../../belle_case.py "$E/include" "$B/w/inc"
( cd "$B/w/group"
  flock /tmp/symbian-build.lock sh -c 'bldmake bldfiles && abld build -k gcce urel' >../../build.log 2>&1 ) || true
if grep -qE "\*\*\*|error:|Error:|undefined reference" "$B/build.log" || [ ! -f "$E/release/gcce/urel/classictest.exe" ]; then
  echo "build failed:"; grep -E "error|undefined" "$B/build.log" | grep -v "\*\*\*" | sed "s#/home[^ ]*/##" | head -25; exit 1
fi
if [ ! -f cert/key.pem ]; then
  openssl req -x509 -newkey rsa:1024 -sha1 -nodes -not_before 20080101000000Z -not_after 20371231000000Z \
    -subj "/CN=ClassicTest/O=RetroYTM" -keyout cert/key.pem -out cert/cert.pem 2>/dev/null
  openssl rsa -in cert/key.pem -traditional -out cert/key.pem 2>/dev/null
fi
S=$B/sis; mkdir -p "$S/sys/bin" "$S/resource/apps" "$S/private/10003a3f/import/apps"
cp "$E/release/gcce/urel/classictest.exe" "$S/sys/bin/"
cp "$E/data/z/resource/apps/classictest.rsc" "$S/resource/apps/"
cp "$E/data/z/private/10003a3f/import/apps/classictest_reg.rsc" "$S/private/10003a3f/import/apps/"
"$TOOLS/mamba/py27/bin/python2" "$TOOLS/ensymble/src/ensymble.py" simplesis --uid=0xE7A3D524 --version=${1:-0.1.0} \
  --caption="Classic test" --vendor="RetroYTM" --cert=cert/cert.pem --privkey=cert/key.pem "$S" dist/ClassicTest.sis \
  </dev/null >"$B/simplesis.log" 2>&1 || { cat "$B/simplesis.log"; exit 1; }
ls -l "$E/release/gcce/urel/classictest.exe" dist/ClassicTest.sis
