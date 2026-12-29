#!/usr/bin/env python3
"""package_release.py windows-x64|linux-x64 [--test]

Packages a Final Fantasy Mystic Quest release: a SETUP PACK. It holds the Companion Launcher, the recompiler and this
source tree, never the game: on first use the player picks their own ROM and the Companion builds the game from it
(launcher/SetupBuild.cs). No ROM, no src/gen, no recomp/funcs.h ever leaves this tree; the checks below refuse them.
No recomp-ui either: the Companion is the only launcher.

  dist/finalfantasymysticquest-<VERSION>-windows-x64.zip
  dist/finalfantasymysticquest-<VERSION>-linux-x64.zip       what the Companion's own updater downloads on Linux
  dist/finalfantasymysticquest-<VERSION>-linux-x64.tar.gz    the same folder, for players and RecompLauncher
  dist/FinalFantasyMysticQuest-<VERSION>-x86_64.AppImage     the same folder in one file (packaging/linux/AppRun)
  dist/FinalFantasyMysticQuest-<VERSION>-x86_64.AppImage.zsync  what AppImage update tools read (appimage_update.py)

The names are looked for elsewhere: the zips by the Companion's updater and RecompLauncher's catalog, the .zsync by every
AppImage already out there (UPDATE_INFORMATION). Don't change them.

--test packages a tree with uncommitted changes (SOURCE_REVISIONS then says so); never publish one.

Needs: git, the .NET SDK, COMPANION_LAUNCHER_FEED (or CompanionLauncher beside the FFMQ folder), clang on PATH for
Windows (or CC), and for Linux Rust's x86_64-unknown-linux-musl target and the Linux tools pack (stage_sdl).
The AppImage needs Pillow, numpy, gensquashfs of squashfs-tools-ng (GENSQUASHFS) and the runtime-x86_64 of AppImage/type2-runtime
20251108 (APPIMAGE_RUNTIME); both are looked for in ~/tools/bof-linux. All packages are made on
Windows: file permissions are written into the archives, not read from the disk.
"""
import hashlib
import io
import os
import pathlib
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
import zipfile

import appimage_update

ROOT = pathlib.Path(__file__).resolve().parent.parent
LAUNCHER = "final-fantasy-mystic-quest.Companion"
GAME = "FinalFantasyMysticQuestSNESRecomp"
RUST = "+1.97.1"
KIT = pathlib.Path.home() / "tools/bof-linux"
UPDATE_INFORMATION = "gh-releases-zsync|rages4calm|FinalFantasyMysticQuestSNESRecomp|latest|FinalFantasyMysticQuest-*-x86_64.AppImage.zsync"
APPIMAGE_RUNTIME_SHA256 = "2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d"
PRIVATE = re.compile(r"\.(sfc|smc|fig|srm|sav|state|pcm|msu|token)$|(^|/)(config\.ini|keybinds\.ini|rom\.cfg|state\.toml|snesrecomp_rebuild\.log)$|^(build|saves|seeds|recompdata)/|"
                     r"^src/gen/|^recomp/funcs\.h$|recomp[-_]ui", re.I)
# The framework's own documents name recomp-ui; its code is what must not ship.
PRIVATE_OK = re.compile(r"^snesrecomp/(docs|tests|third_party|tools|_triage)/|^recomp/randomizer/|/licenses/")


def run(*args, cwd=ROOT, **kw):
    return subprocess.run([str(a) for a in args], cwd=cwd, check=True, **kw)


def git(*args):
    return run("git", *args, stdout=subprocess.PIPE).stdout.decode()


def source_files():
    """(path, stored with LF) of every tracked file, submodules included."""
    out = []
    for line in git("-c", "core.quotepath=off", "ls-files", "--recurse-submodules", "--eol").splitlines():
        info, path = line.split("\t", 1)
        if "/.github/" in "/" + path or not (ROOT / path).is_file():
            continue
        out.append((path, info.split()[0] == "i/lf"))
    # New files that are not committed yet (--test only gets this far with any).
    for path in git("ls-files", "--others", "--exclude-standard").splitlines():
        if not path.startswith("recomp-ui/"):
            out.append((path, b"\r\n" not in (ROOT / path).read_bytes()))
    return out


def stage_source(stage, linux):
    for path, lf in source_files():
        target = stage / path
        target.parent.mkdir(parents=True, exist_ok=True)
        data = (ROOT / path).read_bytes()
        target.write_bytes(data.replace(b"\r\n", b"\n") if linux and (lf or data[:2] == b"#!") else data)


