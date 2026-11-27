"""refused_m32.py <32-bit Mac executable>: direct branch targets the reader refused to treat as code, and why."""
import sys, os, collections
H = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); sys.path.insert(0, H)
from pe2mac.macho32 import MachO, MRewriter
from pe2mac.rewrite import X, JCC
img = MachO(sys.argv[1]); rw = MRewriter(img, 'm'); rw.discover()
miss = set(); BR = JCC | {'call', 'jmp'}
for rva, i in rw.insns.items():
    if i.mnemonic in BR and i.operands and i.operands[0].type == X.X86_OP_IMM:
        t = i.operands[0].imm
        if t not in rw.insns and t not in img.stubs and not rw.is_pc_thunk(t): miss.add(t)
why = collections.Counter(); ex = {}
for a in sorted(miss):
    rw.why = ''; new = rw.decode_from(a, speculative=True)
    if new is None: r = 'decode:' + rw.why
    else:
        r = 'accepted now'
        for rva, insn in sorted(new.items()):
            if insn.mnemonic == 'nop': continue
            if rva in rw.covered: r = 'covered'; break
            if insn.mnemonic in rw.ODD or insn.mnemonic.startswith('bnd'): r = 'odd:' + insn.mnemonic; break
            if insn.mnemonic in ('push', 'pop') and insn.operands[0].size != 4: r = 'pushsize'; break
            if insn.prefix[1]: r = 'seg:' + insn.mnemonic + ' ' + insn.op_str; break
            if insn.prefix[2] == 0x66 and insn.mnemonic in ('push', 'pop', 'call', 'jmp', 'ret'): r = 'op16'; break
            if insn.prefix[3] == 0x67: r = 'addr16:' + insn.mnemonic + ' ' + insn.op_str; break
            if insn.bytes[0] == 0xf2 and insn.mnemonic in BR | {'ret'}: r = 'f2'; break
            if any(o.size == 6 for o in insn.operands if o.type == X.X86_OP_MEM): r = 'fword'; break
            if any(k in rw.insns for k in range(rva + 1, rva + insn.size)): r = 'overlap'; break
    why[r] += 1; ex.setdefault(r, hex(a))
print('direct targets not rewritten:', len(miss)); print(why.most_common(10)); print(ex)
