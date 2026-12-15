# insnprof.py <pcsamples.bin> <symbols.txt> <elf> : classify game-thread samples in translated
# functions by the host instruction they landed on (and the one before it).
import sys, re, subprocess, collections, bisect
sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
import pcprof
samples, syms, elf = sys.argv[1:4]
addrs, names = pcprof.load_symbols(syms)
main, gx, stacks, secs = pcprof.read_samples(samples)
# odd ticks only (unbiased since build 18 anyway)
pcs = [s[0] for s in main]
byfunc = collections.defaultdict(list)
for pc in pcs:
    i = bisect.bisect_right(addrs, pc) - 1
    if i < 0: continue
    byfunc[i].append(pc)
total = len(pcs)
trans = {i: v for i, v in byfunc.items() if names[i].startswith('func_') or names[i].startswith('Basara2_')}
ntrans = sum(len(v) for v in trans.values())
print(f'samples {total}, in translated/native functions {ntrans} ({100*ntrans/total:.1f}%)')
top = sorted(trans.items(), key=lambda kv: -len(kv[1]))[:60]
cls = collections.Counter()
examples = collections.defaultdict(collections.Counter)
OBJ = '/opt/devkitpro/devkitA64/bin/aarch64-none-elf-objdump'
for i, pcl in top:
    start, end = addrs[i], addrs[i + 1]
    out = subprocess.run([OBJ, '-d', '--no-show-raw-insn', f'--start-address={start:#x}', f'--stop-address={end:#x}', elf],
                         capture_output=True, text=True).stdout
    ins = {}
    order = []
    for line in out.splitlines():
        m = re.match(r'\s*([0-9a-f]+):\s+(\S+)\s*(.*)', line)
        if m:
            a = int(m.group(1), 16); ins[a] = (m.group(2), m.group(3)); order.append(a)
    for pc in pcl:
        op, args = ins.get(pc, ('?', ''))
        prev = ins.get(pc - 4, ('?', ''))
        # a sample usually lands on the instruction after a stalled one: look at both
        def kind(op, args):
            if op in ('rev', 'rev16') or (op == 'rev' ): return 'byteswap'
            if 'PageBias' in args or 'PageTable' in args: return 'pagetable-addr'
            if op.startswith(('ldr', 'ldur', 'ldp', 'str', 'stur', 'stp', 'ld1', 'st1')):
                if '[sp' in args: return 'stack spill/reload'
                if re.search(r'\[x\d+, [wx]\d+, (uxtw|lsl) #3\]', args): return 'pagetable-load'
                return 'load/store (guest or ctx)'
            if op in ('cbz', 'cbnz', 'tbz', 'tbnz') or op.startswith('b.') or op == 'b': return 'branch'
            if op in ('bl', 'blr', 'br', 'ret'): return 'call/ret'
            if op.startswith('f') or op in ('fmadd', 'fmul', 'fadd', 'fcvt') or args.startswith(('s', 'd', 'v')): return 'float/simd'
            if op == 'lsr' and args.endswith('#20'): return 'pagetable-index'
            if op == 'adrp': return 'address const'
            return 'alu'
        k = kind(op, args)
        pk = kind(*prev)
        cls[k] += 1
        examples[k][f'{op} {args}'.strip()[:50]] += 1
        cls['prev:' + pk] += 1
print('\n== sampled instruction class (share of samples in the top 60 functions)')
n = sum(v for k, v in cls.items() if not k.startswith('prev:'))
for k, v in sorted(((k, v) for k, v in cls.items() if not k.startswith('prev:')), key=lambda kv: -kv[1]):
    print(f'  {100*v/n:5.1f}%  {k}')
print('\n== class of the instruction BEFORE the sampled one (the stalled one, often)')
for k, v in sorted(((k[5:], v) for k, v in cls.items() if k.startswith('prev:')), key=lambda kv: -kv[1]):
    print(f'  {100*v/n:5.1f}%  {k}')
for k in ('load/store (guest or ctx)', 'stack spill/reload', 'alu'):
    print(f'\n-- {k}:', ', '.join(f'{e} ({c})' for e, c in examples[k].most_common(6)))
