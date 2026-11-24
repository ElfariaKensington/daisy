import sys,collections
c=collections.Counter(l.strip() for l in open(sys.argv[1]) if l.strip())
g=lambda *ks: sum(c[k] for k in ks)
x87=sum(v for k,v in c.items() if k.startswith('f') and k not in('fxsave','fxrstor'))
sse=sum(v for k,v in c.items() if k.endswith(('ps','ss')) and k[0] not in 'f' and k not in('cmps','movs','lods','stos','scas'))
sd=sum(v for k,v in c.items() if k.endswith(('pd','sd')) and k not in('movsd','cmpsd','stosd','lodsd','scasd'))
print(f" instrs={sum(c.values())} distinct={len(c)} x87={x87} sse-float={sse} sse2-double={sd} mmx(emms)={c['emms']} 3dnow={g('femms','pfadd','pfmul')} cpuid={c['cpuid']} rdtsc={c['rdtsc']} int={c['int']} lock-prefixed={c['lock']} rep={g('rep','repne')}")
print(' top:',' '.join(f'{k}:{v}' for k,v in c.most_common(16)))
