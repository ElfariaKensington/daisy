"""gap_m32.py <32-bit Mac executable>...: what each program imports that the m32 runtime does not provide yet."""
import sys, os, re, glob, subprocess
H = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
have = set()
for f in glob.glob(H + '/m32/*.c') + glob.glob(H + '/m32/*.m') + glob.glob(H + '/m32/*.h'):
    t = open(f).read(); have |= set(re.findall(r'^MAC\((\w+)\)', t, re.M))
    for m in re.finditer(r'^[MC]1\(.*$', t, re.M): have |= set(re.findall(r'[MC]1\((\w+)\)', m.group(0)))
    have |= set(re.findall(r'"_(\w+)"', t[t.find('is_data'):t.find('is_data') + 900])) if 'is_data' in t else set()
for exe in sys.argv[1:]:
    out = subprocess.run([sys.executable, '-I', H + '/pe2mac/macho32.py', exe, '--imports'], capture_output=True, text=True).stdout
    tot = miss = 0; print(os.path.basename(exe))
    for l in out.splitlines():
        lib, rest = l.split(' (', 1); names = rest.split('): ', 1)[1].split(); m = [n for n in names if n.split('$')[0][1:] not in have and n not in have and n != 'dyld_stub_binder']
        tot += len(names); miss += len(m)
        if m: print(f'  {lib}: {len(m)}/{len(names)} missing: ' + ' '.join(m))
    print(f'  TOTAL {miss} missing of {tot}')
