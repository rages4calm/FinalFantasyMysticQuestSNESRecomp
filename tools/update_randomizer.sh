#!/bin/sh
# Moves third_party/FFMQRando to another upstream commit of the FFMQ Randomizer.
#
#   tools/update_randomizer.sh <commit>
#
# Takes FFMQRLib/ (without upstream's csproj), the website's presets, LICENSE and
# LICENSE-THIRD-PARTY from https://github.com/wildham0/FFMQRando at <commit>,
# replaces the vendored copy and rewrites PIN.txt's commit and version. It
# changes nothing else: afterwards follow docs/RANDOMIZER.md, "Updating the
# randomizer" (FFMQRandoLib.csproj package versions, the overlay checked with
# tools/rando_check.py on seeds of every preset, "randomizer X.Y.Z" in
# recomp/randomizer/overlay.txt, the launcher tests with FFMQ_TEST_ROMS, and the
# byte-for-byte check against the website).
set -eu
[ $# -eq 1 ] || { echo "usage: $0 <commit>" >&2; exit 2; }
ROOT=$(cd "$(dirname "$0")/.." && pwd)
DEST="$ROOT/third_party/FFMQRando"
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
git clone --quiet --filter=blob:none --no-checkout https://github.com/wildham0/FFMQRando "$WORK/up"
git -C "$WORK/up" checkout --quiet "$1"
FULL=$(git -C "$WORK/up" rev-parse HEAD)
DATE=$(git -C "$WORK/up" log -1 --format=%cs)
VERSION=$(sed -n 's/.*Version *= *"\([0-9][0-9.]*\)".*/\1/p' "$WORK/up/FFMQRLib/Randomize.cs" | head -1)
BUILD=$(sed -n 's/.*Build *= *"\([0-9]*\)".*/\1/p' "$WORK/up/FFMQRLib/Randomize.cs" | head -1)
[ -n "$VERSION" ] || { echo "could not read the version from FFMQRLib/Randomize.cs" >&2; exit 1; }
rm -rf "$DEST/FFMQRLib" "$DEST/presets"
cp -R "$WORK/up/FFMQRLib" "$DEST/FFMQRLib"
rm -f "$DEST/FFMQRLib/FFMQLib.csproj"
rm -rf "$DEST/FFMQRLib/bin" "$DEST/FFMQRLib/obj"
mkdir -p "$DEST/presets"
cp "$WORK/up/FFMQWebAsm/wwwroot/presets/"*.yaml "$DEST/presets/"
cp "$WORK/up/LICENSE" "$DEST/LICENSE"
[ -f "$WORK/up/LICENSE-THIRD-PARTY" ] && cp "$WORK/up/LICENSE-THIRD-PARTY" "$DEST/LICENSE-THIRD-PARTY"
sed -i.bak -e "s/^Commit: .*/Commit:     $FULL  (branch master, $DATE)/" \
           -e "s/^Version: .*/Version:    $VERSION build ${BUILD:-?} (FFMQRLib\/Randomize.cs Metadata) - check it is the version www.ffmqrando.net serves/" \
    "$DEST/PIN.txt" && rm -f "$DEST/PIN.txt.bak"
echo "third_party/FFMQRando is now $FULL (randomizer $VERSION build ${BUILD:-?})."
echo "Next: docs/RANDOMIZER.md, \"Updating the randomizer\"."
