#!/usr/bin/env python3
"""Make the symbol ordering file of the variables a level's frames touch.

usage: hotdata.py LOG ELF NM [PERF] > code/ps2/hot-data.txt

LOG: a run's console with the "ps2: page <va> <count>" lines (ps2_sys.cpp's
VM report: the pages of VM with TLB refills over 50 frames). ELF: the
jasp.elf of that run. NM: llvm-nm. Every variable of the program's data and
bss (smaller than a page) that lies on such a page is written, in address
order: linked first, they fill a few pages instead of being spread over the
whole bss. The large arrays stay where they are.

PERF: a profile of the same run's play (the kernel's .perf, <mx/perf.h>; only
the samples of the frames measured, see the runner's PERF=). The functions
its samples fall in (pc and ra) are written after the variables, the most
sampled first: linked together they fill a few pages of code.
"""
import bisect
import struct
import subprocess
import sys

PAGE = 32768


def main():
    log, elf, nm = sys.argv[1:4]
    pages = set()
    for line in open(log, errors="replace"):
        f = line.split()
        if len(f) >= 4 and f[0] == "ps2:" and f[1] == "page":
            pages.add(int(f[2], 16) & ~(PAGE - 1))
    out = subprocess.run([nm, "-S", "--defined-only", elf], capture_output=True, text=True,
                         check=True).stdout
    hot = []
    for line in out.splitlines():
        f = line.split()
        if len(f) != 4 or f[2] not in "bBdD":
            continue
        a, n = int(f[0], 16), int(f[1], 16)
        if n == 0 or n >= PAGE or a < 0x08000000:
            continue
        if any(p in pages for p in range(a & ~(PAGE - 1), a + n, PAGE)):
            hot.append((a, f[3]))
    for a, name in sorted(hot):
        print(name)
    print(f"hotdata: {len(hot)} variables", file=sys.stderr)
    if len(sys.argv) > 4:
        hot_code(sys.argv[4], out)


def hot_code(perf, nm_out):
    funcs = []
    for line in nm_out.splitlines():
        f = line.split()
        if len(f) == 4 and f[2] in "tT" and int(f[1], 16):
            funcs.append((int(f[0], 16), int(f[1], 16), f[3]))
    funcs.sort()
    starts = [a for a, n, name in funcs]
    d = open(perf, "rb").read()
    hs, rs, ps = struct.unpack_from("<III", d, 12)
    nrec, nprocs = struct.unpack_from("<I", d, 44)[0], struct.unpack_from("<I", d, 68)[0]
    off = hs + nprocs * ps
    nrec = min(nrec, (len(d) - off) // rs)
    count = {}
    for i in range(nrec):
        pc, ra = struct.unpack_from("<II", d, off + i * rs)
        for a in (pc, ra):
            k = bisect.bisect_right(starts, a) - 1
            if k >= 0 and a < funcs[k][0] + funcs[k][1]:
                count[funcs[k][2]] = count.get(funcs[k][2], 0) + 1
    for name, c in sorted(count.items(), key=lambda x: -x[1]):
        print(name)
    print(f"hotdata: {len(count)} functions", file=sys.stderr)


if __name__ == "__main__":
    main()
