#!/bin/bash
# symb.sh <exe> < log : resolve "exe+0x..." offsets in a wn crash log to lifted function names (f_<guest addr>)
EXE=$1
nm -n --defined-only "$EXE" | awk '$2 ~ /[tTwW]/ {print $1, $3}' > /tmp/wn_syms.$$
python3 -c "
import sys,bisect,re
S=[(int(a,16),n) for a,n in (l.split() for l in open('/tmp/wn_syms.$$'))]
A=[x[0] for x in S]
def sym(m):
    v=int(m.group(1),16); i=bisect.bisect_right(A,v)-1
    return m.group(0)+('('+S[i][1]+'+'+hex(v-S[i][0])+')' if i>=0 else '')
for line in sys.stdin:
    line=re.sub(r'exe\+0x([0-9a-f]+)',sym,line)
    sys.stdout.write(line)
"
rm -f /tmp/wn_syms.$$
