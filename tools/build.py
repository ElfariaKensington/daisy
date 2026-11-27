# Rewrite a program's PE modules and link them with the runtime into one native macOS executable.
#   build.py <gamedir> <outdir> <exe> <dll> ...
import os, re, subprocess, sys
from concurrent.futures import ProcessPoolExecutor
HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CC = ['clang', '-target', 'x86_64-apple-macos13']

def find(gamedir, name):
    for f in os.listdir(gamedir):
        if f.lower() == name.lower(): return os.path.join(gamedir, f)
    raise SystemExit(f'{name} not in {gamedir}')

def prefix(name): return 'm_' + re.sub(r'[^a-z0-9]', '_', name.lower())

def one(job):
    path, pfx, base, out = job
    s = out + '.s'
    rw = os.path.join(HERE, 'pe2mac', 'rewrite.py')
    if os.path.exists(out + '.o') and os.path.exists(out + '.base') and open(out + '.base').read() == hex(base) \
            and os.path.getmtime(out + '.o') > max(os.path.getmtime(rw), os.path.getmtime(path)):
        return f'{os.path.basename(path)}: up to date'
    r = subprocess.run([sys.executable, '-I', os.path.join(HERE, 'pe2mac', 'rewrite.py'), path, pfx, s, '--base', hex(base)],
                       capture_output=True, text=True)
    if r.returncode: return f'REWRITE FAILED {path}\n{r.stderr}'
    c = subprocess.run(CC + ['-c', s, '-o', out + '.o'], capture_output=True, text=True)
    if c.returncode: return f'ASSEMBLE FAILED {path}\n{c.stderr[:3000]}'
    open(out + '.base', 'w').write(hex(base))
    return r.stdout.strip()

def auto_modules(gamedir, exe):
    """The program's own libraries: those its modules import, and those named in a module's bytes (loaded by name while
    running). Returns (needed, optional): a library that is only named may fail to rewrite without stopping the build."""
    sys.path.insert(0, HERE); from pe2mac.rewrite import PE
    import struct
    idx = {f.lower(): os.path.join(gamedir, f) for f in os.listdir(gamedir) if f.lower().endswith(('.dll', '.exe'))}
    def is32(p):
        b = open(p, 'rb').read(4096)
        try: return b[:2] == b'MZ' and struct.unpack_from('<H', b, struct.unpack_from('<I', b, 0x3c)[0] + 4)[0] == 0x14c
        except struct.error: return False
    def imports(p):
        pe = PE(p); out = []; rva = pe.dirs[1][0]
        while rva:
            _, _, _, nm, _ = struct.unpack_from('<IIIII', pe.b, pe.off(rva)); rva += 20
            if not nm: break
            out.append(pe.b[pe.off(nm):].split(b'\0')[0].decode('latin1').lower())
        return out
    need, opt, q = [], [], [exe.lower()]; seen = set(q)
    while q:
        k = q.pop(0); raw = open(idx[k], 'rb').read().lower()
        for d in imports(idx[k]):
            if d in idx and d not in seen and d != 'dbghelp.dll' and is32(idx[d]): seen.add(d); need.append(d); q.append(d)
        for d in sorted(idx):
            if d.endswith('.dll') and d not in seen and d != 'dbghelp.dll' and is32(idx[d]) and (d.encode() in raw or d.encode('utf-16le') in raw or d[:-4].encode() + b'\0' in raw):
                seen.add(d); opt.append(d); q.append(d)
    return need, opt

def main():
    gamedir, outdir, exe, dlls = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
    os.makedirs(outdir, exist_ok=True); optional = set()
    if dlls == ['--auto']:
        need, opt = auto_modules(gamedir, exe); dlls = need + opt; optional = {prefix(d) for d in opt}
        print('modules:', ' '.join(dlls))
    jobs, regs, base = [], [], 0x01000000
    for name in [exe] + dlls:
        path = find(gamedir, name)
        import struct
        b = open(path, 'rb').read(4096); pe = struct.unpack_from('<I', b, 0x3c)[0]
        size = struct.unpack_from('<I', b, pe + 24 + 56)[0]
        if name == exe:
            mb = struct.unpack_from('<I', b, pe + 24 + 28)[0]
        else:
            mb = base; base = (base + size + 0xffff) & ~0xffff
        jobs.append((path, prefix(name), mb, os.path.join(outdir, prefix(name))))
        regs.append((os.path.basename(path), prefix(name), size))
    if base > 0x1f000000: raise SystemExit('modules do not fit below 0x1f000000')
    with ProcessPoolExecutor(max_workers=os.cpu_count() or 6) as ex:
        done = 0; tot = sum(os.path.getsize(j[0]) for j in jobs)
        for j, r in zip(jobs, ex.map(one, jobs)):
            print(r); done += os.path.getsize(j[0]); print('@P rewrite %.4f' % (done / tot), flush=True)
    bad = [j for j in jobs if not os.path.exists(j[3] + '.o')]
    if any(j[1] not in optional for j in bad): raise SystemExit('a needed module was not rewritten: ' + ' '.join(os.path.basename(j[0]) for j in bad if j[1] not in optional))
    for j in bad: print('left out (did not rewrite):', os.path.basename(j[0]))
    jobs = [j for j in jobs if j not in bad]; regs = [r for r in regs if r[1] not in {j[1] for j in bad}]
    with open(os.path.join(outdir, 'modules.c'), 'w') as f:
        f.write('#include "pe2.h"\n')
        for _, p, _s in regs: f.write(f'extern const pe2_moddesc {p}_mod;\n')
        f.write('const pe2_modreg pe2_modules[] = {\n')
        for n, p, sz in regs: f.write(f'    {{"{n}", &{p}_mod, {sz:#x}}},\n')
        f.write('    {0, 0, 0}};\n')
        f.write(f'const char *pe2_program_exe = "{os.path.basename(find(gamedir, exe))}";\n')
    rt = os.path.join(HERE, 'runtime')
    srcs = [os.path.join(rt, f) for f in sorted(os.listdir(rt)) if f.endswith(('.c', '.s', '.m'))]
    objs = [j[3] + '.o' for j in jobs]
    exe_out = os.path.join(outdir, os.path.splitext(os.path.basename(exe))[0].lower())
    cmd = CC + ['-O1', '-g', '-w', '-I', rt, f'-ffile-prefix-map={HERE}=.', f'-ffile-prefix-map={os.path.abspath(outdir)}=.', '-o', exe_out] + srcs + [os.path.join(outdir, 'modules.c')] + objs + \
          ['-Wl,-pagezero_size,0x1000', '-Wl,-image_base,0xa0000000', '-Wl,-no_pie', '-Wl,-no_fixup_chains', '-Wl,-w',   # without -no_fixup_chains a newer linker ignores the load address
          
           '-framework', 'Cocoa', '-framework', 'Metal', '-framework', 'QuartzCore', '-framework', 'CoreGraphics', '-framework', 'ImageIO', '-framework', 'CoreServices', '-framework', 'AudioToolbox']
    r = subprocess.run(cmd, capture_output=True, text=True)
    print('@P compile 1.0', flush=True); print(r.stderr[-4000:] if r.returncode else 'linked ' + exe_out)
    sys.exit(r.returncode)

if __name__ == '__main__':
    main()
