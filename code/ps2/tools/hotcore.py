#!/usr/bin/env python3
"""hot-core.txt: the functions a level's play runs most, for the core's fast
text (the Makefile's HOT_CORE: their sections renamed .text.mx.fast.<name>,
which maxsdk's linker script keeps core, under its large TLB entries: no TLB
refills for them).

From a profile of a run (the kernel's perf, PERF= of the runner): the
program's functions in VM with samples, most sampled first, until KB of code.

usage: hotcore.py ELF PERF OUT [KB]   (KB: 512 by default)
"""
import os
import subprocess
import sys


def main():
    elf, perf, out = sys.argv[1], sys.argv[2], sys.argv[3]
    budget = int(sys.argv[4]) * 1024 if len(sys.argv) > 4 else 512 * 1024
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.normpath(os.path.join(here, "../../../../.."))
    mxperf = os.path.join(root, "libs/maxsdk/tools/mxperf.py")
    nm = os.path.join(root, "build/toolchain/llvm/feature/bin/llvm-nm")
    rep = subprocess.run([sys.executable, mxperf, "--elf", elf, "report", "--top", "100000", perf],
                         capture_output=True, text=True, check=True).stdout
    size = {}
    for l in subprocess.run([nm, "-S", elf], capture_output=True, text=True, check=True).stdout.splitlines():
        p = l.split()
        if len(p) == 4 and p[2] in "tT":
            size[p[3]] = int(p[1], 16)
    names, total = [], 0
    for l in rep.splitlines():
        p = l.split()
        # " 13.93%    164  vm   _Z19rp_ja_draw_elementsiPKj"
        if len(p) == 4 and p[0].endswith("%") and p[2] == "vm" and p[3] in size:
            if total + size[p[3]] > budget:
                break
            names.append(p[3])
            total += size[p[3]]
    with open(out, "w") as f:
        f.write("".join(n + "\n" for n in names))
    print(f"hotcore: {len(names)} functions, {total // 1024} KiB")


if __name__ == "__main__":
    main()
