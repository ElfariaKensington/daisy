import sys,struct
b=open(sys.argv[1],'rb').read(); n=int(sys.argv[2]) if len(sys.argv)>2 else 40; t=int(sys.argv[3]) if len(sys.argv)>3 else 0; r=[]
for i in range(0,len(b),64):
    k,th,_,ret=struct.unpack_from('<QIIQ',b,i); nm=b[i+24:i+64].split(b'\0')[0].decode('latin1')
    if nm and (not t or th==t): r.append((k,th,ret,nm))
r.sort()
for x in r[-n:]: print(x[0],x[1],hex(x[2]),x[3])
