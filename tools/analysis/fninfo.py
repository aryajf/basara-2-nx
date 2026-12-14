#!/usr/bin/env python3
# Summarize PPC functions in main.dol: MMIO registers touched, strings referenced, calls.
import bisect, json, re, struct, subprocess, sys
DOL = sys.argv[1]; MAP = sys.argv[2]; BIND = sys.argv[3]; addrs = [int(a, 16) for a in sys.argv[4:]]
d = open(DOL, 'rb').read()
secs = []
for i in range(18):
    off, addr, size = struct.unpack_from('>I', d, i*4)[0], struct.unpack_from('>I', d, 0x48 + i*4)[0], struct.unpack_from('>I', d, 0x90 + i*4)[0]
    if size: secs.append((addr, size, off))
def rd(a, n):
    for addr, size, off in secs:
        if addr <= a < addr + size: return d[off + a - addr: off + a - addr + n]
    return None
def cstr(a):
    b = rd(a, 96)
    if not b: return None
    s = b.split(b'\0')[0]
    if len(s) >= 4 and all(32 <= c < 127 or c in (9, 10) for c in s): return s.decode()
    return None
starts = sorted(int(l.split()[0], 16) for l in open(MAP) if l.strip())
names = {}
for l in open(MAP):
    p = l.split()
    if len(p) >= 2 and p[1].lower() != p[0].lower(): names[int(p[0], 16)] = p[1]
rev = {}
for k, v in json.load(open(BIND)).items(): rev.setdefault(int(v, 16), []).append(k)
def fend(a):
    i = bisect.bisect_right(starts, a); return starts[i] if i < len(starts) else a + 0x400
for a in addrs:
    e = fend(a); n = (e - a) // 4
    regs = {}; mmio = []; strs = []; calls = []
    for i in range(n):
        w = struct.unpack('>I', rd(a + 4*i, 4))[0]
        op = w >> 26; rD = (w >> 21) & 31; rA = (w >> 16) & 31; imm = w & 0xFFFF; simm = imm - 0x10000 if imm & 0x8000 else imm
        if op == 15 and rA == 0: regs[rD] = (imm << 16) & 0xFFFFFFFF          # lis
        elif op in (14, 24) and rA in regs:                                   # addi / ori
            v = (regs[rA] + simm) & 0xFFFFFFFF if op == 14 else regs[rA] | imm
            s = cstr(v)
            if s: strs.append(s)
            regs[rD] = v
        elif op in (36, 37, 44, 45, 32, 33, 40, 41) and rA in regs:           # stw/stwu/sth/sthu/lwz/lwzu/lhz/lhzu
            ea = (regs[rA] + simm) & 0xFFFFFFFF
            if ea >> 24 in (0xCC, 0xCD):
                mmio.append(('W' if op in (36, 37, 44, 45) else 'R') + '%08X' % ea)
        elif op == 18 and (w & 3) == 1:                                       # bl
            t = (a + 4*i + ((w & 0x3FFFFFC) - (0x4000000 if w & 0x2000000 else 0))) & 0xFFFFFFFF
            calls.append(t)
    tag = ','.join(rev.get(a, [])) or names.get(a, '-')
    print('%08X..%08X (%d instr) [%s]' % (a, e, n, tag))
    if mmio: print('   mmio:', ' '.join(sorted(set(mmio))))
    if strs: print('   strings:', ' | '.join(sorted(set(s.strip()[:60] for s in strs)))[:400])
    cs = []
    for t in calls:
        cs.append('%08X%s' % (t, '(' + (','.join(rev.get(t, [])) or names.get(t, '')) + ')' if (rev.get(t) or names.get(t)) else ''))
    if cs: print('   calls:', ' '.join(cs)[:500])
