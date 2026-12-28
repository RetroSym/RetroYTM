#!/bin/sh
# Builds retroytmcl.dll + .rsc with the Belle SDK into build/fp2/out (called by ../build.sh).
set -e
cd "$(dirname "$0")/.."
NOKIA=$(cd ../.. && pwd)
. "$NOKIA/symbian-s60v3-toolchain/env-belle.sh"
E=${EPOCROOT}epoc32; B=build/classic
rm -f "$E/release/gcce/urel/retroytmcl.dll" "$E/data/z/resource/retroytmcl.rsc"
rm -rf "$B"; mkdir -p "$B" build/fp2/out
cp -r classic symbian core eabi "$B/"; cp -r classic/group "$B/group"; rm -rf "$B/symbian/service_test"
python3 belle_case.py "$E/include" "$B/inc" >/dev/null
( cd "$B/group"
  flock /tmp/symbian-build.lock sh -c 'bldmake bldfiles && abld build -k gcce urel' >../../classic.log 2>&1 ) || true
if grep -qE "\*\*\*|error:|Error:|undefined reference" build/classic.log || [ ! -f "$E/release/gcce/urel/retroytmcl.dll" ]; then
  echo "classic build failed:"; grep -E "error|undefined" build/classic.log | grep -v "\*\*\*" | sed "s#/home[^ ]*/##" | head -25; exit 1
fi
cp "$E/release/gcce/urel/retroytmcl.dll" "$E/data/z/resource/retroytmcl.rsc" build/fp2/out/
echo "retroytmcl.dll: $(wc -c <build/fp2/out/retroytmcl.dll) bytes"
