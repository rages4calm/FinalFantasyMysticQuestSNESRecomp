Replacement music (MSU-1)
=========================

This folder holds CD-quality recordings that replace the game's music,
one file per song. Sound effects are not affected, and any song without a
file plays the original music.

1. Get a pack
   Final Fantasy Mystic Quest MSU-1 packs are listed in the zeldix.net
   forum thread "Final Fantasy - Mystic Quest" (zeldix.net/t2045):
     - Sean Shakianski mastered soundtrack (presented by PepilloPeV):
       one file on box.com, FinalFantasyMq-Shianski-PresentedByPeV.rar,
       about 185 MB (all 26 songs, about 285 MB once imported). Use the
       "PCM Packs" link in the thread's first post.
     - Breath of Fire 3 and Lords of Thunder interpretations by Oipo
       (their download host was not answering in December 2026).
   You need a PCM pack: .pcm files named like ffmq_msu1-1.pcm ...
   ffmq_msu1-26.pcm. The small "ffmq_msu1.zip" patch at the top of the
   thread (an .ips, .asm, .msu and a readme) has no music in it and is not
   needed: this version of the game supports MSU-1 by itself.

2. Import it
   Drop the pack's .rar, .zip or .7z (or the extracted folder) onto
   "Import Music Pack.cmd" in the game folder. You do not need to extract
   it first. It copies the tracks here, checks them, lists which songs they
   cover, and turns the music on.

   By hand instead: copy the .pcm files into this folder and turn on
   Mods > Music replacement > Replacement music (MSU-1 tracks).

3. Go back to the original music
   Run "Import Music Pack.cmd /remove", or turn the mod off.

Track numbers are the game's song numbers (Conn's track map):
   1 Battle 1          10 Waterfall/dungeons   19 Rock 'n' Roll
   2 Battle 2          11 Middle tower         20 Rock theme
   3 Battle 3          12 Doom Castle          21 Party member joins
   4 Victory           13 Forest               22 Party defeated
   5 World map         14 Phoebe's cutscene    23 Hurry up
   6 Fossil Labyrinth  15 Foresta              24 Title screen
   7 Ice dungeon       16 Foresta (2)          25 Ending
   8 Lava Dome         17 Faeria town          26 Crystal restored
   9 Pazuzu's Tower    18 Windaria town

In netplay, every player needs the same music files.
