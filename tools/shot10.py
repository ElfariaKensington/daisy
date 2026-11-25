#!/usr/bin/env python3
"""shot10.py <raw> <w> <h> <out.png>: a captured 10-bit back buffer as a half-size png"""
import struct, sys, zlib
import numpy as np
f, w, h, o = sys.argv[1], int(sys.argv[2]), int(sys.argv[3]), sys.argv[4]; a = np.frombuffer(open(f, 'rb').read(), '<u4')[:w * h].reshape(h, w)
c = np.ascontiguousarray(np.stack([((a >> s) & 1023) >> 2 for s in (0, 10, 20)], -1).astype('u1')[::2, ::2]); print(c.mean((0, 1)))
k = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d)); r = b''.join(b'\0' + x.tobytes() for x in c)
open(o, 'wb').write(b'\x89PNG\r\n\x1a\n' + k(b'IHDR', struct.pack('>IIBBBBB', c.shape[1], c.shape[0], 8, 2, 0, 0, 0)) + k(b'IDAT', zlib.compress(r)) + k(b'IEND', b''))
