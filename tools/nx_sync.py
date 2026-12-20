#!/usr/bin/env python3
"""Mirror local files/directories to the Switch SD card over DBI's FTP server (skips files whose size matches).

usage: nx_sync.py <remote dir> <local path>... [--get remote local]
env:   SWITCH_FTP=host:port (required, e.g. 192.168.1.50:5000), SWITCH_FTP_USER / SWITCH_FTP_PASS (anonymous if unset;
       credentials are only read from the environment, never stored)"""
import ftplib
import os
import sys
import time


def connect():
    host, port = os.environ['SWITCH_FTP'].split(':')
    f = ftplib.FTP()
    f.connect(host, int(port), timeout=60)
    f.login(os.environ.get('SWITCH_FTP_USER', 'anonymous'), os.environ.get('SWITCH_FTP_PASS', ''))
    return f


def remote_sizes(f, d):
    out = {}
    try:
        for name, facts in f.mlsd(d, facts=['size', 'type']):
            out[name] = (facts.get('type'), int(facts.get('size', -1)))
        return out
    except ftplib.all_errors:
        pass
    try:
        for n in f.nlst(d):
            b = n.rstrip('/').split('/')[-1]
            try:
                out[b] = ('file', f.size(d.rstrip('/') + '/' + b))
            except ftplib.all_errors:
                out[b] = ('dir', -1)
    except ftplib.all_errors:
        pass
    return out


def mkd(f, d):
    try:
        f.mkd(d)
    except ftplib.error_perm:
        pass


def put_tree(f, local, remote, stats):
    if os.path.isdir(local):
        mkd(f, remote)
        have = remote_sizes(f, remote)
        for n in sorted(os.listdir(local)):
            lp, rp = os.path.join(local, n), remote.rstrip('/') + '/' + n
            if os.path.isdir(lp):
                put_tree(f, lp, rp, stats)
            elif have.get(n, (None, -1))[1] != os.path.getsize(lp):
                put_file(f, lp, rp, stats)
    else:
        put_file(f, local, remote, stats)


def put_file(f, lp, rp, stats):
    t = time.time()
    with open(lp, 'rb') as fh:
        f.storbinary('STOR ' + rp, fh, blocksize=1 << 20)
    n = os.path.getsize(lp)
    stats[0] += n
    stats[1] += 1
    if n > 4 << 20:
        print(f'  {rp}: {n >> 20} MB at {n / max(time.time() - t, 1e-3) / 1e6:.1f} MB/s', flush=True)


def main():
    a = sys.argv[1:]
    f = connect()
    if a and a[0] == '--get':
        with open(a[2], 'wb') as fh:
            f.retrbinary('RETR ' + a[1], fh.write)
        print('got', a[1])
        return
    remote, locals_ = a[0], a[1:]
    parts = remote.strip('/').split('/')
    for i in range(1, len(parts) + 1):
        mkd(f, '/' + '/'.join(parts[:i]))
    stats = [0, 0]
    t = time.time()
    for l in locals_:
        put_tree(f, l, remote.rstrip('/') + '/' + os.path.basename(l.rstrip('/')), stats)
    print(f'uploaded {stats[1]} files, {stats[0] >> 20} MB in {time.time() - t:.0f} s')
    f.quit()


if __name__ == '__main__':
    main()
