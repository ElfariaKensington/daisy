# Extract an InstallShield 10.x "name\0path\0ver\0size\0<data>" overlay stream. Refuses paths that escape OUT.
import os,sys
src,start,out=sys.argv[1],int(sys.argv[2],0),os.path.realpath(sys.argv[3])
f=open(src,'rb'); total=os.path.getsize(src); f.seek(start); n=0
def field():
    s=b''
    while True:
        c=f.read(1)
        if not c or c==b'\0': return s.decode('latin-1')
        s+=c
        if len(s)>1024: raise SystemExit(f'field too long at {f.tell()}')
while f.tell()<total:
    pos=f.tell(); name=field(); path=field(); ver=field(); sz=field()
    if not sz.isdigit(): print('STOP: not an entry at',hex(pos),repr(name[:40])); break
    sz=int(sz); rel=path.replace('\\','/').lstrip('/')
    dst=os.path.realpath(os.path.join(out,rel))
    if not dst.startswith(out+os.sep): raise SystemExit(f'REFUSED path {path!r}')
    os.makedirs(os.path.dirname(dst),exist_ok=True)
    with open(dst,'wb') as o:
        left=sz
        while left: c=f.read(min(left,1<<20)); o.write(c); left-=len(c)
    n+=1; print(f'{sz:>11} {rel}')
print('entries',n,'end',hex(f.tell()),'of',hex(total))
