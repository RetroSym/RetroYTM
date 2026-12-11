#!/usr/bin/env python3
# Rough Python 2.5 (PyS60 2.0) check of the phone sources: syntax via the
# Python 2.7 compiler (run separately), plus constructs newer than 2.5 and
# non-ASCII bytes. Usage: python3 tools/check_py25.py FILE...
import re
import sys

RULES = [
    (r'^\s*with\s', 'with statement (2.6, needs __future__)'),
    (r'^\s*except\b.*\bas\b', 'except ... as (2.6)'),
    (r'(?<![\w.\'"\\])b[\'"]', 'b"" literal (2.6)'),
    (r'\.format\(', 'str.format (2.6)'),
    (r'\bnonlocal\b', 'nonlocal (3.x)'),
    (r'\{[^{}:]*\bfor\b[^{}]*\}', 'set/dict comprehension (2.7)'),
    (r'(?<!def )(?<![\w.])next\(', 'next() builtin (2.6)'),
    (r'\bbytearray\b', 'bytearray (2.6)'),
    (r'\bbin\(', 'bin() (2.6)'),
    (r'@\w+\.setter', 'property setter (2.6)'),
    (r'^\s*import json|^\s*from json', 'json module (2.6)'),
    (r'\bprint\s*\(.*\bend=', 'print function (3.x)'),
]

bad = 0
for path in sys.argv[1:]:
    data = open(path, 'rb').read()
    for i, line in enumerate(data.split(b'\n')):
        if re.search(rb'[\x80-\xff]', line):
            print('%s:%d: non-ASCII byte' % (path, i + 1))
            bad += 1
        text = line.decode('ascii', 'replace')
        code = text.split('#', 1)[0]
        for pat, why in RULES:
            if re.search(pat, code):
                print('%s:%d: %s: %s' % (path, i + 1, why, text.strip()))
                bad += 1
print('%d problem(s)' % bad)
sys.exit(bad and 1 or 0)
