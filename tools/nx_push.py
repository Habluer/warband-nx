#!/usr/bin/env python3
"""nx_push.py : upload the deko3d test batch to the console (DBI FTP, which takes ONE connection at a time).

  nx_push.py [--clean]      upload; --clean first saves the results of the previous run (logs, bench result,
                            frame shots) to <run dir>/before and removes them from the card

Rules this keeps (they all failed once):
  - a lock file: never two FTP sessions from here at once (DBI drops or refuses the second);
  - nothing is removed after the upload starts (a run started meanwhile keeps its logs);
  - every file goes to <name>.part, is read back and compared (md5), then renamed to <name>;
  - each step has a timeout and is retried on a new connection; a dead connection is noticed;
  - at the end every file is checked again by size on the card, and the result is printed as one list.
The run dir (~/warband-nx-out/batch-<time>) gets bench.cfg, shots.cfg and push.log."""
import fcntl, ftplib, hashlib, os, socket, sys, time

HOST, PORT = os.environ['SWITCH_FTP'].split(':')
O = os.path.expanduser('~/warband-nx-out')
LOCK = O + '/.nx_ftp.lock'


def files(run):
    """the Mesa build (/switch/warband.nro); NX_DK=1: also the deko3d build, its replayer and shaders (branch deko3d)"""
    up = [(O + '/nx/warband.nro', '/switch/warband.nro'), (run + '/shots.cfg', '/switch/warband/trace/shots.cfg')]
    if os.path.exists(run + '/bench.cfg'):     # NX_BENCH=none: no benchmark, the game starts normally
        up.append((run + '/bench.cfg', '/switch/warband/bench.cfg'))
    for n in ('glsl.pack', 'data.pack'):     # game files in two big files (tools/nxpack.py, runtime/nx/wn_nx_pack.c)
        if os.path.exists(O + '/' + n): up.append((O + '/' + n, '/switch/warband/' + n))
    if os.path.exists(O + '/datz/dataz.pack'):     # data.pack compressed (tools/nxpackz.py); builds since 12-12 take it first
        up.append((O + '/datz/dataz.pack', '/switch/warband/dataz.pack'))
    for n in ('profile.cfg', 'controls.vdf'):    # optional: function timings (PROFILE=1 builds), controller layout
        if os.path.exists(O + '/' + n): up.append((O + '/' + n, '/switch/warband/' + n))
    if os.environ.get('NX_DK') != '1':
        return up
    up += [(O + '/glplay-nx/glplay_dk.nro', '/switch/glplay_dk.nro'), (O + '/nxdk/warband.nro', '/switch/warband_dk.nro')]
    up.append((O + '/glplay-nx/glplay.nro', '/switch/glplay.nro'))     # the Mesa replayer: the reference ("GL trace replay")
    if os.path.isdir(O + '/dkshaders/var'):     # debug variants of shaders (tools/dk/variants.py)
        up += [(O + '/dkshaders/var/' + n, '/switch/warband/dkshaders/var/' + n) for n in sorted(os.listdir(O + '/dkshaders/var'))]
    if os.path.exists(O + '/dkgl.cfg'):     # options of the deko3d layer (runtime/nx/dkgl/wn_dkgl.c, read_options)
        up.append((O + '/dkgl.cfg', '/switch/warband/dkgl.cfg'))
    up += [(O + '/dkshaders/' + n, '/switch/warband/dkshaders/' + n) for n in sorted(os.listdir(O + '/dkshaders'))
           if n.endswith(('.dksh', '.bin'))]
    return up


class Ftp:
    def __init__(self, log):
        self.f = None
        self.log = log

    def conn(self):
        if self.f:
            try:
                self.f.voidcmd('NOOP')
                return self.f
            except ftplib.all_errors:
                self.close()
        for i in range(40):
            try:
                f = ftplib.FTP()
                f.connect(HOST, int(PORT), timeout=30)
                f.login()
                self.f = f
                return f
            except ftplib.all_errors as e:
                if i == 0: self.log('waiting for DBI (%s)' % e)
                time.sleep(15)
        raise SystemExit('no FTP connection to %s:%s' % (HOST, PORT))

    def close(self):
        if self.f:
            try: self.f.quit()
            except ftplib.all_errors: pass
        self.f = None

    def retry(self, what, fn):
        for i in range(4):
            try:
                return fn(self.conn())
            except (ftplib.error_perm) as e:
                raise
            except ftplib.all_errors + (EOFError,) as e:
                self.log('%s: %s, retrying' % (what, e))
                self.close()
                time.sleep(5)
        raise SystemExit('%s failed 4 times' % what)


def names(f, d):
    try: return [x.rstrip('/').split('/')[-1] for x in f.nlst(d)]
    except ftplib.error_perm: return []


def md5_file(p):
    h = hashlib.md5()
    with open(p, 'rb') as f:
        for chunk in iter(lambda: f.read(1 << 20), b''): h.update(chunk)
    return h.hexdigest()


