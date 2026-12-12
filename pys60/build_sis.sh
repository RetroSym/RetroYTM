#!/bin/sh
# Builds dist/RetroYTM.sis: the app for Python for S60 2.0 (runtime package
# 0x20022EE8, Python 2.5; Nokia 808 and other touch phones). App only: the
# PyS60 2.0 runtime is a separate install and is never bundled. Includes
# kf_retrotls.pyd (HTTPS) from ../../retrotls (build it there with
# ./build.sh pyd).
set -e
cd "$(dirname "$0")"
HERE=$(pwd)
NOKIA=$(cd ../.. && pwd)
PY=$NOKIA/retrosend/tools/mamba/py27/bin/python2
T=${PYS60_20:-$NOKIA/symbian-s60v3-toolchain/pys60-2.0.0}
UID_APP=0xE7A3D501
VERSION=$(sed -n "s/^VERSION = u'\([0-9.]*\)'.*/\1/p" appcore.py)
[ -n "$VERSION" ] || { echo "VERSION not found in appcore.py" >&2; exit 1; }
PYD=${PYD:-$NOKIA/retrotls/build/py25/out/kf_retrotls.pyd}
[ -f "$PYD" ] || { echo "no $PYD: run ../../retrotls/build.sh pyd" >&2; exit 1; }

sh tests/run.sh >/dev/null

mkdir -p build dist cert
if [ ! -f cert/key.pem ]; then
  openssl req -x509 -newkey rsa:1024 -sha1 -nodes -not_before 20080101000000Z \
    -not_after 20371231000000Z -subj "/CN=RetroYTM/O=RetroYTM" \
    -keyout cert/key.pem -out cert/cert.pem 2>/dev/null
  openssl rsa -in cert/key.pem -traditional -out cert/key.pem 2>/dev/null
fi
rm -rf build/app
mkdir -p build/app/extras/sys/bin
for f in default.py retroytm.py appcore.py ui.py player.py net.py ytm.py rjson.py adts.py store.py scrobble.py auth.py localmusic.py translit.py; do
  cp $f build/app/
done
cp "$PYD" build/app/extras/sys/bin/kf_retrotls.pyd
RV=${RV:-$NOKIA/retroytm/native/build/out/kf_retrovol.pyd}
[ -f "$RV" ] || { echo "no $RV: run native/build.sh" >&2; exit 1; }
cp "$RV" build/app/extras/sys/bin/kf_retrovol.pyd

ENS20=$HERE/build/ensymble20
$PY $NOKIA/symbiolink/scripts/ensymble20.py $T/src/src/tools/py2sis/ensymble \
  $T/packager/PythonForS60 $ENS20 >/dev/null
OUT=$HERE/dist/RetroYTM.sis
# user-grantable capabilities only (self-signed); heap up to 24 MB for images
(cd $ENS20 && $PY ensymble.py py2sis --uid=$UID_APP --appname=RetroYTM \
  --version=$VERSION --caption=RetroYTM --shortcaption=RetroYTM --vendor=RetroYTM \
  --icon=$HERE/icon.svg \
  --caps=LocalServices+NetworkServices+ReadUserData+WriteUserData+UserEnvironment+SwEvent \
  --heapsize=4k,24M --sourcecode --mode=pys60 --platform-uid=0x101f7961 \
  --extrasdir=extras --cert=$HERE/cert/cert.pem --privkey=$HERE/cert/key.pem \
  $HERE/build/app $OUT </dev/null)
rm -f $ENS20/debug.txt
python3 $NOKIA/retrotls/tools/check_sis_platform.py $OUT
ls -l $OUT
