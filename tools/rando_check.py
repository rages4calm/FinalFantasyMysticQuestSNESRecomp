#!/usr/bin/env python3
"""Check recomp/randomizer/overlay.txt against randomizer seeds.

    python tools/rando_check.py SEED.sfc [SEED.sfc ...]

Applies the overlay to a copy of the cfgs in memory (every drop rule must match
at least one line), then checks every remaining expect_bytes line against each
seed ROM. Exit 0 = every seed agrees with the overlay. Run it on seeds of every
website preset whenever the randomizer version or recomp/ changes
(docs/RANDOMIZER.md, "Updating the randomizer").
"""
import glob, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RECOMP = os.path.join(ROOT, "recomp")

def load_overlay():
    rules, version = [], None
    for n, line in enumerate(open(os.path.join(RECOMP, "randomizer", "overlay.txt"), encoding="utf-8"), 1):
        t = line.split("#")[0].split()
        if not t: continue
        if t[0] == "randomizer" and len(t) == 2: version = t[1]
        elif t[0] == "drop" and len(t) >= 3: rules.append((t[1], t[2:], n))
        else: sys.exit(f"overlay.txt:{n}: not understood: {line.strip()}")
    return version, rules

def apply(rules):
    files, used = {}, set()
    for path in glob.glob(os.path.join(RECOMP, "bank*.cfg")):
        name = os.path.basename(path)
        out = []
        for line in open(path, encoding="utf-8"):
            t = line.split("#")[0].split()
            hit = [r for r in rules if r[0] == name and t[:len(r[1])] == r[1]]
            if hit:
                used.update(r[2] for r in hit)
                out.append("# randomizer overlay: " + line)
            else:
                out.append(line)
        files[name] = out
    unused = [r for r in rules if r[2] not in used]
    return files, unused

def main():
    version, rules = load_overlay()
    files, unused = apply(rules)
    ok = True
    for r in unused:
        print(f"overlay.txt:{r[2]}: drop {r[0]} {' '.join(r[1])} matches nothing"); ok = False
    roms = {os.path.basename(p): open(p, "rb").read() for p in sys.argv[1:]}
    checked = 0
    for name, lines in sorted(files.items()):
        bank = int(re.search(r"bank([0-9a-f]{2})", name).group(1), 16)
        for n, line in enumerate(lines, 1):
            t = line.split("#")[0].split()
            if len(t) < 3 or t[0] != "expect_bytes": continue
            addr = int(t[1], 16); want = bytes(int(x, 16) for x in t[2:])
            off = (bank & 0x7F) * 0x8000 + (addr - 0x8000)
            checked += 1
            for rn, rom in roms.items():
                if rom[off:off + len(want)] != want:
                    print(f"{name}:{n}: {' '.join(t)} differs in {rn}"); ok = False
    print(f"randomizer {version}: {len(rules)} drop rules, {checked} expect_bytes lines, {len(roms)} seeds: {'OK' if ok else 'FAILED'}")
    return 0 if ok else 1

if __name__ == "__main__":
    sys.exit(main())
