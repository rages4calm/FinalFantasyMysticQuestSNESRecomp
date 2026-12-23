Final Fantasy Mystic Quest @VERSION@ for Linux

This download does NOT contain the game. It contains the launcher, the
recompiler and the source code, and it builds the game on your computer from
your own copy of the ROM. No ROM data is included or downloaded.

How to play: extract the whole folder somewhere you own (for example
~/Games), then start final-fantasy-mystic-quest.Companion
  That is the only program you need to start. Nothing else has to be
  installed, and it does not need Wine or Proton.

  1. Choose your ROM on the Play page.
       Final Fantasy - Mystic Quest (USA) (Rev 1)
  2. Press Run setup. It builds the game from your ROM (a few minutes; the
     first time it also downloads the build tools, about 800 MB, once per
     computer, into ~/.local/share/retcomm).
  3. Press Play. From then on Play just starts the game.

  If nothing happens when you open it, your file manager may have dropped the
  "can be run" permission. In a terminal, in this folder:
       chmod +x final-fantasy-mystic-quest.Companion

  "Update the game" on the Tools page installs a newer release into this same
  folder. Your saves, settings and music stay put. After an update, run setup
  once more; the launcher says so until you do.

There is also an .AppImage of this release: one file that keeps the game in
~/.local/share/final-fantasy-mystic-quest-recomp.

Extras: music packs (Tools page), RetroAchievements (its own page) and the
Randomizer (beside Play). A .rar or .7z music pack needs bsdtar, 7-Zip or
unrar installed; a .zip needs nothing.

Requirements: a 64-bit Intel or AMD computer, glibc 2.35 or newer (Ubuntu
22.04, Debian 12, Fedora 36, SteamOS 3.5 or later), OpenGL 3.3, X11 or
XWayland, about 5 GB of free disk space.
SOURCE_REVISIONS lists the exact commits this download was made from.
