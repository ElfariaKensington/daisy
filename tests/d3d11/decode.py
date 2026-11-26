# every sample: my instruction list against Microsoft's disassembly, then the rewrite, then the Metal compiler
import sys; sys.dont_write_bytecode = True   # no .pyc cache: it records the folder the tools ran from
import sys, os, re, subprocess, glob, json; sys.path.insert(0, os.path.join(os.path.dirname(__file__), '../../pe2mac')); import dxbc
D = os.path.expanduser('~/Work/pe2mac-data/dxbc'); O = os.path.join(os.path.dirname(__file__), '../../build/msl'); os.makedirs(O, exist_ok=True); bad = 0
for f in sorted(glob.glob(D + '/*.dxbc')):
    n = os.path.basename(f)[:-5]; b = open(f, 'rb').read(); asm = open(f[:-5] + '.asm').read()
    theirs = [re.split(r'[ (]', l)[0] for l in asm.split('\n') if l and not l.startswith('//')][1:]; theirs = [l for l in theirs if l and not l.startswith(('dcl_', '{', ' ', '}')) or l.strip()]
    theirs = [l.strip() for l in (q.split('//')[0] for q in asm.split('\n')) if l.strip()][1:]; theirs = [re.split(r'[ (]', l)[0] for l in theirs]; theirs = [l for l in theirs if not l.startswith('dcl_') and l[0] not in '{}']
    norm = lambda l: re.sub(r'_(indexable|sat|z|nz|uint|rcpfloat|opc|aoffimmi|s|float)(?=_|$)', '', l).replace('_indexable', '')
    theirs = [norm(l) for l in theirs]
    try:
        sh = dxbc.Shader(b); mine = [norm(x.name) for x in sh.ins if not x.name.startswith('dcl_') and x.name != 'customdata']; mine = ['sync' if m.startswith('sync') else m for m in mine]; theirs = ['sync' if m.startswith('sync') else m for m in theirs]
        same = mine == theirs; t, bind = dxbc.rewrite(b, n); open(f'{O}/{n}.metal', 'w').write(t); json.dump(bind, open(f'{O}/{n}.json', 'w'))
        r = subprocess.run(['xcrun', 'metal', '-target', 'air64-apple-macos13.0', '-fno-fast-math', '-w', '-c', f'{O}/{n}.metal', '-o', f'{O}/{n}.air'], capture_output=True, text=True)
        ok = same and not r.returncode; print('ok  ' if ok else 'FAIL', n, len(mine), 'instructions', '' if same else f'DIFF {[ (a, b_) for a, b_ in zip(mine, theirs) if a != b_][:3]} {len(theirs)}', next((l for l in r.stderr.split('\n') if 'error' in l), '')[-150:])
    except dxbc.Bad as e: ok = False; print('FAIL', n, e)
    bad += not ok
print(bad, 'failed')
