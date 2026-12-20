#!/bin/bash
# nx_glplay.sh <trace.glr> : one console replay round, unattended (like nx_cycle.sh). Uploads glplay.nro (Mesa),
# glplay_dk.nro (deko3d layer), the DKSH shaders and the trace (skipped when the size matches) to
# sdmc:/switch/warband/, deletes old results, waits until a replay finished (glplay_log.txt or glplay_dk_log.txt;
# after the first one, 6 more minutes for the other), fetches logs and frames, compares the frames with the
# trace's reference frames (<trace>.<frame>.ppm) and prints a summary.
set -e
TR=$(readlink -f "$1"); NX=$HOME/warband-nx-out/glplay-nx; DKS=$HOME/warband-nx-out/dkshaders
OUT=$(dirname "$TR")/nx-$(date +%m%d-%H%M%S)
mkdir -p $OUT
python3 - "$TR" "$NX" "$DKS" "$OUT" <<'EOF'
import ftplib, os, sys, time
tr, nx, dks, out = sys.argv[1:5]
host, port = os.environ['SWITCH_FTP'].split(':')
D = '/switch/warband/trace'
def connect():
    while True:
        try:
            f = ftplib.FTP(); f.connect(host, int(port), timeout=120); f.login()
            return f
        except ftplib.all_errors:
            time.sleep(15)
def exists(f, path):
    parent, name = path.rsplit('/', 1)
    try: return name in [x.rstrip('/').split('/')[-1] for x in f.nlst(parent or '/')]
    except ftplib.all_errors: return False
def mkd(f, d):
    # only missing directories: DBI shows every failed command on its screen
    if not exists(f, d): f.mkd(d)
f = connect()
for d in [D, D + '/play', D + '/play_dk', '/switch/warband/dkshaders']: mkd(f, d)
up = [(nx + '/glplay.nro', '/switch/glplay.nro'), (nx + '/glplay_dk.nro', '/switch/glplay_dk.nro'), (tr, D + '/trace.glr')]
up += [(os.path.join(dks, n), '/switch/warband/dkshaders/' + n) for n in sorted(os.listdir(dks)) if n.endswith(('.dksh', '.bin'))]
have = {}
try:
    for n, facts in f.mlsd('/switch/warband/dkshaders', facts=['size']): have['/switch/warband/dkshaders/' + n] = int(facts.get('size', -1))
except ftplib.all_errors: pass
nup = 0
for lp, rp in up:
    sz = os.path.getsize(lp)
    if rp in have and have[rp] == sz and not rp.endswith('.bin'): continue
    if rp.endswith('.glr'):
        if exists(f, rp) and f.size(rp) == sz: continue
    with open(lp, 'rb') as fh: f.storbinary('STOR ' + rp, fh, blocksize=1 << 20)
    nup += 1
    if rp.endswith('.nro'):     # read the program back: the card must hold exactly this build
        import hashlib
        b = bytearray(); f.retrbinary('RETR ' + rp, b.extend)
        ok = hashlib.md5(b).digest() == hashlib.md5(open(lp, 'rb').read()).digest()
        print('verified' if ok else 'MISMATCH', rp, flush=True)
print('uploaded', nup, 'files', flush=True)
for n in ['glplay_log.txt', 'glplay_dk_log.txt']:
    if exists(f, D + '/' + n): f.delete(D + '/' + n)
for sub in ['play', 'play_dk']:
    for x in f.nlst(D + '/' + sub):
        try: f.delete(x if x.startswith('/') else D + '/' + sub + '/' + x)
        except ftplib.all_errors: pass
f.quit()
print('READY: run a GL trace replay from hbmenu (title takeover), then reopen DBI FTP', flush=True)
first = None
while True:
    time.sleep(15)
    f = connect()
    got = {}
    names = [x.split('/')[-1] for x in f.nlst(D)]
    for n in ['glplay_log.txt', 'glplay_dk_log.txt']:
        if n not in names: continue
        b = bytearray()
        f.retrbinary('RETR ' + D + '/' + n, b.extend)
        got[n] = bytes(b)
    done = [n for n, b in got.items() if b'glplay:' in b]
    if done and first is None: first = time.time()
    want = 1 if os.environ.get('NX_GLPLAY_ONLY') else 2      # NX_GLPLAY_ONLY=dk: one replay is enough
    if len(done) >= want or (first and time.time() - first > 360): break
    f.quit()
for n, b in got.items(): open(out + '/' + n, 'wb').write(b)
for sub in ['play', 'play_dk']:
    os.makedirs(out + '/' + sub, exist_ok=True)
    for x in f.nlst(D + '/' + sub):
        p = x if x.startswith('/') else D + '/' + sub + '/' + x
        with open(out + '/' + sub + '/' + p.split('/')[-1], 'wb') as fh: f.retrbinary('RETR ' + p, fh.write)
f.quit()
EOF
echo "== $OUT"
for l in $OUT/glplay_log.txt $OUT/glplay_dk_log.txt; do [ -f $l ] && { echo "-- $(basename $l)"; grep -v "^    op" $l | tail -30; }; done
for sub in play play_dk; do
    for p in $OUT/$sub/*.ppm; do
        [ -f "$p" ] || continue
        fr=$(basename $p .ppm)
        printf "%s frame %s: PSNR %s\n" $sub $fr "$(compare -metric PSNR $TR.$fr.ppm $p null: 2>&1)"
    done
done
