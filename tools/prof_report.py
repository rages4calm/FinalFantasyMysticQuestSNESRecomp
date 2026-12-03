"""Map an FFMQ_PROF sample file ("rva count") to function names.

usage: prof_report.py EXE SAMPLES [top]
Symbols come from llvm-nm (the mingw build keeps its COFF symbol table).
"""
import bisect, collections, os, subprocess, sys
exe, samples = sys.argv[1], sys.argv[2]
top = int(sys.argv[3]) if len(sys.argv) > 3 else 40
nm = os.environ.get("LLVM_NM", "llvm-nm")
syms = []
for line in subprocess.run([nm, "--defined-only", exe], capture_output=True, text=True).stdout.splitlines():
    p = line.split(None, 2)
    if len(p) == 3 and p[1] in "tT":
        syms.append((int(p[0], 16), p[2]))
syms.sort()
addrs = [a for a, _ in syms]
base = 0x140000000
by_fn, total, outside = collections.Counter(), 0, 0
for line in open(samples):
    if line.startswith("#"): print(line.strip()); continue
    parts = line.split()
    if parts[0] == "MOD":
        n = int(parts[-1]); total += n; outside += n; by_fn["[dll] " + " ".join(parts[1:-1])] += n; continue
    via = parts[0] == "VIA"
    if via: parts = parts[1:]
    rva, n = int(parts[0], 16), int(parts[1]); total += n
    if via:
        outside += n; i = bisect.bisect_right(addrs, base + rva) - 1
        by_fn["[in a DLL, called from] " + (syms[i][1] if i >= 0 else "?")] += n; continue
    i = bisect.bisect_right(addrs, base + rva) - 1
    by_fn[syms[i][1] if i >= 0 else "?"] += n
print(f"{total} samples, {outside} ({100*outside/max(total,1):.1f}%) outside the exe (system DLLs, drivers, waits)")
for fn, n in by_fn.most_common(top):
    print(f"{100*n/total:6.2f}%  {n:7d}  {fn}")