def stage_analyzer(stage, linux):
    """The analyzer needs Rust, which players do not have: it ships built, stamped with the sources it came from."""
    crate = ROOT / "snesrecomp/recompiler-rs"
    name = "snesrecomp-analyze" + ("" if linux else ".exe")
    env = dict(os.environ)
    if linux:
        out = ROOT / "dist/.analyzer-linux"
        env.update(CARGO_TARGET_X86_64_UNKNOWN_LINUX_MUSL_LINKER="rust-lld", CARGO_TARGET_DIR=str(out))
        run("cargo", RUST, "build", "--locked", "--release", "--target", "x86_64-unknown-linux-musl", "--bin", "snesrecomp-analyze", "-j", "4", cwd=crate, env=env)
        built = out / "x86_64-unknown-linux-musl/release" / name
    else:
        run(sys.executable, "snesrecomp/tools/build_native_analyzer.py", env=env)
        built = crate / "target/release" / name
    target = stage / "snesrecomp/recompiler-rs/target/release" / name
    target.parent.mkdir(parents=True)
    shutil.copyfile(built, target)
    sys.path.insert(0, str(ROOT / "snesrecomp/tools"))
    from native_analyzer_identity import source_digest, write_stamp
    write_stamp(target, source_digest(stage / "snesrecomp/recompiler-rs"))


def stage_sdl(stage):
    """The Linux launcher sees controllers through SDL3. The tools pack has it as a static library only."""
    tools = pathlib.Path(os.environ.get("FFMQ_LINUX_TOOLS") or ROOT.parent / ".local/linux-tools").resolve()
    archive = tools / "deps/lib/libSDL3.a"
    if not archive.is_file():
        sys.exit(f"no Linux tools in {tools}: unpack deps/, lib/ and sysroot/ of cmake-clang-v1-linux-x64.zip there (or set FFMQ_LINUX_TOOLS)")
    sysroot = tools / "sysroot"
    run(os.environ.get("CC", "clang"), "--target=x86_64-unknown-linux-gnu", f"--sysroot={sysroot}", "-resource-dir", next((tools / "lib/clang").iterdir()),
        "-shared", "-fuse-ld=lld", "--rtlib=compiler-rt", "--unwindlib=libgcc", f"-L{next((sysroot / 'usr/lib/gcc/x86_64-linux-gnu').iterdir())}",
        # Built for programs, not for a shared library: its own references must stay its own.
        "-Wl,-Bsymbolic", "-Wl,-soname,libSDL3.so.0", "-Wl,--whole-archive", archive, "-Wl,--no-whole-archive", "-lm", "-ldl", "-lpthread", "-Wl,-z,defs", "-Wl,-s",
        "-o", stage / "libSDL3.so.0")
    shutil.copyfile(tools / "deps/share/licenses/SDL3/LICENSE.txt", stage / "libSDL3-LICENSE.txt")


def stage_launcher(stage, version, linux):
    env = dict(os.environ, MSBUILDDISABLENODEREUSE="1", DOTNET_CLI_USE_MSBUILD_SERVER="0", AVALONIA_TELEMETRY_OPTOUT="1")
    env.setdefault("COMPANION_LAUNCHER_FEED", str(ROOT.parent.parent / "CompanionLauncher" / "packages"))
    project = ROOT / ("launcher/desktop/Game.Companion.Desktop.csproj" if linux else "launcher/Game.Companion.csproj")
    # One file with .NET inside: players install nothing.
    run("dotnet", "publish", project, "-c", "Release", "-r", "linux-x64" if linux else "win-x64", "--self-contained", "-o", stage, "--nologo", "-v", "quiet",
        "-p:DebugType=none", "-p:PublishSingleFile=true", "-p:IncludeNativeLibrariesForSelfExtract=true",
        # Its own lock files (one per project, in obj/): a one-file publish needs more packages than launcher/build.ps1's locked ones.
        f"-p:NuGetLockFilePath=obj/publish-{'linux' if linux else 'win'}.lock.json", env=env)
    launcher = stage / (LAUNCHER + ("" if linux else ".exe"))
    # Releases 0.3.3-0.3.6 shipped a launcher built at 0.3.2, which offered every update again.
    if version.encode("utf-16-le") not in launcher.read_bytes() and version.encode() not in launcher.read_bytes():
        sys.exit(f"the launcher is not stamped {version}")
    if linux:
        # A Windows checkout may hold it with CRLF, and Linux cannot start a script like that.
        (stage / GAME).write_bytes((ROOT / "player/forwarder/forward_to_companion.sh").read_bytes().replace(b"\r\n", b"\n"))
        stage_sdl(stage)
        return
    # Companions up to 0.5.4 refuse an update package without these two names at its top. The new one removes them.
    (stage / (LAUNCHER + ".dll")).write_bytes(b"")
    run(os.environ.get("CC", "clang"), "-O2", "-municode", "-mwindows", "player/forwarder/forward_to_companion.c", "-o", stage / (GAME + ".exe"), "-luser32", "-lshell32")
    for name in ("Import Music Pack.cmd", "import_music.ps1", "RetroAchievements Sign-In.cmd"):
        shutil.copyfile(ROOT / "player" / name, stage / name)
    # The build fills in the version the sign-in names itself with (CMakeLists.txt does the same for build\).
    script = (ROOT / "player/retroachievements_signin.ps1").read_bytes()
    (stage / "retroachievements_signin.ps1").write_bytes(script.replace(b"@FFMQ_RA_VERSION@", version.encode()))


