# Import closure: shipped DLLs get rewritten (recursed into); everything else is an OS DLL we implement natively.
import struct,sys,os,collections
G=sys.argv[1]; roots=sys.argv[2:]
idx={}
for d,_,fs in os.walk(G):
    for f in fs:
        if f.lower().endswith(('.dll','.exe')): idx.setdefault(f.lower(),os.path.join(d,f))
def imports(p):
    b=open(p,'rb').read(); pe=struct.unpack_from('<I',b,0x3c)[0]; n=struct.unpack_from('<H',b,pe+6)[0]; opt=struct.unpack_from('<H',b,pe+20)[0]
    secs=[struct.unpack_from('<IIII',b,pe+24+opt+40*i+8) for i in range(n)]
    def o(r):
        for vs,va,rs,rp in secs:
            if va<=r<va+max(vs,rs): return r-va+rp
    imp=struct.unpack_from('<I',b,pe+24+104)[0]; res={}
    if not imp: return res
    x=o(imp)
    while True:
        oft,_,_,nm,ft=struct.unpack_from('<IIIII',b,x); x+=20
        if not nm: break
        dll=b[o(nm):].split(b'\0')[0].decode().lower(); t=o(oft or ft); names=[]
        while True:
            e=struct.unpack_from('<I',b,t)[0]; t+=4
            if not e: break
            names.append(f'#{e&0xffff}' if e&0x80000000 else b[o(e)+2:].split(b'\0')[0].decode())
        res[dll]=names
    return res
seen=set(); os_api=collections.defaultdict(set); q=[idx[r.lower()] for r in roots]
while q:
    p=q.pop(); k=os.path.basename(p).lower()
    if k in seen: continue
    seen.add(k)
    for dll,names in imports(p).items():
        if dll in idx: q.append(idx[dll])
        else: os_api[dll].update(names)
print('rewrite (shipped):',len(seen),' '.join(sorted(seen)))
print('OS functions to implement:',sum(len(v) for v in os_api.values()))
for d,v in sorted(os_api.items(),key=lambda kv:-len(kv[1])): print(f'  {d}: {len(v)}')
