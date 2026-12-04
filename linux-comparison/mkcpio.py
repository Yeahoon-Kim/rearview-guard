#!/usr/bin/env python3
"""Pack a directory into a newc cpio (gzip) for WSL without the cpio command. Usage: mkcpio.py <rootdir> <out.cpio.gz>"""
import os, sys, gzip, stat
root, out = sys.argv[1], sys.argv[2]
buf = bytearray(); ino = 1
def add(name, st, data=b'', link=None):
    global ino
    mode = st.st_mode
    if link is not None: data = link.encode()
    nm = name.encode() + b'\0'
    h = b'070701' + b''.join(b'%08X' % v for v in (ino, mode, 0, 0, st.st_nlink if not stat.S_ISREG(mode) else 1, int(st.st_mtime), len(data), 0, 0, 0, 0, len(nm), 0))
    ino += 1
    buf.extend(h + nm); buf.extend(b'\0' * ((4 - len(buf) % 4) % 4))
    buf.extend(data); buf.extend(b'\0' * ((4 - len(buf) % 4) % 4))
for d, dirs, files in os.walk(root):
    dirs.sort()
    rel = os.path.relpath(d, root)
    if rel != '.': add(rel, os.lstat(d))
    for f in sorted(files):
        p = os.path.join(d, f); r = os.path.relpath(p, root); st = os.lstat(p)
        if stat.S_ISLNK(st.st_mode): add(r, st, link=os.readlink(p))
        else: add(r, st, open(p, 'rb').read())
class S: st_mode = 0; st_nlink = 1; st_mtime = 0
s = S(); s.st_mode = 0
add('TRAILER!!!', s)
with gzip.open(out, 'wb', 1) as g: g.write(bytes(buf))
