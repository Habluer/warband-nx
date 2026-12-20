#!/usr/bin/env python3
# Tiny DBI FTP helper: swftp.py ls <dir> | put <local> <remote> | get <remote> <local> | rm <remote> | mkdir <dir>
# Host/port from SWITCH_FTP=host:port (required, e.g. 192.168.1.50:5000), anonymous login.
import ftplib, os, sys
host, port = os.environ['SWITCH_FTP'].split(':')
f = ftplib.FTP(); f.connect(host, int(port), timeout=30); f.login()
cmd, args = sys.argv[1], sys.argv[2:]
if cmd == 'ls':
    for n in f.nlst(args[0] if args else '/'): print(n)
elif cmd == 'put':
    with open(args[0], 'rb') as fh: f.storbinary('STOR ' + args[1], fh)
    print('put', args[0], '->', args[1], f.size(args[1]) if 'SIZE' else '')
elif cmd == 'get':
    with open(args[1], 'wb') as fh: f.retrbinary('RETR ' + args[0], fh.write)
    print('got', args[0], '->', args[1], os.path.getsize(args[1]), 'bytes')
elif cmd == 'rm': f.delete(args[0]); print('deleted', args[0])
elif cmd == 'mkdir':
    try: f.mkd(args[0]); print('mkdir', args[0])
    except ftplib.error_perm as e: print('mkdir:', e)
f.quit()