def stage_profile(stage, linux):
    """The compiler profile (CMakeLists.txt, "Profile-guided optimization"), if one was made: names and counts, no game
    data. It fits one generated game, so it must come from the src/gen that is here now."""
    for profile in sorted((ROOT / "pgo").glob(("linux" if linux else "windows") + "-*.profdata")):
        if profile.with_suffix(".gen").read_text().strip() != generated_digest():
            sys.exit(f"{profile.name} was made for other generated code: train again (HANDOFF.md, 2026-12-27) or delete it")
        (stage / "pgo").mkdir(exist_ok=True)
        shutil.copyfile(profile, stage / "pgo" / profile.name)
        print("with the compiler profile", profile.name)


def generated_digest():
    """One checksum over the generated C, without module_v2.c: that one holds a stamp of its own run."""
    total = hashlib.sha256()
    for path in sorted((ROOT / "src/gen").glob("*.c")):
        if path.name != "module_v2.c":
            total.update(path.name.encode() + hashlib.sha256(path.read_bytes()).digest())
    return total.hexdigest()


def revisions(dirty):
    lines = ["game=" + git("rev-parse", "HEAD").strip() + ("-uncommitted-" + time.strftime("%Y%m%d%H%M%S") if dirty else "")]
    for line in git("submodule", "status", "--recursive").splitlines():
        sha, path = line[1:].split()[:2]
        lines.append(f"{path}={sha}")
    return "\n".join(lines) + "\n"


def check(stage, linux):
    names = [p.relative_to(stage).as_posix() for p in stage.rglob("*") if p.is_file()]
    bad = [n for n in names if PRIVATE.search(n) and not PRIVATE_OK.search(n)]
    if bad:
        sys.exit("refusing to package:\n  " + "\n  ".join(bad[:40]))
    crlf = [n for n in names if linux and (stage / n).open("rb").readline(200).startswith(b"#!") and b"\r\n" in (stage / n).read_bytes()]
    if crlf:
        sys.exit("scripts with Windows line endings, which Linux cannot start:\n  " + "\n  ".join(crlf))
    for need in ("snesrecomp/snesrecomp_cli.py", "recomp/bank00.cfg", "CMakeLists.txt", "VERSION", "SOURCE_REVISIONS", "recomplauncher.json", "mods/preloaded"):
        if not (stage / need).exists():
            sys.exit("the package lacks " + need)
    return sorted(names)


def is_program(path):
    head = path.open("rb").read(4)
    return head == b"\x7fELF" or head[:2] == b"#!"


