#!/bin/sh
# Host tests: every tests/test_<module>.cpp is built with g++ -std=gnu++98 -Wall -Wextra and run.
# Each test links the core/*.cpp files it needs (see CORE_<module> below; default: core/<module>.cpp).
# Shared: other agents append their own CORE_ lines / tests, do not delete others'.
cd "$(dirname "$0")"
CXX=${CXX:-g++}
FLAGS="-std=gnu++98 -Wall -Wextra -g -O1 $YT_FLAGS"
OUT=${TMPDIR:-/tmp}/retroytm-tests
mkdir -p "$OUT"
core_for() {   # extra core sources per test
  case "$1" in
    ytm) echo "../core/json.cpp ../core/ytm.cpp" ;;
    hls|id3) echo "../core/$1.cpp ../core/json.cpp" ;;   # json.cpp defines yt::Str::npos (own containers)
    mp3dec) echo "../core/mp3dec.cpp ../core/flac.cpp $OUT/mp3impl.o" ;;   # minimp3 is C: built with gcc below
    gfx) echo "-Isymbian_mock ../core/aa.cpp ../symbian/ui_gfx.cpp" ;;   # painter on a mock Symbian gc
    hrquality) echo "../core/hrquality.cpp" ;;                      # Hi-Res streaming (core/hr*)
    hrmatch) echo "../core/hrmatch.cpp ../core/hrquality.cpp ../core/json.cpp" ;;
    hrprobe) echo "../core/hrprobe.cpp ../core/hrquality.cpp ../core/flac.cpp ../core/id3.cpp ../core/json.cpp" ;;
    hrstream) echo "../core/hrstream.cpp ../core/hrprobe.cpp ../core/hrquality.cpp ../core/flac.cpp ../core/id3.cpp ../core/json.cpp" ;;
    hrsource) echo "../core/hrsource.cpp ../core/hrmatch.cpp ../core/hrquality.cpp ../core/json.cpp" ;;
    *) echo "../core/$1.cpp" ;;
  esac
}
fail=0
for t in test_*.cpp; do
  m=${t#test_}; m=${m%.cpp}
  [ -n "$1" ] && [ "$1" != "$m" ] && continue
  [ "$m" = mp3dec ] && gcc -std=gnu99 -O1 -c ../core/mp3/minimp3_impl.c -I../core -I../core/mp3 -o "$OUT/mp3impl.o"
  if ! $CXX $FLAGS "$t" $(core_for "$m") -o "$OUT/$m" 2>"$OUT/$m.log"; then
    echo "BUILD FAIL $m"; cat "$OUT/$m.log"; fail=1; continue
  fi
  [ -s "$OUT/$m.log" ] && { echo "warnings in $m:"; cat "$OUT/$m.log"; }
  "$OUT/$m" || fail=1
done
exit $fail
