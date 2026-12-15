#!/usr/bin/env python3
"""Profil dari logs/pcsamples.bin (profiler di menu GAME, patch 0003 libdol-nx).

    python3 tools/analysis/pcprof.py <pcsamples.bin> <elf> [--top 40]

Isi file, per detik:
  (0xFFFFFFFF, ms)              penanda detik
  (pc, lr) ...                  sampel thread game (1 ms sekali)
  (0xFFFFFFFD, n) + n (pc, lr)  sampel thread render (core 2)
  (0xFFFFFFFC, n) + n (pc, lr)  sampel thread draw-pipe R2 (core 1, sejak build 38)
  (0xFFFFFFFE, which) + 8 kata  stack pendek thread game (0) / render (1) / pipe (2)
Semua alamat adalah offset dari awal modul = alamat di ELF (NRO di-link di 0).

<elf> adalah ELF hasil build sebelum jadi NRO (~/nx/basara2-nx/build/...),
dari build yang SAMA dengan NRO yang diprofil.
"""
import argparse
import bisect
import collections
import struct
import subprocess
import sys


def load_symbols(elf):
    # an ELF, or the `nm -n -C --defined-only` listing of one (symbols.txt,
    # kept beside each NRO copied to the Switch: output/builds/<sha>/)
    if elf.endswith(".txt"):
        out = open(elf, encoding="utf-8", errors="replace").read()
    else:
        nm = "/opt/devkitpro/devkitA64/bin/aarch64-none-elf-nm"
        out = subprocess.run([nm, "-n", "-C", "--defined-only", elf], capture_output=True, text=True,
                             check=True).stdout
    addrs, names = [], []
    for line in out.splitlines():
        parts = line.split(" ", 2)
        if len(parts) < 3 or parts[1] not in "tTwW":
            continue
        addrs.append(int(parts[0], 16))
        names.append(parts[2])
    return addrs, names


def symbolize(addrs, names, pc):
    i = bisect.bisect_right(addrs, pc) - 1
    return names[i] if i >= 0 else "?"


def read_samples(path):
    data = open(path, "rb").read()
    words = struct.unpack("<%dI" % (len(data) // 4), data[: len(data) // 4 * 4])
    main, gx, pipe, stacks, seconds = [], [], [], [], 0
    tick = 0  # the sample's millisecond within its second (the watchdog's tick)
    i = 0
    while i + 1 < len(words):
        a, b = words[i], words[i + 1]
        if a == 0xFFFFFFFF:
            seconds += 1
            tick = 0
            i += 2
        elif a == 0xFFFFFFFD:
            n = b
            i += 2
            for k in range(n):
                if i + 1 >= len(words):
                    break
                gx.append((words[i], words[i + 1]))
                i += 2
        elif a == 0xFFFFFFFC:
            n = b
            i += 2
            for k in range(n):
                if i + 1 >= len(words):
                    break
                pipe.append((words[i], words[i + 1]))
                i += 2
        elif a == 0xFFFFFFFE:
            stacks.append((b, words[i + 2 : i + 10]))
            i += 10
        else:
            main.append((a, b, tick))
            tick += 1
            i += 2
    return main, gx, pipe, stacks, seconds


def report(title, samples, addrs, names, top):
    if not samples:
        print(f"\n== {title}: tidak ada sampel")
        return
    by_fn = collections.Counter(symbolize(addrs, names, s[0]) for s in samples)
    by_caller = collections.Counter(symbolize(addrs, names, s[1]) for s in samples)
    total = len(samples)
    print(f"\n== {title}: {total} sampel")
    for name, count in by_fn.most_common(top):
        print(f"{100.0 * count / total:6.2f}%  {name[:150]}")
    print(f"\n-- {title}, pemanggil (lr) terbanyak")
    for name, count in by_caller.most_common(top // 2):
        print(f"{100.0 * count / total:6.2f}%  {name[:150]}")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("samples")
    parser.add_argument("elf")
    parser.add_argument("--top", type=int, default=40)
    parser.add_argument("--stacks", action="store_true", help="juga tampilkan stack sekali per detik")
    parser.add_argument("--odd", action="store_true",
                        help="thread game: hanya sampel tick ganjil. Watchdog meminta safe point di tick genap "
                        "tepat sebelum mengambil sampel, jadi sampel tick genap jatuh di safe point itu sendiri")
    args = parser.parse_args()
    addrs, names = load_symbols(args.elf)
    main_samples, gx_samples, pipe_samples, stacks, seconds = read_samples(args.samples)
    print(f"{seconds} detik, {len(main_samples)} sampel thread game, {len(gx_samples)} sampel thread render, "
          f"{len(pipe_samples)} sampel thread pipe")
    if args.odd:
        main_samples = [s for s in main_samples if s[2] % 2 == 1]
    report("thread game", main_samples, addrs, names, args.top)
    report("thread render", gx_samples, addrs, names, args.top)
    report("thread pipe (R2)", pipe_samples, addrs, names, args.top)
    if args.stacks:
        for which, title in ((0, "thread game"), (1, "thread render"), (2, "thread pipe")):
            print(f"\n== stack {title} (sekali per detik)")
            for w, words in stacks:
                if w != which:
                    continue
                chain = [symbolize(addrs, names, a)[:70] for a in words if a]
                print("  " + "  <-  ".join(chain))
    return 0


if __name__ == "__main__":
    sys.exit(main())
