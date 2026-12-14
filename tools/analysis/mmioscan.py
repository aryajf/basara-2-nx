#!/usr/bin/env python3
# Every function in main.dol that touches MMIO the libdol-nx runtime does not emulate,
# and is not bound to a native (so it would raise "MMIO ... blocked" when it runs).
import bisect, json, struct, sys
DOL, MAP, BIND = sys.argv[1:4]
d = open(DOL, 'rb').read()
secs = []
for i in range(18):
    off, addr, size = (struct.unpack_from('>I', d, o + i*4)[0] for o in (0, 0x48, 0x90))
    if size: secs.append((addr, size, off))
def rd32(a):
    for addr, size, off in secs:
        if addr <= a < addr + size: return struct.unpack_from('>I', d, off + a - addr)[0]
    return None
lines = [l.split() for l in open(MAP) if l.strip()]
starts = sorted(int(p[0], 16) for p in lines)
names = {int(p[0], 16): p[1] for p in lines if len(p) > 1 and p[1].lower() != p[0].lower()}
bound = {int(v, 16) for v in json.load(open(BIND)).values()}
def handled(ea, write):
    a = ea & ~0x01000000 if (ea >> 24) == 0xCD and (ea & 0xFFF000) in (0x006000,) else ea
    if 0xCC008000 <= ea < 0xCC008008: return write                     # GPU FIFO (write only)
    m = ea & ~0x01000000                                              # CC/CD mirror for SI/EXI
    if 0xCC000000 <= ea < 0xCC000080: return True                     # CP
    if 0xCC001000 <= ea < 0xCC001100: return True                     # PE
    if 0xCC002000 <= ea < 0xCC002100: return True                     # VI
    if 0xCC003000 <= ea < 0xCC003100: return True                     # PI
    if 0xCC004000 <= ea < 0xCC004080: return True                     # MI
    if 0xCC006400 <= m < 0xCC006500: return True                      # SI
    if 0xCC006800 <= m < 0xCC00683C: return True                      # EXI
    if 0xCD800000 <= ea < 0xCD800200:
        o = ea - 0xCD800000
        return o in (0x18, 0x24, 0x3C, 0x70, 0x180, 0x1CC, 0x1D0) or 0xC0 <= o <= 0xDC
    return False
def region(ea):
    m = ea & ~0x01000000
    for lo, hi, n in ((0xCC005000, 0xCC005200, 'DSP'), (0xCC006000, 0xCC006400, 'DI'), (0xCC006C00, 0xCC006C20, 'AI')):
        if lo <= m < hi: return n
    if 0xCD000000 <= ea < 0xCD000400: return 'HW'
    if 0xCD800000 <= ea < 0xCD800400: return 'HW8'
    return 'MMIO'
out = []
for idx, a in enumerate(starts):
    if a in bound: continue
    e = starts[idx + 1] if idx + 1 < len(starts) else a + 0x400
    if e - a > 0x4000: e = a + 0x4000
    regs = {}; bad = set()
    for pc in range(a, e, 4):
        w = rd32(pc)
        if w is None: break
        op = w >> 26; rD = (w >> 21) & 31; rA = (w >> 16) & 31; imm = w & 0xFFFF
        simm = imm - 0x10000 if imm & 0x8000 else imm
        if op == 15 and rA == 0: regs[rD] = (imm << 16) & 0xFFFFFFFF
        elif op == 14 and rA in regs: regs[rD] = (regs[rA] + simm) & 0xFFFFFFFF
        elif op == 24 and rA in regs: regs[rD] = regs[rA] | imm
        elif op in (32, 33, 34, 35, 40, 41, 42, 43, 36, 37, 38, 39, 44, 45, 46, 47) and rA in regs:
            ea = (regs[rA] + simm) & 0xFFFFFFFF
            if (ea >> 24) in (0xCC, 0xCD):
                write = op in (36, 37, 38, 39, 44, 45)
                if not handled(ea, write): bad.add(('W' if write else 'R') + region(ea) + ':%08X' % ea)
        elif op == 18 and (w & 1) == 0 and (w & 2) == 0 and pc != a:      # plain b: maybe tail of function
            pass
        if op == 19 and (w & 0x7FE) == 0x20 and (w >> 21) == 20:            # blr ends linear scan state
            regs = {}
    if bad: out.append((a, names.get(a, '-'), sorted(bad)))
for a, n, bad in out:
    print('%08X %-34s %s' % (a, n, ' '.join(bad)[:150]))
print(len(out), 'unbound functions touch unemulated MMIO')
