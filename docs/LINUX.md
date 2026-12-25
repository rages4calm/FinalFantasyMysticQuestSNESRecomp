# Linux and Steam Deck

The same game and the same launcher as on Windows. You need your own **Final Fantasy: Mystic Quest (USA) (Rev 1)** ROM;
nothing of the game is included.

**It is new, and nobody has told us yet how it plays on a real Linux PC or a Steam Deck.** Our tests start the launcher
and run setup with a made-up ROM on several distributions. Please
[say what you find](https://github.com/rages4calm/FinalFantasyMysticQuestSNESRecomp/issues), good or bad.

Pick one:

- **`FinalFantasyMysticQuest-x.y.z-x86_64.AppImage`**: mark it executable (file manager, *Properties*, or `chmod +x`)
  and open it. The game, its settings and your saves live in `~/.local/share/final-fantasy-mystic-quest-recomp`; a newer
  AppImage updates that folder and keeps your files. If it says FUSE is missing, start it with
  `--appimage-extract-and-run`. AppImageUpdate and similar tools can update it (from the release after 0.7.0 on).
- **`finalfantasymysticquest-x.y.z-linux-x64.tar.gz`**: unpack it anywhere you own and open
  `final-fantasy-mystic-quest.Companion`. Everything stays in that folder. (The `.zip` is the same, for the launcher's updater.)

Then choose your ROM and press **Run setup**. It downloads free build tools once (about 800 MB) and builds the game on
your PC in a few minutes. Nothing has to be installed first.

Needs a 64-bit Intel or AMD PC, glibc 2.35 or newer (Ubuntu 22.04, Debian 12, SteamOS 3.5), OpenGL 3.3, X11 or XWayland,
and about 5 GB of free space.

**Steam Deck:** in Desktop Mode, run setup once, then add the launcher to Steam as a non-Steam game.

## For developers

Releases are packaged on Windows by `scripts/package_release.py linux-x64`. `.github/workflows/linux-check.yml` then
starts a published release (a pre-release will do) on several distributions: `gh workflow run linux-check.yml -f tag=v0.7.1`.
No ROM, and nothing made from one, ever goes there.
