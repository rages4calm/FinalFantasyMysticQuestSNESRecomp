"""Sort playtest / sweep interpreter logs into native gaps.

Reads one or more diagnostics/gaps-*.txt files (written by src/ffmq_playtest.c:
every opcode the interpreter ran, keyed by pc/m/x) and classifies each against
the build's src/gen/program_manifest.json:

  expected   inside an lle_only node: code kept interpreted on purpose
             (IRQ chain, RTI dispatcher, ...). Not a gap.
  tierdown   inside a compiled (aot_eligible) node, yet interpreted: the
             native body exists but did not run here. Worth a look.
  uncovered  in no node at all: a real native gap (no compiled code).

Uncovered opcodes are grouped into regions; each region's entries (reached by
a call from interpreted code, or first opcode after native code ran) become
gap records in the same schema tas_explore writes, so the existing
.local/tools/gaps_to_symbols.py can seed them into recomp/symbols.toml.

usage: playtest_gaps.py [--manifest M] [--out DIR] [--include-native] [--seed-from PC,PC] LOG|DIR ...

--seed-from: also seed every uncovered entry whose predecessor is one of these
pcs (e.g. 0097D9, the RTI of the $97BE inline-table dispatcher: its targets are
only ever reached by that RTI, so they never show up as call gaps).
"""
import bisect, glob, json, os, sys
from collections import defaultdict

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
args = sys.argv[1:]
def opt(name, default=None):
    if name in args:
        i = args.index(name); v = args[i + 1]; del args[i:i + 2]; return v
    return default
manifest_path = opt("--manifest", os.path.join(ROOT, "src", "gen", "program_manifest.json"))
out = opt("--out", "playtest-gaps")
seed_from = {int(v, 16) for v in opt("--seed-from", "").split(",") if v}
include_native = "--include-native" in args
if include_native: args.remove("--include-native")
files = []
for a in args:
    files += sorted(glob.glob(os.path.join(a, "**", "gaps-*.txt"), recursive=True)) if os.path.isdir(a) else [a]
if not files:
    sys.exit(__doc__)

# ---- merge logs ------------------------------------------------------------
ops = {}  # (pc, m, x) -> dict
for path in files:
    for line in open(path, encoding="utf-8"):
        if line.startswith("#") or not line.strip(): continue
        pc, m, x, cnt, ff, mp, px, py, entry, site = line.split()
        k = (int(pc, 16), int(m), int(x))
        r = ops.get(k)
        if not r:
            ops[k] = r = {"count": 0, "first": None, "entry": 0, "site": 0, "files": set()}
        r["count"] += int(cnt); r["entry"] |= int(entry); r["files"].add(os.path.basename(os.path.dirname(path)) or path)
        if int(site, 16) and not r["site"]: r["site"] = int(site, 16)
        if r["first"] is None: r["first"] = (os.path.basename(path), int(ff), mp, px, py)

# ---- manifest ranges -------------------------------------------------------
nodes = json.load(open(manifest_path, encoding="utf-8"))["nodes"]
spans = sorted((v["min_pc24"], v["max_pc24"], v["disposition"], k, tuple(v.get("reasons", []))) for k, v in nodes.items())
starts = [s[0] for s in spans]
maxlen = max(s[1] - s[0] for s in spans) if spans else 0
def classify(pc):
    best = None
    i = bisect.bisect_right(starts, pc)
    j = i - 1
    while j >= 0 and spans[j][0] >= pc - maxlen - 1:
        lo, hi, disp, key, reasons = spans[j]
        if lo <= pc <= hi + 3:  # +3: the last instruction's operand bytes
            if best is None or (disp == "lle_only") > (best[2] == "lle_only") or \
               ((disp == "lle_only") == (best[2] == "lle_only") and hi - lo < best[1] - best[0]):
                best = spans[j]
        j -= 1
    if not best: return "uncovered", None
    return ("expected" if best[2] == "lle_only" else "tierdown"), best

cls = defaultdict(list)
for k, r in ops.items():
    c, node = classify(k[0])
    r["node"] = node[3] if node else None
    r["reasons"] = node[4] if node else ()
    cls[c].append(k)

# ---- group uncovered into regions -----------------------------------------
unc = sorted(cls["uncovered"])
regions, cur = [], []
for k in unc:
    if cur and (k[0] >> 16 != cur[-1][0] >> 16 or k[0] - cur[-1][0] > 16):
        regions.append(cur); cur = []
    cur.append(k)
if cur: regions.append(cur)

