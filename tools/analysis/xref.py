#!/usr/bin/env python3
# Cross-references to given addresses in main.dol: direct calls (bl), address
# loads (lis+addi/ori pairs, as callbacks are passed), and data words (tables).
#   xref.py main.dol functions.map ADDR [ADDR...]
import bisect, struct, sys
dol, mp = sys.argv[1], sys.argv[2]
targets = {int(a, 16) for a in sys.argv[3:]}
d = open(dol, 'rb').read()
secs = []
for i in range(18):
    off, addr, size = (struct.unpack_from('>I', d, o + i*4)[0] for o in (0, 0x48, 0x90))
    if size: secs.append((addr, size, off, i < 7))
lines = [l.split() for l in open(mp) if l.strip()]
starts = sorted(int(p[0], 16) for p in lines)
startset = set(starts)
names = {int(p[0], 16): p[1] for p in lines if len(p) > 1 and p[1].lower() != p[0].lower()}
def fn(a):
    i = bisect.bisect_right(starts, a) - 1
    return starts[i] if i >= 0 else 0
def nm(a): return '%08X %s' % (fn(a), names.get(fn(a), '-'))
for a0, size, off, is_text in secs:
    if is_text:
        regs = {}
        for k in range(0, size, 4):
            a = a0 + k
            if a in startset: regs = {}
            w = struct.unpack_from('>I', d, off + k)[0]
            op = w >> 26; rD = (w >> 21) & 31; rA = (w >> 16) & 31; imm = w & 0xFFFF
            s = imm - 0x10000 if imm & 0x8000 else imm
            if op == 18:
                o2 = w & 0x3FFFFFC
                if o2 & 0x2000000: o2 -= 0x4000000
                t = (a + o2) & 0xFFFFFFFF if not (w & 2) else o2 & 0xFFFFFFFF
                if t in targets: print('%-4s %08X -> %08X   in %s' % ('bl' if w & 1 else 'b', a, t, nm(a)))
            if op == 15 and rA == 0: regs[rD] = (imm << 16) & 0xFFFFFFFF
            elif op == 14 and rA in regs:
                v = (regs[rA] + s) & 0xFFFFFFFF; regs[rD] = v
                if v in targets: print('addr %08X  &%08X   in %s' % (a, v, nm(a)))
            elif op == 24 and rA in regs:
                v = regs[rA] | imm; regs[rD] = v
                if v in targets: print('addr %08X  &%08X   in %s' % (a, v, nm(a)))
    else:
        for k in range(0, size - 3, 4):
            v = struct.unpack_from('>I', d, off + k)[0]
            if v in targets: print('data %08X holds %08X' % (a0 + k, v))
