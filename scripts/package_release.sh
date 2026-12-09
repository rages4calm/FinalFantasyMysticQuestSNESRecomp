#!/usr/bin/env bash
# Package a Final Fantasy Mystic Quest release: a SETUP PACK.
#
# The zip does not contain the game. It contains a setup program (the host
# built with -DSNESRECOMP_SETUP_HOST=ON, i.e. without recompiled code), the
# recompiler and this source tree. On first run the player picks their own
# ROM and the launcher recompiles and rebuilds locally. No ROM, no src/gen,
# no recomp/funcs.h ever leaves this tree in a zip -- the framework's packager
# enforces that mechanically.
#
# Usage:
#   scripts/package_release.sh [<build-dir>] [<platform-tag>] [--embed-toolchain]
#
# Both positionals are optional; BUILD_DIR and PLATFORM still work as env vars.
# Defaults: build, and the host's own <os>-<arch>. --embed-toolchain copies
# the cmake-clang-v1 pack named by RETCOMM_TOOLCHAIN_DIR into the zip so the
# player downloads nothing.
#
# Writes: dist/finalfantasymysticquest-<VERSION>-<platform-tag>.zip
set -euo pipefail

# A silent exit is the worst outcome a packaging step can have: the first
# Windows CI run died here with exit 1 and not one line of output. Name the
# command and line instead of leaving the reader to bisect a shell script.
trap 'echo "::error::$(basename "${BASH_SOURCE[0]}") failed at line ${LINENO}: ${BASH_COMMAND}" >&2' ERR


SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
cd "$ROOT"

EXTRA=()
POS=()
for a in "$@"; do
  case "$a" in
    --embed-toolchain|--no-embed-toolchain) EXTRA+=("$a") ;;
    *) POS+=("$a") ;;
  esac
done
BUILD_DIR="${POS[0]:-${BUILD_DIR:-build}}"
PLATFORM="${POS[1]:-${PLATFORM:-$(uname -s | tr '[:upper:]' '[:lower:]')-$(uname -m)}}"

IMPL="snesrecomp/tools/ci/stage_setup_host.sh"
if [ ! -f "$IMPL" ]; then
  echo "package_release.sh: $IMPL missing — the snesrecomp pin predates setup packs." >&2
  echo "  Update the submodule: git submodule update --init --recursive" >&2
  exit 1
fi

# The ROM hint and digests come from rom_identity.txt -- the same file the
# build compiles in and tools/regen.sh verifies against -- so a revision bump
# is one edit. stage_setup_host.sh already needs python3, so this does too.
IDENTITY_TOOL="snesrecomp/tools/rom_identity.py"
ROM_FILE="$(python3 "$IDENTITY_TOOL" rom_identity.txt --get rom_file)"
ROM_SHA256="$(python3 "$IDENTITY_TOOL" rom_identity.txt --get expected_sha256)"
ROM_CRC32="$(python3 "$IDENTITY_TOOL" rom_identity.txt --get expected_crc32)"

# mods/ is the catalog the build stages beside the executable, and the package
# a netplay host transfers to a guest. Add --runtime-dir <name> for any other
# directory the game loads exe-relative (translations, ...).
# The music importer and the RetroAchievements sign-in ship at the top of the
# zip, where players look first; they act on the game the setup builds in
# build/ (and refuse until it exists). player/RELEASE_README.txt names them in
# the zip's README.txt.
#
# Windows packs also carry the Companion launcher (launcher/, built first with
# launcher/build.ps1): the front door players use. It builds the game on the
# first Play, rebuilds it after an update, and its Update button installs a
# newer release in place (launcher/UpdateService.cs). Copied into the build
# folder because --runtime-file paths are exe-relative.
LAUNCHER_ARGS=()
case "$PLATFORM" in
  windows*)
    LBIN="launcher/bin/Release/net8.0-windows"
    if [ ! -f "$LBIN/final-fantasy-mystic-quest.Companion.exe" ]; then
      echo "package_release.sh: build the launcher first: powershell -File launcher/build.ps1" >&2
      exit 1
    fi
    # The launcher reports its own stamped version (UpdateService.CurrentVersion)
    # and offers any newer release. Releases 0.3.3-0.3.6 shipped the launcher
    # built at 0.3.2, so every update said "Updated to 0.3.2" and was offered
    # again. Refuse a launcher stamped with another version than VERSION.
    WANT_VER="$(tr -d '[:space:]' < VERSION)"
    if ! grep -q "\"final-fantasy-mystic-quest.Companion/$WANT_VER\"" "$LBIN/final-fantasy-mystic-quest.Companion.deps.json"; then
      echo "package_release.sh: the launcher in $LBIN is not built at $WANT_VER; run powershell -File launcher/build.ps1" >&2
      exit 1
    fi
    # It is also RecompLauncher's program (--prepare builds, other arguments
    # play; see the source). Companions up to 0.3.7 refuse an update package without
    # FinalFantasyMysticQuestSNESRecomp.exe at its top, and the setup program
    # now lives in setup\. The top keeps that name for a 90 KB forwarder that
    # only opens the Companion; the Companion deletes it when it starts.
    FWD_DIR="$BUILD_DIR/forwarder"
    mkdir -p "$FWD_DIR"
    "${CC:-clang}" -O2 -municode -mwindows player/forwarder/forward_to_companion.c \
      -o "$FWD_DIR/FinalFantasyMysticQuestSNESRecomp.exe" -luser32 -lshell32
    LAUNCHER_ARGS+=(--extra-file "$FWD_DIR/FinalFantasyMysticQuestSNESRecomp.exe=FinalFantasyMysticQuestSNESRecomp.exe")
    for f in "$LBIN"/*; do
      [ -f "$f" ] || continue
      b="$(basename "$f")"
      case "$b" in *.pdb) continue ;; esac
      cp "$f" "$BUILD_DIR/$b"
      LAUNCHER_ARGS+=(--runtime-file "$b")
    done
    ;;
esac

# The setup program goes in setup\ so the Companion is the only program at the
# top of the zip. Players kept meeting two launchers: the Companion, and the
# setup program's own recomp-ui window, which the Companion used to open for
# every rebuild. Now the Companion builds through the setup program with no
# window (--companion-build) and only ever starts the built game.
exec bash "$IMPL" \
  --runtime-dir mods \
  "${LAUNCHER_ARGS[@]+"${LAUNCHER_ARGS[@]}"}" \
  --runtime-file "Import Music Pack.cmd" \
  --runtime-file import_music.ps1 \
  --runtime-file "RetroAchievements Sign-In.cmd" \
  --runtime-file retroachievements_signin.ps1 \
  --readme-extra player/RELEASE_README.txt \
  --build-dir "$BUILD_DIR" \
  --artifact "$PLATFORM" \
  --exe-name FinalFantasyMysticQuestSNESRecomp \
  --exe-subdir setup \
  --zip-prefix finalfantasymysticquest \
  --display-name "Final Fantasy Mystic Quest" \
  --rom-hint "$ROM_FILE" \
  --rom-sha256 "$ROM_SHA256" \
  --rom-crc32 "$ROM_CRC32" \
  "${EXTRA[@]+"${EXTRA[@]}"}"
