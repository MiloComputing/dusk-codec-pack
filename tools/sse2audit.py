#!/usr/bin/env python3
"""List functions in PE files that contain SSE2-or-newer instructions.

sse2audit.py FILE... -> prints 'file function count' for each function using
SSE2+ (integer xmm ops, double-precision ops, SSE3+ ops). On a Pentium III
these must only be reachable after a CPU check."""
import re, subprocess, sys, collections
SSE2 = re.compile(r'\b(movdq[au]|movq2dq|movdq2q|maskmovdqu|movnti|lfence|mfence|clflush|'
                  r'p[a-z0-9]+\s+.*%xmm|cvt[a-z]*2sd|cvtsd2[a-z]*|cvt[a-z]*pd|cvtpd[a-z]*|cvtdq2ps|cvtps2dq|cvttps2dq|'
                  r'[a-z]+pd\s|[a-z]+sd\s+.*%xmm|unpck[lh]pd|shufpd|movapd|movupd|movhpd|movlpd|movmskpd|'
                  r'ucomisd|comisd|sqrtsd|maxsd|minsd|'
                  r'lddqu|movddup|movs[hl]dup|hadd|hsub|addsubp|pshufb|palignr|pmaddubsw|pmulhrsw|psign|pabs|'
                  r'pblend|pmin[us][bdw]|pmax[us][bdw]|pmovsx|pmovzx|ptest|pextr|pinsr|blendv?p|roundp|rounds|dpp[sd]|'
                  r'popcnt|vmov|vp|vadd|vmul|vfmadd|movbe|crc32)')
for f in sys.argv[1:]:
    out = subprocess.run(['i686-w64-mingw32-objdump', '-d', '--no-show-raw-insn', f],
                         capture_output=True, text=True).stdout
    cur, hits = None, collections.Counter()
    for line in out.splitlines():
        m = re.match(r'^[0-9a-f]+ <(.+)>:$', line)
        if m:
            cur = m.group(1); continue
        if '\t' in line and SSE2.search(line.split('\t', 1)[1]):
            hits[cur] += 1
    for fn, n in sorted(hits.items()):
        print(f.split('/')[-1], fn, n)
