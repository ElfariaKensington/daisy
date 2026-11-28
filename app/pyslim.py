"""pyslim.py <python root> <out root> <script>...: copy only the parts of a standalone Python that DAISY's tools import.
Run with that Python itself, so module lookup resolves inside its own standard library. The interpreter binary is
self-contained (no libpython), so the copy is bin/python3.12 plus the imported modules and their compiled extensions."""
import sys, os, shutil, modulefinder
src, out, scripts = os.path.realpath(sys.argv[1]), os.path.abspath(sys.argv[2]), sys.argv[3:]   # the real folder: module paths are reported that way
lib = os.path.join(src, 'lib', 'python3.12')
# startup modules (encodings, site and friends) plus everything the scripts reach
need = set(sys.modules.values())
for s in scripts:
    f = modulefinder.ModuleFinder(path=[os.path.dirname(os.path.abspath(s)), os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(s))), 'pe2mac')] + sys.path)
    f.run_script(s); need |= set(f.modules.values())
files = set()
for m in need:
    p = getattr(m, '__file__', None)
    if not p or not os.path.abspath(p).startswith(src + os.sep): continue
    p = os.path.abspath(p); files.add(p)
    if os.path.basename(p) == '__init__.py': files.add(p)
for d in ('encodings',):   # codecs are looked up by name at run time
    for f in os.listdir(os.path.join(lib, d)):
        if f.endswith('.py'): files.add(os.path.join(lib, d, f))
files.add(os.path.join(src, 'bin', 'python3.12'))
os.makedirs(os.path.join(out, 'lib', 'python3.12', 'lib-dynload'), exist_ok=True)   # how Python finds its exec_prefix
# capstone asks sysconfig for paths, which loads the build settings by name; its paths name the folder it was unpacked
# into, so they are put back to the upstream build prefix
sc = os.path.join(lib, '_sysconfigdata__darwin_darwin.py'); q = os.path.join(out, 'lib', 'python3.12', os.path.basename(sc))
t = open(sc).read().replace(src, '/install')
import re; t = re.sub(r'[^\'" ]*/inst/' + re.escape(os.path.basename(src.rstrip('/'))), '/install', t)   # also the folder it was first unpacked into, on any Mac
if os.path.expanduser('~') in t: sys.exit('pyslim: the build settings still name this Mac')
open(q, 'w').write(t)
for p in sorted(files):
    q = os.path.join(out, os.path.relpath(p, src)); os.makedirs(os.path.dirname(q), exist_ok=True); shutil.copy2(p, q)
os.symlink('python3.12', os.path.join(out, 'bin', 'python3'))
print(len(files), 'files')
