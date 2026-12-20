#!/usr/bin/env python3
"""nx_fetch.py [run dir, default the newest] : takes the FTP lock (tools/nx_push.py); one connection; fetch the deko3d batch results (glplay_dk_log.txt, wn_log.txt,
bench_result.txt, crash reports newer than the run dir, play_dk frame shots) into <run dir>/results."""
import fcntl, ftplib, glob, os, sys
O = os.path.expanduser('~/warband-nx-out')
lock = open(O + '/.nx_ftp.lock', 'w')
try: fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
except OSError: raise SystemExit('another FTP session from this machine is running')
RUN = sys.argv[1] if len(sys.argv) > 1 else max(glob.glob(O + '/batch-*'))
OUT = RUN + '/results'; os.makedirs(OUT + '/play_dk', exist_ok=True)
since = os.path.getmtime(RUN + '/push.log') - 120     # crash report names start with the POSIX time
f = ftplib.FTP(); h, p = os.environ['SWITCH_FTP'].split(':'); f.connect(h, int(p), timeout=120); f.login()
def names(d):
    try: return [x.split('/')[-1] for x in f.nlst(d)]
    except ftplib.all_errors: return []
def get(rp, lp):
    with open(lp, 'wb') as fh: f.retrbinary('RETR ' + rp, fh.write)
    print('got', rp, os.path.getsize(lp))
for d, n in [('/switch/warband/trace', 'glplay_dk_log.txt'), ('/switch/warband', 'wn_log.txt'), ('/switch/warband', 'bench_result.txt')]:
    if n in names(d): get(d + '/' + n, OUT + '/' + n)
for n in names('/atmosphere/crash_reports'):
    if n.endswith('.log') and n[:11].isdigit() and int(n[:11]) >= since: get('/atmosphere/crash_reports/' + n, OUT + '/' + n)
for n in names('/switch/warband/trace/play_dk'): get('/switch/warband/trace/play_dk/' + n, OUT + '/play_dk/' + n)
f.quit()
