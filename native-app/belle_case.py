#!/usr/bin/env python3
"""belle_case.py <sdk include dir> <out dir>: the Belle SDK's headers include each other with capital
letters while its files are lower case. Makes the missing names as links in <out dir>; the SDK stays as it is."""
import os, re, sys
inc, out = sys.argv[1:3]
dirs = [os.path.join(inc, d) for d in ("", "mw", "platform", "platform/mw") if os.path.isdir(os.path.join(inc, d))]
have, lower = set(), {}
for d in dirs:
    for f in os.listdir(d):
        p = os.path.join(d, f)
        if os.path.isfile(p):
            have.add(f); lower.setdefault(f.lower(), p)
os.makedirs(out, exist_ok=True)
pat = re.compile(rb'^\s*#\s*include\s*[<"]([\w.\-]+)[>"]', re.M)
n = 0
for p in list(lower.values()):
    for name in {m.decode() for m in pat.findall(open(p, "rb").read())}:
        if name not in have and name.lower() in lower:
            have.add(name); os.symlink(lower[name.lower()], os.path.join(out, name)); n += 1
print(n, "header aliases")
