#!/usr/bin/env python3
"""RetroAchievements checks for FFMQ (src/ffmq_ra.c, the vendored rcheevos).

Without a ROM: compiles scripts/test_ffmq_ra.c, which includes the actual
src/ffmq_ra.c against the framework's real headers with the mod runtime and
the RA client stubbed, and runs the "decision" and "session" cases. It also
checks that every [[feature]] in mods/preloaded/packages/*/*/manifest.toml has
a row in kFfmqRaRules (an unlisted feature blocks, so a missing row would turn
achievements off by surprise).

With --rom PATH (repeatable): builds a small program on rcheevos' own
rc_hash_generate_from_buffer (the call the game's client makes) and prints
each ROM's SNES hash; --expect MD5 makes the first ROM's hash a check.

Nothing reaches the network. Build output goes to --out (default: a temporary
folder, removed afterwards).
"""
from pathlib import Path
import argparse
import re
import shutil
import subprocess
import sys
import tempfile
import tomllib

ROOT = Path(__file__).resolve().parents[1]
RUNNER = ROOT / "snesrecomp/runner/src"
RC = ROOT / "snesrecomp/third_party/rcheevos"


def table_rows():
    text = (ROOT / "src/ffmq_ra.c").read_text()
    body = text.split("kFfmqRaRules[] = {", 1)[1].split("};", 1)[0]
    return set(re.findall(r'\{"([^"]+)",\s*"([^"]+)",\s*([01])', body))


def manifest_features():
    found = set()
    for m in sorted((ROOT / "mods/preloaded/packages").glob("*/*/manifest.toml")):
        data = tomllib.loads(m.read_text(encoding="utf-8"))
        for f in data.get("feature", []):
            found.add((data["id"], f["id"]))
    return found


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--compiler", default="clang")
    p.add_argument("--out", type=Path)
    p.add_argument("--rom", type=Path, action="append", default=[])
    p.add_argument("--expect", help="MD5 the first --rom must hash to")
    args = p.parse_args()
    out = args.out.resolve() if args.out else Path(tempfile.mkdtemp(prefix="ffmq_ra_"))
    out.mkdir(parents=True, exist_ok=True)
    failed = []
    try:
        rows = table_rows()
        listed = {(pkg, feat) for pkg, feat, _ in rows}
        missing = sorted(manifest_features() - listed)
        print(("ok   " if not missing else "FAIL ") + "manifest features all in kFfmqRaRules"
              + (f": missing {missing}" if missing else f" ({len(manifest_features())} features)"))
        if missing:
            failed.append("manifest")
        for pkg, feat, blocks in sorted(rows):
            print(f"     {'BLOCKS ' if blocks == '1' else 'allowed'}  {pkg}/{feat}")

        exe = out / "test_ffmq_ra.exe"
        subprocess.run([args.compiler, "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                        "-I", str(ROOT / "src"), "-I", str(RUNNER), "-I", str(RUNNER / "achievements"),
                        str(ROOT / "scripts/test_ffmq_ra.c"), "-o", str(exe)], check=True)
        for case in ("decision", "session"):
            r = subprocess.run([str(exe), case], capture_output=True, text=True)
            print(("ok   " if r.returncode == 0 else "FAIL ") + case + "  " + (r.stdout + r.stderr).strip())
            if r.returncode != 0:
                failed.append(case)

        if args.rom:
            srcs = [RC / "src/rc_compat.c", RC / "src/rc_util.c", *sorted((RC / "src/rhash").glob("*.c")),
                    *sorted((RC / "src/rcheevos").glob("*.c"))]
            hexe = out / "test_ffmq_ra_hash.exe"
            subprocess.run([args.compiler, "-std=c11", "-O1", "-w", "-DFFMQ_RA_TEST_HASH",
                            "-I", str(RC / "include"), "-I", str(RC / "src"),
                            str(ROOT / "scripts/test_ffmq_ra.c"), *map(str, srcs), "-o", str(hexe)], check=True)
            for i, rom in enumerate(args.rom):
                r = subprocess.run([str(hexe), "hash", str(rom)], capture_output=True, text=True)
                h = r.stdout.strip()
                note = ""
                if i == 0 and args.expect:
                    good = h == args.expect.lower()
                    note = "  == expected" if good else f"  != expected {args.expect}"
                    if not good:
                        failed.append("hash")
                print(f"hash {h or r.stderr.strip()}  {rom.name}{note}")
    finally:
        if not args.out:
            shutil.rmtree(out, ignore_errors=True)
    print("PASSED" if not failed else "FAILED: " + ", ".join(failed))
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
