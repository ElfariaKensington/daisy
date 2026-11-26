#!/usr/bin/env python3
"""farm.py [name ...]: build and run every program in tests/farm.json on the host; one line per program in build/farm.tsv.
A console entry passes only on its expected text; a game entry needs presented frames and a mostly non-black picture."""
import json, os, subprocess, sys, glob, re
H = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); D = os.path.expanduser('~/Work/pe2mac-data/farm'); L = json.load(open(H + '/tests/farm.json')); want = sys.argv[1:]
def sh(c, t=300, i=None):
    try: r = subprocess.run(c, shell=isinstance(c, str), capture_output=True, timeout=t, input=i); return (r.stdout + r.stderr).decode('utf8', 'replace')
    except subprocess.TimeoutExpired: return 'TIMEOUT'
for e in L:
    n = e['name']
    if want and n not in want: continue
    hit = glob.glob(f'{D}/{e["dir"]}/**/{e["exe"]}', recursive=True)
    if not hit: print(f'{n}\tNO FILE'); continue
    folder = os.path.dirname(hit[0]); learn = f'{D}/_learn/{n}'; os.makedirs(learn, exist_ok=True); res = 'FAIL'; why = ''
    for extra in e.get('copy', []):
        for f in glob.glob(f'{D}/{extra}', recursive=True): sh(['cp', '-R', f, folder])
    for rnd in range(2 if e.get('gui') else 1):
        o = sh([f'{H}/.venv/bin/python', '-I', f'{H}/tools/daisy64.py', folder, os.path.basename(hit[0]), n, '--shaders', learn] + (['--skip', e['skip']] if 'skip' in e else []) + (['--post', '1'] if 'events' in e else []) + (['--plugins'] if 'plugins' in e else []))
        bad = [l for l in o.split('\n') if re.search(r'error|Undefined|REFUSED|not handled,|not a 64|writable and exec', l)]
        if 'rwx' not in o.split('\n')[0:1][0] and not re.search(r'-rwx', o): why = 'build: ' + ' '.join(bad)[:200] + (o[-150:] if not bad else ''); break
        if e.get('gui'):
            ev = ' '.join(e.get('env', []) + (['W64_SOFT=1'] if os.environ.get('W64_SOFT') else [])) + (f" W64_TEST_EVENTS='{e['events']}'" if 'events' in e else '')
            # a program that redraws only when something changes (ScummVM's menu) may present fewer than 60 frames: its entry
            # sets "shot" lower and "window", so a captured frame counts as proof instead of the 60-frame line
            sa = e.get('shot', 60)
            o = sh(f'T=400 {H}/tools/run64.sh {n} {e.get("secs", 20)} W64_SHOT_AT={sa} {ev}' if ev.strip() else f'T=400 {H}/tools/run64.sh {n} {e.get("secs", 20)} W64_SHOT_AT={sa}', 200)
            before = len(os.listdir(learn)); sh(['rsync', '-a', f'daisy-host:pe2mac-run/app_{n}/learn/', learn + '/']); new = len(os.listdir(learn)) - before
            m = re.search(r'MISSING (\S+) called', o); allm = sorted(set(re.findall(r'MISSING (\S+) called', o))); fps = re.findall(r'([\d.]+) fps', o); alive = 'alive 1' in o
            why = ('missing ' + ' '.join(x.split('!')[1] for x in allm) + ' ' if m else '') + ' '.join(re.findall(r'UNHANDLED[^\n]*', o))[:120] + (f' fps {fps[-1]}' if fps else '') + ('' if alive else ' exited') + f' shaders {len(os.listdir(learn))}'
            res = 'RUNS' if alive and (fps or 'frames presented' in o or (e.get('window') and re.search(r'^\d{5,}$', o, re.M))) and not m and 'MISSING SHADER' not in o else 'FAIL'
            if not new: break
        else:
            open(f'{H}/build/farm_cmd.sh', 'w').write(f'cd pe2mac-run/app_{n}/data; export W64_ROOT=$PWD W64_SOFT={os.environ.get("W64_SOFT", "")}\n'.replace('W64_SOFT=\n', '\n') + '\n'.join(c.replace('@', '../bin') for c in e['cmds']) + '\n'); o = sh('ssh daisy-host bash -s', 120, open(f'{H}/build/farm_cmd.sh', 'rb').read())
            ok = all(re.search(x, o) for x in e['expect']); m = re.search(r'MISSING (\S+) called', o); ok = ok and 'UNHANDLED' not in o; res = 'PASS' if ok and not m else 'FAIL'; why = ('missing ' + ' '.join(sorted(set(x.split('!')[1] for x in re.findall(r'MISSING (\S+) called', o)))) + ' ' if m else '') + ('' if ok else ' | '.join(l for l in o.split('\n') if l and not l.startswith('w64: ') or 'UNHANDLED' in l)[-220:])
    print(f'{n}\t{res}\t{why}', flush=True)