def appimage(stage, names, version, stamp):
    """The release folder itself at the image's root, so RecompLauncher finds everything where recomplauncher.json says."""
    from PIL import Image
    runtime = pathlib.Path(os.environ.get("APPIMAGE_RUNTIME") or KIT / "runtime-x86_64").read_bytes()
    if hashlib.sha256(runtime).hexdigest() != APPIMAGE_RUNTIME_SHA256:
        sys.exit("the AppImage runtime is not the pinned release")
    tool = os.environ.get("GENSQUASHFS") or KIT / "squashfs-tools-ng-1.3.2-mingw64/bin/gensquashfs.exe"
    out = stage.parent / f"FinalFantasyMysticQuest-{version}-x86_64.AppImage"
    with tempfile.TemporaryDirectory() as folder:
        folder = pathlib.Path(folder)
        icon = folder / "icon.png"
        Image.open(ROOT / "assets/icons/ffmq-launcher.png").resize((256, 256), Image.LANCZOS).save(icon)
        for name in ("AppRun", "final-fantasy-mystic-quest.desktop"):
            (folder / name).write_bytes((ROOT / "packaging/linux" / name).read_bytes().replace(b"\r\n", b"\n"))
        entries = [("AppRun", folder / "AppRun", 0o755), ("final-fantasy-mystic-quest.desktop", folder / "final-fantasy-mystic-quest.desktop", 0o644),
                   ("final-fantasy-mystic-quest.png", icon, 0o644), (".DirIcon", icon, 0o644)]
        entries += [(n, stage / n, 0o755 if is_program(stage / n) else 0o644) for n in names]
        folders = sorted({"/".join(n.split("/")[:i]) for n, _, _ in entries for i in range(1, n.count("/") + 1)})
        listing = folder / "files.txt"
        listing.write_text("".join(f'dir "/{d}" 0755 0 0\n' for d in folders) + "".join(f'file "/{n}" {mode:04o} 0 0 {p.resolve().as_posix()}\n' for n, p, mode in entries),
                           encoding="utf-8", newline="\n")
        run(tool, "-q", "-j", "2", "-c", "zstd", "-X", "level=19", "-F", listing, folder / "image.squashfs")
        data = appimage_update.embed(runtime, UPDATE_INFORMATION) + (folder / "image.squashfs").read_bytes()
    out.write_bytes(data)
    out.with_name(out.name + ".zsync").write_bytes(appimage_update.zsync(data, out.name, stamp))
    return out


def archive(stage, names, stamp, linux):
    top = stage.name
    when = time.localtime(stamp)[:6]
    out = [stage.parent / (top + ".zip")]
    with zipfile.ZipFile(out[0], "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name in names:
            info = zipfile.ZipInfo(f"{top}/{name}", when)
            info.compress_type = zipfile.ZIP_DEFLATED
            if linux:
                info.create_system = 3      # Unix: the permissions below count
                info.external_attr = (0o100755 if is_program(stage / name) else 0o100644) << 16
            z.writestr(info, (stage / name).read_bytes(), compresslevel=9)
    if linux:
        out.append(stage.parent / (top + ".tar.gz"))
        with tarfile.open(out[1], "w:gz", compresslevel=9) as t:
            for name in names:
                data = (stage / name).read_bytes()
                info = tarfile.TarInfo(f"{top}/{name}")
                info.size, info.mtime, info.mode = len(data), int(stamp), 0o755 if is_program(stage / name) else 0o644
                t.addfile(info, io.BytesIO(data))
        out.append(appimage(stage, names, (stage / "VERSION").read_text().strip(), stamp))
    for path in out:
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        path.with_name(path.name + ".sha256").write_text(f"{digest}  {path.name}\n", newline="\n")
        print(f"{path.relative_to(ROOT)}  {path.stat().st_size / 1e6:.1f} MB  {digest}")


def main():
    args = [a for a in sys.argv[1:] if a != "--test"]
    if args not in (["windows-x64"], ["linux-x64"]):
        sys.exit(__doc__)
    linux = args[0] == "linux-x64"
    dirty = bool(git("status", "--porcelain").strip())
    if dirty and "--test" not in sys.argv:
        sys.exit("the tree has uncommitted changes: commit them, or use --test for a package that is never published")
    version = (ROOT / "VERSION").read_text().strip()
    stage = ROOT / "dist" / f"finalfantasymysticquest-{version}-{args[0]}"
    if stage.exists():
        shutil.rmtree(stage)
    stage.mkdir(parents=True)
    stage_source(stage, linux)
    stage_analyzer(stage, linux)
    stage_launcher(stage, version, linux)
    stage_profile(stage, linux)
    (stage / "SOURCE_REVISIONS").write_text(revisions(dirty), newline="\n")
    readme = (ROOT / "player" / ("RELEASE_README_LINUX.txt" if linux else "RELEASE_README.txt")).read_text(encoding="utf-8").replace("@VERSION@", version)
    (stage / "README.txt").write_text(readme, encoding="utf-8", newline="\n" if linux else "\r\n")
    names = check(stage, linux)
    # Two days before the commit, so a player's clock or time zone never puts the source in the future
    # (ninja would configure forever).
    archive(stage, names, int(git("log", "-1", "--format=%ct")) - 48 * 3600, linux)


if __name__ == "__main__":
    main()
