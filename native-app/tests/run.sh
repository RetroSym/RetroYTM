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
    lang) echo "../core/lang.cpp ../core/id3.cpp ../core/json.cpp" ;;
    aprobe) echo "../core/aprobe.cpp ../core/flac.cpp" ;;
    mp4) echo "../core/mp4.cpp ../core/json.cpp" ;;
    vmap) echo "../core/vmap.cpp ../core/json.cpp" ;;
    hls|id3) echo "../core/$1.cpp ../core/json.cpp" ;;   # json.cpp defines yt::Str::npos (own containers)
    mp3dec) echo "../core/mp3dec.cpp ../core/flac.cpp $OUT/mp3impl.o" ;;   # minimp3 is C: built with gcc below
    vorbisdec) echo "../core/vorbisdec.cpp ../core/flac.cpp $OUT/vorbisimpl.o" ;;   # stb_vorbis is C
    opusdec) echo "../core/opusdec.cpp ../core/vorbisdec.cpp ../core/flac.cpp $OUT/vorbisimpl.o $OUT/libopus.a" ;;   # libopus is C
    gfx) echo "-Isymbian_mock ../core/aa.cpp ../symbian/ui_gfx.cpp" ;;   # painter on a mock Symbian gc
    holdkey) echo "" ;;   # header only (core/holdkey.h)
    multipress) echo "" ;;   # header only
    storyboard) echo "../core/ytv.cpp ../core/ytm.cpp ../core/json.cpp" ;;
    lrc) echo "../core/lrc.cpp ../core/ytm.cpp ../core/json.cpp" ;;
    m3u) echo "../core/m3u.cpp" ;;
    karaoke) echo "../core/karaoke.cpp" ;;
    peq) echo "../core/peq.cpp ../core/eq.cpp" ;;
    level) echo "../core/id3.cpp ../core/flac.cpp ../core/json.cpp" ;;   # level.h is header only; tags from id3 / flac
    *) echo "../core/$1.cpp" ;;
  esac
}
build_opus() {   # fixed-point decoder-only libopus, the same defines as build.sh
  rm -rf "$OUT/opus"; mkdir -p "$OUT/opus"
  for c in ../core/opus/src/*.c ../core/opus/celt/*.c ../core/opus/silk/*.c; do
    gcc -std=gnu89 -O2 $OPUS_DEFS -I../core/opus/include -I../core/opus/celt -I../core/opus/silk \
      -c "$c" -o "$OUT/opus/$(basename "$c" .c).o" || return 1
  done
  rm -f "$OUT/libopus.a"; ar rcs "$OUT/libopus.a" "$OUT"/opus/*.o
}
OPUS_DEFS="-DOPUS_BUILD -DFIXED_POINT -DDISABLE_FLOAT_API -DNONTHREADSAFE_PSEUDOSTACK"
fail=0
for t in test_*.cpp; do
  m=${t#test_}; m=${m%.cpp}
  [ -n "$1" ] && [ "$1" != "$m" ] && continue
  case "$m" in vorbisdec|opusdec) gcc -std=gnu99 -O1 -c ../core/vorbis/vorbis_impl.c -I../core/vorbis -o "$OUT/vorbisimpl.o" ;; esac
  [ "$m" = opusdec ] && build_opus
  [ "$m" = mp3dec ] && gcc -std=gnu99 -O1 -c ../core/mp3/minimp3_impl.c -I../core -I../core/mp3 -o "$OUT/mp3impl.o"
  if ! $CXX $FLAGS "$t" $(core_for "$m") -o "$OUT/$m" 2>"$OUT/$m.log"; then
    echo "BUILD FAIL $m"; cat "$OUT/$m.log"; fail=1; continue
  fi
  [ -s "$OUT/$m.log" ] && { echo "warnings in $m:"; cat "$OUT/$m.log"; }
  "$OUT/$m" || fail=1
done
exit $fail
