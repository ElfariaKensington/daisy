#!/usr/bin/env python3
"""full.py: the whole regression, results in build/full_<time>/ (farm, older tests, pictures, purity)"""
import os, subprocess, json, time
H = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); os.chdir(H); O = f'build/full_{int(time.time())}'; os.makedirs(O); D = os.path.expanduser('~/Work/pe2mac-data/farm'); L = json.load(open('tests/farm.json'))
def sh(c): r = subprocess.run(c, shell=True, capture_output=True, stdin=subprocess.DEVNULL); return (r.stdout + r.stderr).decode('utf8', 'replace')
out = open(O + '/result.txt', 'w'); say = lambda s: (out.write(s + '\n'), out.flush())
say(sh('tools/farm.py'))
for t in ('tests/w64/run.sh', 'tests/w64/run2.sh', 'tests/d3d11/run.sh', 'tests/d3d11/runwin.sh'):
    l = sh('bash ' + t).split('\n'); say(f"{t}: ok {sum(x.startswith('ok') for x in l)} bad {sum(x.startswith('FAIL') or 'error:' in x for x in l)}")
for e in L:
    n = e['name']; sh(f'scp -q daisy-host:pe2mac-run/app_{n}/bin {O}/{n}'); say(sh(f'ORIG={D}/{e["dir"].split("/")[0]} tools/pure.sh {O}/{n}').strip().split('\n')[-1][:100])
    if e.get('gui') and not subprocess.run(f'scp -q daisy-host:pe2mac-run/app_{n}/shot.raw {O}/{n}.raw', shell=True).returncode:
        b = open(f'{O}/{n}.raw', 'rb').read(); p = [b[i:i+3] for i in range(0, len(b) - 3, 4 * 97)]; say(f'{n} picture: {len(set(p))} colors, {sum(max(x) > 16 for x in p) / len(p):.2f} not black')
say('DONE'); print(O)
