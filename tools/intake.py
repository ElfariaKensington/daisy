#!/usr/bin/env python3
"""intake.py <installer, archive or folder> <output folder>: unpack a game the user owns and pick its program.
Prints one JSON line: {folder, exe, bits, top, engine}. Folders may be a Steam download (steamapps/common/<game>)."""
import sys, os, subprocess, json, glob, struct, shutil
src, out = sys.argv[1], sys.argv[2]; SKIP = ('unins', 'crash', 'redist', 'setup', 'vcredist', 'dxsetup', 'prereq', 'dotnet', 'launcher', 'config', 'updater', 'server', 'editor', 'helper', 'touchup', 'start_protected_game', 'easyanticheat', 'eac_', 'battleye', 'beservice', '_be.exe')
AC = ('easyanticheat', 'battleye', 'start_protected_game', 'beclient', 'equ8', 'nprotect', 'xigncode', 'vanguard', 'faceit', 'punkbuster', 'ricochet', 'mhyprot')
def anticheat(d):
    """anti-cheat shipped with the game: the game's own program is used, the anti-cheat is left out, and the app is built without a network"""
    return sorted({k for q, ds, fs in os.walk(d) for n in ds + fs for k in AC if k in n.lower()})
def unpack(f, d, depth=0):
    os.makedirs(d, exist_ok=True); head = open(f, 'rb').read(4 << 20)
    if b'Inno Setup' in open(f, 'rb').read():
        r = subprocess.run([sys.executable, '-I', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'inno.py'), f, d], capture_output=True, text=True)
        if r.returncode: sys.exit((r.stderr or r.stdout).strip()[-300:])
        return
    for c in [['7zz', 'x', '-y', '-o' + d, f], ['/usr/bin/tar', '-xf', f, '-C', d], ['unshield', '-d', d, 'x', f]]:
        if not shutil.which(c[0]): continue
        shutil.rmtree(d); os.makedirs(d)
        if subprocess.run(c, capture_output=True).returncode == 0 and os.listdir(d): break
    else: sys.exit('cannot unpack ' + f)
    if depth < 2:   # an archive or a first-stage installer may hold the real one
        for g in glob.glob(d + '/**/*', recursive=True):
            if g.lower().endswith(('.msi', '.cab', '.7z', '.zip', '.rar')) and os.path.getsize(g) > 20e6 and not exes(d): unpack(g, g + '_x', depth + 1)
def pe(f):
    try:
        with open(f, 'rb') as h: b = h.read(4096)
        o = struct.unpack_from('<I', b, 60)[0]; return {0x8664: 64, 0x14c: 32}.get(struct.unpack_from('<H', b, o + 4)[0]) if b[:2] == b'MZ' and b[o:o+4] == b'PE\0\0' else None
    except Exception: return None
def exes(d):
    r = []
    for g in glob.glob(d + '/**/*.exe', recursive=True):
        n = os.path.basename(g).lower(); b = pe(g)
        if not b or any(k in n for k in SKIP): continue
        s = os.path.getsize(g); q = os.path.dirname(g); dat = glob.glob(glob.escape(g[:-4]) + '_Data')
        r.append((s + (1 << 40 if dat or 'shipping' in n else 0) + (b == 64) * (1 << 20), g, b))
    return sorted(r, reverse=True)
if os.path.isdir(src): out = src
else: unpack(src, out)
e = exes(out)
if not e: sys.exit('no Windows program found')
_, g, b = e[0]; f = os.path.dirname(g); top = f; eng = ''
if f.replace('\\', '/').endswith('Binaries/Win64'): top = os.path.dirname(os.path.dirname(os.path.dirname(f))); eng = 'Unreal'
elif os.path.exists(f + '/UnityPlayer.dll'): eng = 'Unity IL2CPP' if os.path.exists(f + '/GameAssembly.dll') else 'Unity Mono (makes code while running: not supported)'
print(json.dumps(dict(folder=f, exe=os.path.basename(g), bits=b, top=top, engine=eng, anticheat=anticheat(top), offline=bool(anticheat(top)))))
