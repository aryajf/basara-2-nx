#!/usr/bin/env python3
# Guest threads in a libdol-nx MEM1 snapshot (logs/<run>/mem1.bin): state, what
# each waits on, and its stack back chain named from functions.map.
#   threads.py mem1.bin functions.map
import bisect, struct, sys
mem = open(sys.argv[1], 'rb').read()
lines = [l.split() for l in open(sys.argv[2]) if l.strip()]
starts = sorted(int(p[0], 16) for p in lines)
names = {int(p[0], 16): p[1] for p in lines if len(p) > 1 and p[1].lower() != p[0].lower()}
def ok(a, n=4): return 0x80000000 <= a and a + n <= 0x80000000 + len(mem)
def u32(a): return struct.unpack_from('>I', mem, a - 0x80000000)[0] if ok(a) else None
def u16(a): return struct.unpack_from('>H', mem, a - 0x80000000)[0] if ok(a, 2) else None
def s32(a):
    v = u32(a); return v - (1 << 32) if v is not None and v & 0x80000000 else v
def fname(a):
    if a is None or not (0x80004000 <= a < 0x80500000): return ''
    i = bisect.bisect_right(starts, a) - 1
    f = starts[i] if i >= 0 else 0
    return '%s+0x%X' % (names.get(f, '%08X' % f), a - f)
STATES = {1: 'READY', 2: 'RUNNING', 4: 'WAITING', 8: 'MORIBUND'}
cur = u32(0x800000E4)
head = u32(0x800000DC)
print('current thread (0x800000E4): %08X   active queue head %08X tail %08X' % (cur or 0, head or 0, u32(0x800000E0) or 0))
seen = set(); t = head
while t and ok(t, 0x320) and t not in seen:
    seen.add(t)
    st = u16(t + 0x2C8); susp = s32(t + 0x2CC); prio = s32(t + 0x2D0); q = u32(t + 0x2DC)
    mutex = u32(t + 0x2F0); r1 = u32(t + 0x4); lr = u32(t + 0x84); srr0 = u32(t + 0x198)
    print('\nthread %08X state=%s suspend=%d prio=%d queue=%08X mutex=%08X r1=%08X lr=%s srr0=%s' % (
        t, STATES.get(st, st), susp, prio, q or 0, mutex or 0, r1 or 0, fname(lr) or '%08X' % (lr or 0), fname(srr0) or '%08X' % (srr0 or 0)))
    sp = r1; depth = 0
    while sp and ok(sp, 8) and depth < 24:
        nxt = u32(sp); ra = u32(sp + 4)
        if depth and ra: print('    #%-2d sp=%08X ra=%08X %s' % (depth, sp, ra, fname(ra)))
        if not nxt or nxt <= sp: break
        sp = nxt; depth += 1
    t = u32(t + 0x2FC)  # linkActive.next
