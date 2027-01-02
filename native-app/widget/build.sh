#!/bin/sh
# Builds retroytmw.exe (the home screen widget's helper) into ../build/fp2/out (called by ../build.sh).
# Needs the Belle publisher files in the FP2 SDK (epoc32/include/belle/, hswidgetpublisher.dso,
# libstdcpp.dso): sh setup-belle.sh from https://github.com/RetroSym/belle-hswidget-gcce, as for
# RetroBattery. Without them the widget is skipped and RetroYTM builds and runs as before.
set -e
cd "$(dirname "$0")/.."
NOKIA=$(cd ../.. && pwd)
SDK=${SDK:-$NOKIA/symbian-sdk}
E=$SDK/s60_32/epoc32
if [ ! -f "$E/include/belle/mw/hswidgetpublisher.h" ] || [ ! -f "$E/release/armv5/lib/libstdcpp.dso" ]; then
  echo "widget skipped: the Belle publisher files are not in the SDK (see widget/build.sh)"; exit 0
fi
export EPOCROOT=$SDK/s60_32/
export PATH=$SDK/gnupoc-bin:$SDK/csl-gcc/bin:$PATH
B=build/widget
rm -rf "$B"; mkdir -p "$B" build/fp2/out
cp -r widget/src widget/group widget/data widget/compat "$B/"
rm -f "$E/release/gcce/urel/retroytmw.exe"
( cd "$B/group"
  flock /tmp/symbian-build.lock sh -c 'bldmake bldfiles && abld build -k gcce urel' >../../widget.log 2>&1 ) || true
if [ ! -f "$E/release/gcce/urel/retroytmw.exe" ]; then
  echo "widget build failed:"; grep -E "error|undefined" build/widget.log | sed "s#/home[^ ]*/##" | head -25; exit 1
fi
cp "$E/release/gcce/urel/retroytmw.exe" "$E/data/z/private/10003a3f/apps/retroytmw_reg.rsc" build/fp2/out/
echo "retroytmw.exe: $(wc -c <build/fp2/out/retroytmw.exe) bytes"
