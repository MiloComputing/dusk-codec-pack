#!/usr/bin/env python3
"""Create case-fixing symlinks for #includes written for case-insensitive Windows.

fixcase.py OUTDIR SRCROOT INCDIR...
For each #include in SRCROOT whose name doesn't exist with that exact case in
the including file's directory or any INCDIR, but exists with different case,
put OUTDIR/<name as written> -> real file.
"""
import os, re, sys
out, root, incs = sys.argv[1], sys.argv[2], sys.argv[3:]
rx = re.compile(r'^\s*#\s*include\s*[<"]([^>"]+)[>"]', re.M)
cache = {}
def listing(d):
    if d not in cache:
        try: cache[d] = {n.lower(): n for n in os.listdir(d)}
        except OSError: cache[d] = {}
    return cache[d]
def resolve(d, name):
    """Exact path, or case-insensitive match, or None."""
    exact = os.path.join(d, name)
    if os.path.exists(exact): return exact, True
    cur = d
    for part in name.replace('\\', '/').split('/'):
        if part == '..': cur = os.path.dirname(cur); continue
        real = listing(cur).get(part.lower())
        if not real: return None, False
        cur = os.path.join(cur, real)
    return cur, False
made = 0
for dp, dn, fn in os.walk(root):
    if '/ffmpeg' in dp or '/.git' in dp: continue
    for f in fn:
        if not f.endswith(('.cpp', '.h', '.c', '.rc', '.rc2')): continue
        try: txt = open(os.path.join(dp, f), errors='replace').read()
        except OSError: continue
        for name in rx.findall(txt):
            hit = None
            for d in [dp] + incs:
                p, exact = resolve(d, name)
                if p and exact: hit = None; break
                if p and not hit: hit = p
            else:
                if hit:
                    link = os.path.join(out, name.replace('\\', '/'))
                    if not os.path.lexists(link):
                        os.makedirs(os.path.dirname(link), exist_ok=True)
                        os.symlink(os.path.abspath(hit), link); made += 1
print('symlinks made:', made)
