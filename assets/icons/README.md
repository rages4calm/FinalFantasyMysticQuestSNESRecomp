# Application icons

Original artwork for FFMQ Recomp, drawn in code by `tools/make_icons.py` (no game art or logos). A gold medallion holds a faceted crystal, with the four elemental gems at the compass points: earth (north), wind (east), fire (south) and water (west).

- `ffmq-game`: the game exe, embedded through `ffmq-game.rc`.
- `ffmq-launcher`: the same medallion with a red recording badge, for the playtest launcher shortcut.

The PNG masters are 1024 px with transparency. Each ICO holds 16, 24, 32, 48, 64, 128 and 256 px variants. Regenerate with `python tools/make_icons.py assets/icons` (needs Pillow).
