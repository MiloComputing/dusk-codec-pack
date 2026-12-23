#!/usr/bin/env python3
"""Replace MSVC __super:: with the first base class of the enclosing class."""
import os, re, sys
root = sys.argv[1]
files = [os.path.join(d, f) for d, _, fs in os.walk(root) if '/ffmpeg' not in d and '/.git' not in d
         for f in fs if f.endswith(('.cpp', '.h'))]
src = {f: open(f, errors='replace').read() for f in files}
bases = {}
crx = re.compile(r'\bclass\s+(?:AM_NOVTABLE\s+|__declspec\(uuid\("[^"]*"\)\)\s+)?(\w+)\s*(?:final\s*)?:\s*(?:public|protected|private)?\s*(?:virtual\s+)?([\w:]+(?:<[^>{]*>)?)', re.S)
for t in src.values():
    for m in crx.finditer(t):
        bases.setdefault(m.group(1), m.group(2))
frx = re.compile(r'^[A-Za-z_][^;{}()]*?\b(\w+)::~?\w+\s*\(', re.M)
hrx = re.compile(r'^\s*class\s+(?:AM_NOVTABLE\s+)?(\w+)\b[^;]*$', re.M)
for f, t in src.items():
    if '__super' not in t:
        continue
    out, pos = [], 0
    for m in re.finditer(r'__super::', t):
        before = t[:m.start()]
        cls = None
        fm = list(frx.finditer(before))
        hm = list(hrx.finditer(before))
        cands = []
        if fm: cands.append((fm[-1].start(), fm[-1].group(1)))
        if hm: cands.append((hm[-1].start(), hm[-1].group(1)))
        if cands:
            cls = max(cands)[1]
        base = bases.get(cls)
        if not base:
            print('UNRESOLVED', f, t.count('\n', 0, m.start()) + 1, cls); continue
        out.append(t[pos:m.start()] + base + '::')
        pos = m.end()
        print('%s:%d %s -> %s' % (os.path.relpath(f, root), t.count('\n', 0, m.start()) + 1, cls, base))
    out.append(t[pos:])
    open(f, 'w').write(''.join(out))
