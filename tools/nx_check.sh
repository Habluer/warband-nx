#!/bin/bash
# nx_check.sh <warband.elf> : static checks of the Switch build before it goes to the console (nx_cycle.sh).
# Fails on: Linux-only instructions/registers (tpidr_el0 TLS, cntvct_el0 traps on Horizon), svc outside libnx's
# svc* wrappers, undefined symbols, and a native-call thunk that does not read TLS through __aarch64_read_tp.
ELF=$(readlink -f "$1")
DIS=$(mktemp)
docker run --rm -v $(dirname $ELF):/e devkitpro/devkita64 sh -c \
    "/opt/devkitpro/devkitA64/bin/aarch64-none-elf-objdump -d --no-show-raw-insn /e/$(basename $ELF); echo '== undef'; /opt/devkitpro/devkitA64/bin/aarch64-none-elf-nm -u /e/$(basename $ELF)" > $DIS
bad=0
fail() { echo "NX CHECK FAILED: $*"; bad=1; }
n=$(grep -cE "(mrs|msr)\s.*\btpidr_el0" $DIS); [ $n = 0 ] || fail "$n tpidr_el0 accesses (Linux TLS)"
n=$(grep -c "cntvct_el0" $DIS); [ $n = 0 ] || fail "$n cntvct_el0 reads (trap on Horizon)"
s=$(awk '/^[0-9a-f]+ <.*>:$/{f=$2} /\tsvc\t/{print f}' $DIS | sort -u | grep -v "^<svc"); [ -z "$s" ] || fail "svc outside libnx: $s"
u=$(sed -n '/^== undef/,$p' $DIS | grep -v "^== undef" | grep -v " w "); [ -z "$u" ] || fail "undefined symbols: $u"
awk '/<wn_native_thunk>:/{p=1} p&&/^$/{exit} p' $DIS | grep -q "bl.*<__aarch64_read_tp>" || fail "wn_native_thunk does not call __aarch64_read_tp"
rm -f $DIS
[ $bad = 0 ] && echo "nx check: ok"
exit $bad
