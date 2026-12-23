#!/bin/bash
# Checks the unpacked Linux download the way a player and RecompLauncher use it. Run beside the .tar.gz and checks.tgz.
top="$PWD"; R="$top/results"; mkdir -p "$R"; failed=0
ok() { echo "ok    $1"; }; bad() { echo "FAIL  $1"; failed=1; }
want() { [ "$1" = "$2" ] && ok "$3" || bad "$3: got $1, want $2"; }
export SDL_AUDIODRIVER=dummy COMPANION_LAUNCHER_SILENT=1 DISPLAY=:9
unset WAYLAND_DISPLAY DOTNET_ROOT
tar xzf finalfantasymysticquest-*-linux-x64.tar.gz; tar xzf checks.tgz
G=$(echo "$top"/finalfantasymysticquest-*-linux-x64); C=final-fantasy-mystic-quest.Companion; E=FinalFantasyMysticQuestSNESRecomp
Xvfb :9 -screen 0 1280x800x24 -nolisten tcp >/dev/null 2>&1 & sleep 2

echo "== the files"
for f in "$C" "$E" snesrecomp/recompiler-rs/target/release/snesrecomp-analyze; do [ -x "$G/$f" ] && ok "$f can run" || bad "$f is not executable"; done
missing=$(ldd "$G/$C" "$G/libSDL3.so.0" 2>&1 | grep "not found"); want "$missing" "" "no missing system library"

echo "== RecompLauncher's two programs"
"$G/$E" --rom /none.sfc >/dev/null 2>&1; want $? 3 "Play before setup says it is not built"
head -c 524288 /dev/zero > wrong.sfc
"$G/$E" --prepare --rom "$top/wrong.sfc" > "$R/wrong-rom.txt" 2>&1; want $? 4 "a wrong ROM is refused"; cat "$R/wrong-rom.txt"
"$G/$C" --check > "$R/check.txt" 2>&1; echo "--check exit $?"; cat "$R/check.txt"

echo "== the launcher window"
"$G/$C" > "$R/launcher.log" 2>&1 & L=$!
sleep 12; import -window root "$R/launcher-1.png"; xdotool search --name . getwindowname 2>/dev/null | sort -u
kill -0 $L 2>/dev/null && ok "the launcher stays open" || bad "the launcher closed"
n=2; for y in 165 249 333 459; do xdotool mousemove 90 $y click 1; sleep 2; import -window root "$R/launcher-$n.png"; n=$((n+1)); done
kill $L 2>/dev/null; wait $L 2>/dev/null; cat "$R/launcher.log"
[ "$(identify -format %k "$R/launcher-1.png")" -gt 200 ] && ok "it drew something" || bad "the window is empty"

echo "== the launcher's own window checks"
mkdir -p "$R/windows"; FFMQ_TEST_SCREENSHOTS="$R/windows" checks/FFMQ.Companion.DesktopTests || failed=1

echo "== setup, from a made-up ROM"
FFMQ_TEST_SETUP_PACK="$G" checks/FFMQ.Companion.DesktopTests || failed=1
B="$G/build-check/build"; cp "$B/snesrecomp_rebuild.log" "$R/" 2>/dev/null || cp "$G"/build-check/build/*.log "$R/"
grep -E "RetroAchievements network|SDL|sysroot|==== " "$R/snesrecomp_rebuild.log" | head -30
if [ -x "$B/$E" ]; then
    ldd "$B/$E"; want "$(ldd "$B/$E" | grep "not found")" "" "the game misses no system library"
    ( cd "$B" && timeout 60 "./$E" --no-launcher --rom "$G/build-check/made-up.sfc" --exit-at-frame 300 > "$R/game.log" 2>&1 ) & W=$!
    sleep 3; import -window root "$R/game.png"; wait $W; want $? 0 "the game starts, opens its window and runs 300 frames"
    tail -30 "$R/game.log" | cut -c1-300
else bad "no game was built"; tail -40 "$R/snesrecomp_rebuild.log"; fi
exit $failed
