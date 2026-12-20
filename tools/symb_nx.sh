#!/bin/bash
# symb_nx.sh <warband.elf> < wn_log.txt : resolve "base+0x..." offsets of a Switch crash report (nm via docker devkitA64)
EXE=$1
docker run --rm -v $(dirname $(readlink -f "$EXE")):/e devkitpro/devkita64 /opt/devkitpro/devkitA64/bin/aarch64-none-elf-nm -n --defined-only /e/$(basename "$EXE") | awk '$2 ~ /[tTwW]/ {print $1, $3}' > /tmp/wn_syms.$$
python3 -c "
import sys,bisect,re
S=[(int(a,16),n) for a,n in (l.split() for l in open('/tmp/wn_syms.$$'))]
A=[x[0] for x in S]
def sym(m):
    v=int(m.group(1),16); i=bisect.bisect_right(A,v)-1
    return m.group(0)+('('+S[i][1]+'+'+hex(v-S[i][0])+')' if i>=0 else '')
for line in sys.stdin:
    line=re.sub(r'base\+0x([0-9a-f]+)',sym,line)
    sys.stdout.write(line)
"
rm -f /tmp/wn_syms.$$
