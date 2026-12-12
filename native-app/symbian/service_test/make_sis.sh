#!/bin/sh
# dist/svctest.sis (installs to C:). Run ./build.sh first. Cert: reused from the net test.
set -e
cd "$(dirname "$0")"
NOKIA=${NOKIA:-/home/manoja/Dev/symbian}
PY=$NOKIA/retrosend/tools/mamba/py27/bin/python2
ENS=$NOKIA/retrosend/tools/ensymble/src/ensymble.py
C=$NOKIA/retrokeys/camkey/cert
rm -rf build/sis; mkdir -p build/sis/sys/bin dist
cp build/out/svctest.exe build/sis/sys/bin/
"$PY" "$ENS" simplesis --uid=0xE7A3D508 --version=0.1.0 --caption="YTM service test" --vendor="RetroYTM" \
  --cert=$C/cert.pem --privkey=$C/key.pem build/sis dist/svctest.sis </dev/null
ls -l dist/svctest.sis