gaps, region_rows = [], []
for reg in regions:
    hits = sum(ops[k]["count"] for k in reg)
    lo_, hi_ = reg[0][0], reg[-1][0]
    inside = lambda pc: lo_ <= pc <= hi_ + 3
    entries = [k for k in reg if ops[k]["entry"] & 1 or (include_native and ops[k]["entry"] & 2)]
    natives = [k for k in reg if ops[k]["entry"] & 2]
    # how the region is reached: first opcode whose predecessor lies outside it
    ins = []
    for k in reg:
        fr = ops[k]["site"]
        if fr and not inside(fr):
            e = ops[k]["entry"]
            kind = "call" if e & 1 else "jump" if e & 8 else "return" if e & 16 else "native" if e & 2 else "flow"
            ins.append(f"{kind} {fr:06X}->{k[0]:06X} ({classify(fr)[0]})")
            if fr in seed_from and k not in entries:
                entries.append(k); ops[k]["site"] = fr
    first = min((ops[k]["first"] for k in reg), key=lambda f: (f[0], f[1]))
    region_rows.append((reg[0][0], reg[-1][0], len(reg), hits, entries, natives, first, ins))
    for k in entries:
        r = ops[k]
        gaps.append({"target_pc24": "%06X" % k[0], "site_pc24": "%06X" % r["site"], "entry_mx": f"M{k[1]}X{k[2]}",
                     "hits": r["count"], "site_kinds": ["call_gap"], "emulation": 0,
                     "first_frame": r["first"][1], "first_map": r["first"][2], "source": "playtest"})

os.makedirs(out, exist_ok=True)
json.dump({"rom": "ffmq-usa-1.0", "gaps": gaps}, open(os.path.join(out, "gaps.json"), "w"), indent=1)

def hx(v): return "%06X" % v
with open(os.path.join(out, "REPORT.md"), "w", encoding="utf-8") as f:
    tot = {c: sum(ops[k]["count"] for k in v) for c, v in cls.items()}
    f.write(f"# Interpreter residue\n\n{len(files)} log(s), {len(ops)} distinct pc/m/x interpreted.\n\n")
    f.write("| Class | Opcodes | Executions |\n|---|---|---|\n")
    for c in ("uncovered", "tierdown", "expected"):
        f.write(f"| {c} | {len(cls[c])} | {tot.get(c, 0):,} |\n")
    f.write(f"\n## Uncovered regions (real native gaps): {len(regions)}\n\n"
            "Entries marked *call* were reached by JSR/JSL from interpreted code and are seeded into gaps.json; "
            "*native* entries were the first opcode after compiled code ran (pass --include-native to seed them too).\n\n")
    f.write("| Region | Opcodes | Executions | Call entries | Native entries | Reached from | First seen (log, frame, map, x, y) |\n|---|---|---|---|---|---|---|\n")
    for lo, hi, n, hits, entries, natives, first, ins in sorted(region_rows, key=lambda r: -r[3]):
        f.write(f"| {hx(lo)}-{hx(hi)} | {n} | {hits:,} | {' '.join(hx(k[0]) + f'(M{k[1]}X{k[2]})' for k in entries[:6]) or '-'} "
                f"| {' '.join(hx(k[0]) for k in natives[:6]) or '-'} | {'; '.join(ins[:4]) or '-'} | {first[0]} f{first[1]} map {first[2]} ({first[3]},{first[4]}) |\n")
    td = defaultdict(lambda: [0, 0])
    for k in cls["tierdown"]:
        td[ops[k]["node"]][0] += 1; td[ops[k]["node"]][1] += ops[k]["count"]
    f.write(f"\n## Compiled code that ran interpreted (tier-down): {len(td)} nodes\n\n| Node | Opcodes | Executions |\n|---|---|---|\n")
    for node, (n, hits) in sorted(td.items(), key=lambda t: -t[1][1])[:60]:
        f.write(f"| {node} | {n} | {hits:,} |\n")
    ex = defaultdict(lambda: [0, 0, ()])
    for k in cls["expected"]:
        e = ex[ops[k]["node"]]; e[0] += 1; e[1] += ops[k]["count"]; e[2] = ops[k]["reasons"]
    f.write(f"\n## Expected interpreter code (lle_only nodes): {len(ex)}\n\n| Node | Opcodes | Executions | Why LLE |\n|---|---|---|---|\n")
    for node, (n, hits, reasons) in sorted(ex.items(), key=lambda t: -t[1][1])[:60]:
        f.write(f"| {node} | {n} | {hits:,} | {', '.join(reasons)[:120]} |\n")
print(f"{len(ops)} opcodes: {len(cls['uncovered'])} uncovered in {len(regions)} regions, "
      f"{len(cls['tierdown'])} tier-down, {len(cls['expected'])} expected; {len(gaps)} gap entries -> {out}/gaps.json")
