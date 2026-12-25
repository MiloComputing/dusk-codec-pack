#!/usr/bin/env python3
"""Report, per function, the newest x86 instruction set used in PE files.

sse2audit.py [--min LEVEL] FILE...
Prints 'file level function' for every function using SSE2 or newer
(levels: sse2 < ssse3 < sse4.1 < avx). On a Pentium III none of these may
run unless a CPU check picked the function, and a function behind an SSE2
check must not contain SSSE3/SSE4.1. --min sse4.1 lists only functions at
that level or above.

The patterns are a heuristic over objdump's AT&T output, good enough to
catch compiler-generated SIMD outside the dispatched functions."""
import re, subprocess, sys

LEVELS = ['sse2', 'ssse3', 'sse4.1', 'avx']
PAT = {
    'avx': r'^(v[a-z]|.*%ymm|.*%zmm|andn\s|bextr|blsi|blsr|bzhi|pdep|pext\s|rorx|sarx|shlx|shrx|movbe|vfmadd)',
    'sse4.1': r'^(pblend|blendv?p|packusdw|pmin(sb|sd|ud|uw)|pmax(sb|sd|ud|uw)|pmov[sz]x|ptest|pextr[bdq]|'
              r'pinsr[bdq]|movntdqa|round[ps][sd]|dpp[sd]|pmulld|pmuldq|pcmpeqq|insertps|extractps|mpsadbw|'
              r'phminposuw|pcmpgtq|pcmp[ei]str|crc32|popcnt)',
    'ssse3': r'^(pshufb|palignr|pmaddubsw|pmulhrsw|psign[bwd]|pabs[bwd]|phadd|phsub)',
    'sse2': r'^(movdq[au]|movq2dq|movdq2q|maskmovdqu|movnti|lfence|mfence|clflush|'
            r'p[a-z0-9]+\s.*%xmm|cvt[a-z]*2sd|cvtsd2[a-z]*|cvt[a-z]*pd|cvtpd[a-z]*|cvtdq2ps|cvtps2dq|cvttps2dq|'
            r'[a-z]+pd\s|[a-z]+sd\s.*%xmm|unpck[lh]pd|shufpd|ucomisd|comisd|'
            r'lddqu|movddup|movs[hl]dup|addsubp|haddp|hsubp)',
}
RX = {k: re.compile(v) for k, v in PAT.items()}


# MinGW's linker script puts these data tables in .text; objdump decodes
# them as instructions, which gives false hits.
DATA_IN_TEXT = {'.gcc_except_table'}


def level_of(ins):
    for lv in reversed(LEVELS):
        if RX[lv].search(ins):
            return lv
    return None


def main():
    args = sys.argv[1:]
    minlv = 'sse2'
    if args[:1] == ['--min']:
        minlv, args = args[1], args[2:]
    for f in args:
        out = subprocess.run(['i686-w64-mingw32-objdump', '-d', '--no-show-raw-insn', f],
                             capture_output=True, text=True).stdout
        cur, best = None, {}
        for line in out.splitlines():
            m = re.match(r'^[0-9a-f]+ <(.+)>:$', line)
            if m:
                cur = m.group(1)
                continue
            if '\t' not in line or cur in DATA_IN_TEXT:
                continue
            lv = level_of(line.split('\t', 1)[1].strip())
            if lv and (cur not in best or LEVELS.index(lv) > LEVELS.index(best[cur])):
                best[cur] = lv
        for fn, lv in sorted(best.items()):
            if LEVELS.index(lv) >= LEVELS.index(minlv):
                print(f.split('/')[-1], lv, fn)


if __name__ == '__main__':
    main()
