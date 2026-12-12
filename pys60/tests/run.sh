#!/bin/sh
# Offline tests on Python 2.7 (closest to PyS60 2.0's 2.5) and Python 3,
# plus the Python 2.5 source check. Live tests (network): tests/live.py,
# tests/live_player.py, tests/preview.py OUTDIR (Python 3 + PIL).
set -e
cd "$(dirname "$0")/.."
PY2=${PY2:-../../retrosend/tools/mamba/py27/bin/python2}
python3 ../tools/check_py25.py adts.py appcore.py localmusic.py translit.py default.py net.py player.py retroytm.py rjson.py scrobble.py auth.py store.py ui.py ytm.py
"$PY2" -m py_compile adts.py appcore.py localmusic.py translit.py default.py net.py player.py retroytm.py rjson.py scrobble.py auth.py store.py ui.py ytm.py
rm -f *.pyc
"$PY2" tests/test_offline.py
python3 tests/test_offline.py
"$PY2" tests/test_local.py
python3 tests/test_local.py
