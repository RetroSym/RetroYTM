#!/bin/sh
# Builds build/out/kf_retrovol.pyd (PyS60 2.0 SDK, like retrotls_py25).
set -e
cd "$(dirname "$0")"
NOKIA=$(cd ../.. && pwd)
TC=${TC:-$NOKIA/symbian-s60v3-toolchain}
EPOC=$TC/s60_32/
rm -rf build/pyd; mkdir -p build/pyd build/out
cp -r src group eabi build/pyd/
printf 'PRJ_PLATFORMS\nGCCE\n\nPRJ_MMPFILES\nretrovol.mmp\n' > build/pyd/group/bld.inf
rm -f "$EPOC"epoc32/release/gcce/urel/kf_retrovol.pyd
(
  export EPOCROOT=$EPOC
  export PATH=$TC/gnupoc-bin:$TC/csl-gcc/bin:$PATH
  cd build/pyd/group
  bldmake bldfiles && abld build gcce urel
) > build/pyd.log 2>&1 || true
if grep -qE "\*\*\*|error:|Error:|undefined reference" build/pyd.log || [ ! -f "$EPOC"epoc32/release/gcce/urel/kf_retrovol.pyd ]; then
  grep -E "\*\*\*|error|Error|undefined" build/pyd.log | head -40; exit 1
fi
cp "$EPOC"epoc32/release/gcce/urel/kf_retrovol.pyd build/out/
echo "built $(wc -c < build/out/kf_retrovol.pyd) bytes"
