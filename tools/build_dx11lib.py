# build_dx11lib.py <dir of .dxbc> <outdir>: rewrite every D3D11 shader to Metal, one metallib + shaders.json (names = kind_hash of bytecode)
import sys; sys.dont_write_bytecode = True   # no .pyc cache: it records the folder the tools ran from
import sys, os, glob, json, subprocess, tempfile
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'pe2mac')); import dxbc
from concurrent.futures import ThreadPoolExecutor
src, out = sys.argv[1:3]; os.makedirs(out, exist_ok=True); tmp = tempfile.mkdtemp(); B, bad, jobs, gss = {}, [], [], []
def fnv(b):
    h = 0xcbf29ce484222325
    for x in b: h = (h ^ x) * 0x100000001b3 & 2**64 - 1
    return h
for f in sorted(glob.glob(src + '/*.dxbc')):
    b = open(f, 'rb').read()
    try:
        k = dxbc.Shader(b).kind; n = f'{k}_{fnv(b):016x}'; t, bind = dxbc.rewrite(b, n); open(f'{tmp}/{n}.metal', 'w').write(t); B[n] = bind; jobs.append(n)
    except dxbc.Bad as e:
        r = dxbc.slice_gs(dxbc.Shader(b)) if str(e) == 'geometry shader' else None
        if r: gss.append((n, r))
        else: bad.append((os.path.basename(f), str(e)))
for gn, (want, reg, comp) in gss:
    B[gn] = {'pass': 1}
    for f in sorted(glob.glob(src + '/vs_*.dxbc')):
        b = open(f, 'rb').read(); s = dxbc.Shader(b)
        if not all(any(e['name'] == w['name'] and e['idx'] == w['idx'] and e['reg'] == w['reg'] for e in s.osgn) for w in want): continue
        n = f'vs_{fnv(b):016x}__{gn}'
        try: t, bind = dxbc.rewrite(b, n, layer=(reg, comp)); open(f'{tmp}/{n}.metal', 'w').write(t); B[n] = bind; jobs.append(n)
        except dxbc.Bad as e: bad.append((n, str(e)))
def one(n): return n, subprocess.run(['xcrun', 'metal', '-target', 'air64-apple-macos14.0', '-fno-fast-math', '-w', '-c', f'{tmp}/{n}.metal', '-o', f'{tmp}/{n}.air'], capture_output=True, text=True)
with ThreadPoolExecutor(4) as ex:
    for n, r in ex.map(one, jobs):
        if r.returncode: bad.append((n, next((l for l in r.stderr.split('\n') if 'error' in l), '')[-160:])); del B[n]
airs = [f'{tmp}/{n}.air' for n in jobs if n in B]
# thousands of shaders overflow one command line: gather them in an archive 500 at a time, then link the archive
ar = f'{tmp}/all.metalar'
for i in range(0, len(airs), 500): subprocess.run(['xcrun', 'metal-ar', 'q', ar] + airs[i:i + 500], check=True)
subprocess.run(['xcrun', 'metallib', '-o', f'{out}/shaders.metallib', ar], check=True); json.dump(B, open(f'{out}/shaders.json', 'w'))
print(f'{len(B)} shaders built, {len(bad)} not:', bad[:10])
