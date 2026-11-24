# build_shaderlib.py <harvest dir> <out.metallib>: compile every harvested shader into one precompiled Metal library.
# Targets macOS 13 AIR so the library loads on every macOS the app supports.
import os, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
src, out = sys.argv[1], sys.argv[2]
files = sorted(f for f in os.listdir(src) if f.endswith('.metal'))
tmp = tempfile.mkdtemp()
def one(f):
    air = os.path.join(tmp, f[:-6] + '.air')
    r = subprocess.run(['xcrun', '-sdk', 'macosx', 'metal', '-target', 'air64-apple-macos13.0', '-fno-fast-math', '-w', '-c',
                        os.path.join(src, f), '-o', air], capture_output=True, text=True)
    return (f, r.returncode, r.stderr)
with ThreadPoolExecutor(8) as ex:
    res = list(ex.map(one, files))
bad = [r for r in res if r[1]]
for f, _, e in bad[:8]: print('FAILED', f, e.strip().splitlines()[0] if e.strip() else '')
airs = [os.path.join(tmp, f[:-6] + '.air') for f, rc, _ in res if rc == 0]
lst = os.path.join(tmp, 'list.txt')
r = subprocess.run(['xcrun', '-sdk', 'macosx', 'metallib', '-o', out] + airs, capture_output=True, text=True)
print(r.stderr[-2000:] if r.returncode else f'built {out}: {len(airs)} shaders, {len(bad)} failed, {os.path.getsize(out) >> 10} KB')
