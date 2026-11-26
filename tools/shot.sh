#!/bin/bash
# shot.sh <name> <w> <h> <out.png> [bgra|rgba|r10]: newest captured back buffer as a small png (r10 = log says "shot format 24")
rsync -a daisy-host:pe2mac-run/app_$1/shot.raw /tmp/daisy_shot.raw && python3 - $2 $3 "$4" ${5:-bgra} <<'P'
import sys, zlib, struct
w, h, out, o = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3], sys.argv[4]; b = open('/tmp/daisy_shot.raw', 'rb').read(); k = max(1, w // 480); rows = []
for y in range(0, h, k):
    r = bytearray([0])
    for x in range(0, w, k):
        i = (y * w + x) * 4
        if o == 'r10':   # DXGI R10G10B10A2 (swap chain format 24): 10 bits per channel, red lowest
            v = struct.unpack_from('<I', b, i)[0]; r += bytes([(v & 1023) >> 2, (v >> 12) & 255, (v >> 22) & 255])
        else: p = b[i:i+3]; r += p[::-1] if o == 'bgra' else p
    rows.append(bytes(r))
W, H = len(range(0, w, k)), len(rows); c = lambda t, d: struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d))
open(out, 'wb').write(b'\x89PNG\r\n\x1a\n' + c(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) + c(b'IDAT', zlib.compress(b''.join(rows))) + c(b'IEND', b''))
print('non-black', sum(1 for i in range(0, len(b), 4004) if any(b[i:i+3])), 'of', len(b) // 4004)
P
