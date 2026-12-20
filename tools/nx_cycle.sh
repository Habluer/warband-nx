#!/bin/bash
# nx_cycle.sh [--no-build] : one Switch test round, unattended.
#   1. build warband.nro (docker devkitA64)
#   2. static checks (nx_check.sh; nothing is uploaded if they fail)
#   3. wait for DBI FTP, upload warband.nro (+ files or directories in NX_EXTRA="remote_path:local_path ..."),
#      delete the old wn_log.txt, remember the existing crash reports
#   4. wait until a new wn_log.txt appears (the user ran the game and reopened DBI FTP)
#   5. fetch wn_log.txt + new Atmosphere crash reports into $OUT/run-<time>/, symbolise, print a summary
# env: SWITCH_FTP (host:port), SWITCH_FTP_USER/PASS (never stored), NX_POLL (s, default 15)
set -e
D=$(cd "$(dirname "$0")" && pwd)
R=$(dirname "$D")
OUT=~/warband-nx-out/nx
RUN=$OUT/run-$(date +%m%d-%H%M%S)
mkdir -p $RUN
WAIT=0; [ "$1" = --wait-only ] && WAIT=1
if [ "$1" != --no-build ] && [ $WAIT = 0 ]; then
    docker run --rm -u $(id -u):$(id -g) -e HOME=$HOME -v $HOME:$HOME -w $R devkitpro/devkita64 \
        make -f build/Makefile.nx -j8 > $RUN/build.log 2>&1 || { tail -30 $RUN/build.log; echo "BUILD FAILED"; exit 1; }
fi
[ $WAIT = 1 ] || $D/nx_check.sh $OUT/warband.elf || { echo "NOT UPLOADED"; exit 1; }
NX_TOOLS=$D python3 - "$OUT" "$RUN" "${NX_POLL:-15}" "$NX_EXTRA" $WAIT <<'EOF'
import ftplib, os, sys, time, subprocess
out, run, poll, extra, wait = sys.argv[1], sys.argv[2], int(sys.argv[3]), sys.argv[4], sys.argv[5] == '1'
host, port = os.environ['SWITCH_FTP'].split(':')
CR = '/atmosphere/crash_reports'
LOG = '/switch/warband/wn_log.txt'

def connect(quiet=True):
    while True:
        try:
            f = ftplib.FTP(); f.connect(host, int(port), timeout=20)
            f.login(os.environ.get('SWITCH_FTP_USER', 'anonymous'), os.environ.get('SWITCH_FTP_PASS', ''))
            return f
        except ftplib.all_errors:
            time.sleep(poll)

def ls(f, d):
    try: return set(f.nlst(d))
    except ftplib.all_errors: return set()

f = connect()
for lp, rp in ([] if wait else [(out + '/warband.nro', '/switch/warband.nro')] + [
        (x.split(':', 1)[1], x.split(':', 1)[0]) for x in extra.split()]):
    if os.path.isdir(lp):       # directories: mirrored, files with the same size skipped
        sys.path.insert(0, os.environ['NX_TOOLS'])
        import nx_sync
        st = [0, 0]
        nx_sync.put_tree(f, lp, rp, st)
        print('synced', rp, st[1], 'files', st[0] >> 20, 'MB', flush=True)
        continue
    same = False
    if not same:
        with open(lp, 'rb') as fh: f.storbinary('STOR ' + rp, fh, blocksize=1 << 20)
        print('uploaded', rp, flush=True)
def exists(path):
    parent, name = path.rsplit('/', 1)
    try: return name in [x.split('/')[-1] for x in f.nlst(parent)]
    except ftplib.all_errors: return False
if not wait and exists(LOG):    # (DBI shows every failed command on its screen)
    f.delete(LOG)
old = ls(f, CR) if not wait else set(sorted(ls(f, CR))[:-4])    # wait-only: the newest reports
f.quit()
print('READY: waiting for a game run (new wn_log.txt)', flush=True)
while True:
    time.sleep(poll)
    f = connect()
    try:
        if 'wn_log.txt' in [x.split('/')[-1] for x in f.nlst('/switch/warband')]: break
    except ftplib.all_errors:
        pass
    f.quit()
time.sleep(3)
def get(rp, lp):
    with open(lp, 'wb') as fh: f.retrbinary('RETR ' + rp, fh.write)
get(LOG, run + '/wn_log.txt')
for n in sorted(ls(f, CR) - old):
    if n.endswith('.log'): get(n, run + '/' + os.path.basename(n))
for n in ['/switch/warband/rgl_log.txt']:
    try: get(n, run + '/' + os.path.basename(n))
    except ftplib.all_errors: pass
f.quit()
EOF
bash $D/symb_nx.sh $OUT/warband.elf < $RUN/wn_log.txt > $RUN/wn_log_sym.txt
echo "== $RUN"
grep -v "^  x[0-9]" $RUN/wn_log_sym.txt | cut -c1-600 | head -40
[ -f $RUN/rgl_log.txt ] && { echo "-- rgl_log tail"; tail -8 $RUN/rgl_log.txt; }
ls $RUN/*.log 2>/dev/null | grep -v build.log | sed 's/^/crash report: /' || true
