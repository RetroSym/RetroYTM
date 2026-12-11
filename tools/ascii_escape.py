# Replaces non-ASCII characters in Python sources with \uXXXX escapes
# (they only appear inside u'' literals here). python3 tools/ascii_escape.py FILE...
import sys
for p in sys.argv[1:]:
    s = open(p, encoding='utf-8').read()
    t = ''.join(c if ord(c) < 128 else '\\u%04x' % ord(c) for c in s)
    if t != s:
        open(p, 'w', encoding='utf-8').write(t)
        print('escaped', p)
