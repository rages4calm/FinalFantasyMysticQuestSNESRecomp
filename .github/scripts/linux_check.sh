#!/bin/bash
# linux_check.sh VERSION: starts the Linux release's AppImage and .tar.gz (in this folder, with checks.tgz) as a player and
# RecompLauncher do. It cannot play the game: the ROM is the player's own and is never uploaded.
v="$1"; top="$PWD"; R="$top/results"; mkdir -p "$R"; failed=0
ok() { echo "ok    $1"; }; bad() { echo "FAIL  $1"; failed=1; }
want() { if [ "$1" = "$2" ]; then ok "$3"; else bad "$3: got '$1', want '$2'"; fi; }
shot() { import -window root "$R/$1.png" 2>/dev/null || magick import -window root "$R/$1.png"; }
export SDL_AUDIODRIVER=dummy COMPANION_LAUNCHER_SILENT=1 LIBGL_ALWAYS_SOFTWARE=1 DISPLAY=:9 HOME="$top/home"
unset WAYLAND_DISPLAY DOTNET_ROOT APPIMAGE APPDIR XDG_DATA_HOME RETCOMM_TOOLCHAIN_DIR; mkdir -p "$HOME"
C=final-fantasy-mystic-quest.Companion; E=FinalFantasyMysticQuestSNESRecomp
image="$top/FinalFantasyMysticQuest-$v-x86_64.AppImage"; tarball="$top/finalfantasymysticquest-$v-linux-x64.tar.gz"
. /etc/os-release; echo "== $PRETTY_NAME, $(ldd --version 2>&1 | head -1)"
Xvfb :9 -screen 0 1280x800x24 -nolisten tcp >/dev/null 2>&1 & sleep 2
tar xzf checks.tgz
for f in "$image" "$tarball"; do sha256sum -c "$f.sha256" >/dev/null 2>&1; want $? 0 "checksum of $(basename "$f")"; done

launcher() {   # name, program: its window opens and stays
    "$2" > "$R/$1.log" 2>&1 & local pid=$! ids=
    for _ in $(seq 40); do sleep 1; ids="$(xdotool search --onlyvisible --name 'Mystic Quest' 2>/dev/null)"; [ -n "$ids" ] && break; kill -0 $pid 2>/dev/null || break; done
    sleep 5; shot "$1"
    if kill -0 $pid 2>/dev/null && [ -n "$ids" ]; then ok "the launcher opens ($1)"; else bad "the launcher does not open ($1)"; head -30 "$R/$1.log"; fi
    kill $pid 2>/dev/null; wait $pid 2>/dev/null
}

echo "== the AppImage"
chmod +x "$image"; mkdir unpacked; ( cd unpacked && "$image" --appimage-extract >/dev/null ); want $? 0 "it unpacks"
A="$top/unpacked/squashfs-root"; [ -d "$A" ] || A="$top/unpacked/AppDir"
want "$(cd / && "$image" --appimage-extract-and-run --version)" "Final Fantasy Mystic Quest $v" "--appimage-extract-and-run works"
[ -f "$A/recomplauncher.json" ] && ( cd / && "$A/$E" --rom /none.sfc >/dev/null 2>&1; [ $? = 3 ] ) && ok "RecompLauncher's way: unpacked, Play says it is not built yet" || bad "RecompLauncher's way"
want "$("$image" --appimage-updateinformation)" 'gh-releases-zsync|rages4calm|FinalFantasyMysticQuestSNESRecomp|latest|FinalFantasyMysticQuest-*-x86_64.AppImage.zsync' "it says where updates are"
if command -v zsync >/dev/null; then   # one system has it: an older file (here, one with a piece missing) becomes this one
    mkdir update; { head -c 20000000 "$image"; tail -c +21000001 "$image"; } > update/old
    # A server that sends parts of a file, as GitHub's does and Python's does not: zsync asks for nothing else.
    printf 'server.document-root = "%s"\nserver.bind = "127.0.0.1"\nserver.port = 8099\n' "$top" > update/web.conf
    /usr/sbin/lighttpd -D -f update/web.conf > "$R/web.log" 2>&1 & W=$!; sleep 2
    ( cd update && zsync -i old -o new "http://127.0.0.1:8099/$(basename "$image").zsync" > "$R/zsync.log" 2>&1 ); kill $W
    cmp -s update/new "$image" && ok "the .zsync file updates an older AppImage" || { bad "the .zsync file does not work"; tail -5 "$R/zsync.log"; }
fi
launcher appimage "$A/AppRun"
H="$HOME/.local/share/final-fantasy-mystic-quest-recomp"
want "$(cat "$H/VERSION" 2>/dev/null)" "$v" "it put the release in the player's data folder"
mkdir -p "$H/build/saves"; echo mine > "$H/build/saves/save.srm"; echo 0.0.1 > "$H/VERSION"; touch "$H/src/dropped.c"
launcher appimage-update "$A/AppRun"
want "$(cat "$H/VERSION" "$H/build/saves/save.srm" | tr '\n' ' ')" "$v mine " "a newer AppImage updates it and keeps the save"
[ ! -e "$H/src/dropped.c" ] && ok "and drops old source files" || bad "an old source file stayed"

echo "== the folder"
mkdir "My Games"; tar xzf "$tarball" -C "My Games"; G="$top/My Games/finalfantasymysticquest-$v-linux-x64"
want "$(ldd "$G/$C" "$G/libSDL3.so.0" 2>&1 | grep 'not found')" "" "no missing system library"
head -c 524288 /dev/zero > wrong.sfc
"$G/$E" --prepare --rom "$top/wrong.sfc" > "$R/wrong-rom.txt" 2>&1; want $? 4 "a wrong ROM is refused"
launcher folder "$G/$C"

echo "== setup, from a made-up ROM"
FFMQ_TEST_SETUP_PACK="$G" checks/FFMQ.Companion.DesktopTests || failed=1
B="$G/build-check/build"; cp "$B/snesrecomp_rebuild.log" "$R/" 2>/dev/null
if [ -x "$B/$E" ]; then
    want "$(ldd "$B/$E" | grep 'not found')" "" "the game misses no system library"
    ( cd "$B" && timeout 90 "./$E" --no-launcher --rom "$G/build-check/made-up.sfc" --exit-at-frame 600 > "$R/game.log" 2>&1 ) & W=$!
    for _ in $(seq 20); do sleep 0.5; [ -n "$(xdotool search --onlyvisible --name . 2>/dev/null)" ] && break; done
    [ -n "$(xdotool search --onlyvisible --name . 2>/dev/null)" ] && ok "the game opens its window" || bad "no game window"
    shot game; wait $W; want $? 0 "the game runs 600 frames of the made-up ROM"
    grep -i "qol\] monsters\|renderer\|opengl\|error\|rejected" "$R/game.log" | head; [ $failed = 0 ] || tail -15 "$R/game.log" | cut -c1-300
else bad "no game was built"; tail -40 "$R/snesrecomp_rebuild.log"; fi
exit $failed