def main():
    clean = '--clean' in sys.argv
    lock = open(LOCK, 'w')
    try: fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    except OSError: raise SystemExit('another FTP session from this machine is running (%s)' % LOCK)
    run = O + '/batch-' + time.strftime('%m%d-%H%M%S')
    os.makedirs(run)
    # the benchmark: $NX_BENCH (lines separated by ';') or the default
    if os.environ.get('NX_BENCH') != 'none':
        open(run + '/bench.cfg', 'w').write(os.environ.get('NX_BENCH', 'armies=60,100;warmup=10;seconds=60').replace(';', '\n') + '\n')
    # frame shots of the replayer; $NX_SHOTS adds lines (';'-separated), e.g. dump=FRAME:texture,...
    open(run + '/shots.cfg', 'w').write('shots\n' + os.environ.get('NX_SHOTS', '').replace(';', '\n') + '\n')
    logf = open(run + '/push.log', 'w')
    def log(m):
        print(m, flush=True); logf.write(m + '\n'); logf.flush()
    socket.setdefaulttimeout(60)
    ftp = Ftp(log)
    log('run dir ' + run)
    for d in ['/switch/warband/dkshaders', '/switch/warband/trace', '/switch/warband/dkshaders/var']:
        ftp.retry('mkdir ' + d, lambda f, d=d: None if d.split('/')[-1] in names(f, d.rsplit('/', 1)[0]) else f.mkd(d))
    if clean:
        os.makedirs(run + '/before/play_dk', exist_ok=True)
        res = [('/switch/warband/trace', 'glplay_dk_log.txt'), ('/switch/warband', 'wn_log.txt'), ('/switch/warband', 'bench_result.txt')]
        res += [('/switch/warband/trace/play_dk', n) for n in ftp.retry('list shots', lambda f: names(f, '/switch/warband/trace/play_dk'))]
        for d, n in res:
            def save(f, d=d, n=n):
                if n not in names(f, d): return
                with open(run + '/before/' + ('play_dk/' if d.endswith('play_dk') else '') + n, 'wb') as fh:
                    f.retrbinary('RETR %s/%s' % (d, n), fh.write)
                f.delete('%s/%s' % (d, n))
                log('saved and removed %s/%s' % (d, n))
            ftp.retry('save ' + n, save)
    have = {}
    def sizes(f, d):
        try:
            for n, facts in f.mlsd(d, facts=['size']): have[d + '/' + n] = int(facts.get('size', -1))
        except ftplib.error_perm: pass
    for d in ['/switch', '/switch/warband', '/switch/warband/trace', '/switch/warband/dkshaders', '/switch/warband/dkshaders/var']:
        ftp.retry('list ' + d, lambda f, d=d: sizes(f, d))
    ok = []
    # md5 of what this script last put on the card, per path: a shader is kept only if it is the same file (the
    # size alone is not enough: uam's output is padded, a changed shader often has the old size)
    import json
    sent_path = O + '/.nx_pushed.json'
    sent = json.load(open(sent_path)) if os.path.exists(sent_path) else {}
    for lp, rp in files(run):
        size, digest = os.path.getsize(lp), md5_file(lp)
        if rp.endswith(('.dksh', '.pack')) and have.get(rp) == size and sent.get(rp) == digest:
            ok.append((rp, 'same file, kept')); continue
        def put(f, rp=rp, lp=lp, digest=digest):
            tmp = rp + '.part'
            with open(lp, 'rb') as fh:
                f.storbinary('STOR ' + tmp, fh, blocksize=1 << 16)
            back = hashlib.md5()
            f.retrbinary('RETR ' + tmp, back.update, blocksize=1 << 16)
            if back.hexdigest() != digest: raise ftplib.error_temp('451 read back differs')
            if rp.split('/')[-1] in names(f, rp.rsplit('/', 1)[0]): f.delete(rp)
            f.rename(tmp, rp)
        ftp.retry('upload ' + rp, put)
        sent[rp] = digest
        json.dump(sent, open(sent_path, 'w'))
        ok.append((rp, 'md5 ' + digest[:12] + ' verified'))
        log('%s: uploaded, read back, md5 ok' % rp)
    # final check: every file on the card at its size
    have.clear()
    for d in ['/switch', '/switch/warband', '/switch/warband/trace', '/switch/warband/dkshaders', '/switch/warband/dkshaders/var']:
        ftp.retry('list ' + d, lambda f, d=d: sizes(f, d))
    bad = [rp for lp, rp in files(run) if have.get(rp) != os.path.getsize(lp)]
    ftp.close()
    log('%d files: %d uploaded and verified by md5, %d kept (same file), %d wrong on the card%s' % (
        len(ok), sum('verified' in w for _, w in ok), sum('kept' in w for _, w in ok), len(bad), ''.join('\n  BAD ' + b for b in bad)))
    log('PUSHED OK' if not bad else 'PUSH FAILED')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
