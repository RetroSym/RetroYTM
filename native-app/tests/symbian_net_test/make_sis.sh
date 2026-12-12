#!/bin/sh
# nettest.sis (installs to C:, run "nettest" from the install, or launch via symdb). Run ./build.sh first.
set -e
cd "$(dirname "$0")"
NOKIA=${NOKIA:-/home/manoja/Dev/symbian}
PY=$NOKIA/retrosend/tools/mamba/py27/bin/python2
ENS=$NOKIA/retrosend/tools/ensymble/src/ensymble.py
C=$NOKIA/retrokeys/camkey/cert
rm -rf build/sis; mkdir -p build/sis/sys/bin dist
cp build/out/nettest.exe build/sis/sys/bin/
"$PY" "$ENS" simplesis --uid=0xE7A3D506 --version=0.1.0 --caption="YTM net test" --vendor="RetroYTM" \
  --cert=$C/cert.pem --privkey=$C/key.pem build/sis dist/nettest.sis </dev/null
ls -l dist/nettest.sis
