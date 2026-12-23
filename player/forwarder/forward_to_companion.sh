#!/bin/sh
# FinalFantasyMysticQuestSNESRecomp at the top of the Linux release: forward_to_companion.c is the same for Windows.
#   (no arguments)          opens the Companion
#   --prepare --rom <ROM>   RecompLauncher's setup step: the Companion builds the game, with no window
#   anything else           plays: runs the built game with the same arguments
# Exit codes of its own: 3 the game is not built yet, 4 wrong ROM, 5 a file is missing from the release.
here="$(cd "$(dirname "$(readlink -f "$0")")" && pwd)"
companion="$here/final-fantasy-mystic-quest.Companion"
game="$here/build/FinalFantasyMysticQuestSNESRecomp"

if [ $# -eq 0 ]; then exec "$companion"; fi
if [ "$1" = "--prepare" ]; then
    shift
    if [ ! -x "$companion" ]; then
        echo "This folder is missing final-fantasy-mystic-quest.Companion. Install the game again; your saves stay."
        exit 5
    fi
    "$companion" --recomplauncher-prepare "$@"
    code=$?
    [ $code -eq 2 ] && exit 4
    exit $code
fi
if [ ! -x "$game" ]; then
    echo "The game is not built yet. Set it up first (in RecompLauncher: Set Up; otherwise open final-fantasy-mystic-quest.Companion and press Run setup)."
    exit 3
fi
cd "$here/build" && exec "$game" "$@"
