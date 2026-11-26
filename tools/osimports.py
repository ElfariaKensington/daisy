# Print every OS function (not satisfied by a shipped module) the closure of the given roots imports.
import sys; sys.dont_write_bytecode = True   # no .pyc cache: it records the folder the tools ran from
import sys,os,struct
sys.path.insert(0,os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
from pe2mac.rewrite import PE
G=sys.argv[1]; roots=sys.argv[2:]; idx={}
for d,_,fs in os.walk(G):
    for f in fs:
        if f.lower().endswith(('.dll','.exe')): idx.setdefault(f.lower(),os.path.join(d,f))
def imports(p):
    pe=PE(p); out={}; rva=pe.dirs[1][0]
    while rva:
        oft,_,_,nm,ft=struct.unpack_from('<IIIII',pe.b,pe.off(rva)); rva+=20
        if not nm: break
        dll=pe.b[pe.off(nm):].split(b'\0')[0].decode().lower(); t=oft or ft; names=[]
        while (e:=pe.u32(t)): names.append(f'#{e&0xffff}' if e&0x80000000 else pe.b[pe.off(e)+2:].split(b'\0')[0].decode()); t+=4
        out.setdefault(dll,[]).extend(names)
    return out
seen=set(); osf={}; q=list(roots)
while q:
    k=q.pop().lower()
    if k in seen or k not in idx: continue
    seen.add(k)
    for dll,ns in imports(idx[k]).items():
        if dll in idx and dll not in ('dbghelp.dll',): q.append(dll)
        else: osf.setdefault(dll,set()).update(ns)
for d in sorted(osf): print(f'{d} ({len(osf[d])}): '+' '.join(sorted(osf[d])))
