import struct,sys
for p in sys.argv[1:]:
    b=open(p,'rb').read(); pe=struct.unpack_from('<I',b,0x3c)[0]
    mach,n=struct.unpack_from('<HH',b,pe+4); opt=struct.unpack_from('<H',b,pe+20)[0]; magic=struct.unpack_from('<H',b,pe+24)[0]
    linker=b[pe+26],b[pe+27]; ts=struct.unpack_from('<I',b,pe+8)[0]
    sec=pe+24+opt; secs=[]
    for i in range(n):
        nm=b[sec+40*i:sec+40*i+8].rstrip(b'\0').decode('latin-1'); vs,va,rs,rp=struct.unpack_from('<IIII',b,sec+40*i+8); secs.append(f'{nm}:{rs//1024}K')
    import time
    print(f"{p.split('/')[-1]:24} mach={hex(mach)} {'PE32+' if magic==0x20b else 'PE32'} linker={linker[0]}.{linker[1]} built={time.strftime('%Y-%m-%d',time.gmtime(ts))} size={len(b)//1024}K  {' '.join(secs)}")
