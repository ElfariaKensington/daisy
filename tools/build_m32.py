"""build_m32.py <32-bit Mac executable> <out dir>: rewrite an old 32-bit Mac program and link it with the m32 runtime
into one 64-bit executable (<out dir>/program). The original image is placed in the new binary at its own addresses."""
import sys; sys.dont_write_bytecode = True
import os, re, subprocess
H = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); sys.path.insert(0, H)
from pe2mac.macho32 import MachO
src, out = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]); os.makedirs(out, exist_ok=True)
r = subprocess.run([sys.executable, '-I', H + '/pe2mac/macho32.py', src, 'm0', out + '/m0.s'], capture_output=True, text=True)
print(r.stdout.strip() or r.stderr.strip())
if r.returncode: sys.exit(1)
m = re.search(r'main: (0x[0-9a-f]+) \((\w+)\)', r.stdout)
if not m or m.group(2) != 'SDL_main': sys.exit('this program does not start the way an SDL 1.2 program does: not supported yet')
img = MachO(src); flags = []
with open(out + '/image.s', 'w') as f:        # each original segment, at its original address, writable
    for i, (seg, vmaddr, vmsize, fileoff, filesize) in enumerate(img.segments):
        n = f'__m0s{i}'; f.write(f'.section {n},__d\n')
        if filesize: f.write(f'.incbin "{src}", {fileoff}, {min(filesize, vmsize)}\n')
        if vmsize > filesize: f.write(f'.space {vmsize - filesize}\n')
        flags += [f'-Wl,-segaddr,{n},{vmaddr:#x}', f'-Wl,-segprot,{n},rw,rw']
open(out + '/gen.c', 'w').write(f'#include "m32.h"\nextern const m32_mod m0_mod;\nconst m32_mod *const m32_modules[] = {{&m0_mod, 0}};\nconst uint32_t m32_main = {m.group(1)};\n')
rt = [f'{H}/m32/{x}' for x in sorted(os.listdir(H + '/m32')) if x.endswith(('.c', '.m', '.s'))] + [H + '/runtime/glue.s', H + '/runtime/lowheap.c']
cmd = ['clang', '-target', 'x86_64-apple-macos13', '-O1', '-g', '-w', '-I', H + '/m32', '-I', H + '/runtime', f'-ffile-prefix-map={H}=.', f'-ffile-prefix-map={out}=.',
       '-o', out + '/program', out + '/m0.s', out + '/image.s', out + '/gen.c'] + rt + flags + \
      ['-Wl,-pagezero_size,0x1000', '-Wl,-image_base,0xa0000000', '-Wl,-no_pie', '-Wl,-no_fixup_chains', '-Wl,-w',
       '-framework', 'Cocoa', '-framework', 'AudioToolbox', '-framework', 'AVFoundation', '-framework', 'QuartzCore', '-framework', 'ImageIO', '-framework', 'CoreGraphics']
r = subprocess.run(cmd, capture_output=True, text=True)
print('\n'.join(l for l in r.stderr.splitlines() if 'error' in l or 'ndefined' in l or '"_' in l or 'referenced from' in l)[:3000] if r.returncode else 'linked ' + out + '/program')
sys.exit(r.returncode)
