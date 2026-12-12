// Labels and help text from the FFMQ Randomizer website (FFMQWebAsm/Pages/Index.razor at 94be51f, version 1.7.3), MIT, (c) 2022 wildham.
//
// Generated from the randomizer source at commit 94be51ff8f79ff42693611f3d6e026ed873b9a32:
//   FFMQWebAsm/Pages/Index.razor               the flag form (sections, labels, tooltips, conditional fields)
//   FFMQWebAsm/Shared/PreferencesSection.razor the "Preferences" (cosmetics) box
//   FFMQWebAsm/Shared/EnumFlag.razor           dropdowns list Enum.GetValues(...) with item.GetDescription(), i.e. every
//                                              member in numeric order with its [Description]; the site hides no member
//   FFMQRLib/Flags.cs, Enums*.cs, ...          property names and enum members
// Help: the site's tooltip with <br/> turned into \n and nothing else changed (typos and stray spaces kept).
// Order: site order, left column of each section box first, then the right column.
//
// Flags properties the site never shows (left out):
//   ProgressiveEnemizer  getter always returns false, setter discards the value ("// Delete 1.8"); kept only so old
//                        flag strings/YAML still parse.
//
// Flags shown with special behaviour:
//   EnemiesScalingLower/Upper, BossesScalingLower/Upper: each pair is ONE field on the site ("Standard Enemies Scaling",
//     "Bosses Scaling") with a "From" and a "To" dropdown; the site disables From values above To and To values below
//     From, so keep Lower <= Upper.
//   SkyCoinFragmentsQty: only shown when SkyCoinMode == ShatteredSkyCoin (otherwise Flags reads it back as Mid24).
//   EnemizerGroups: only shown when EnemizerAttacks != Normal ("Disabled") (otherwise Flags reads it back as MobsOnly).
//   HiddenFlags ("Mystery Flags"): on the site, turning it on replaces the whole flag form with a "Reset Flags" button
//     and greys out flag export; the flag string then hides every option.
//
// Quest Items has an "Items Placement" sub-heading over ChestsShuffle, NpcsShuffle and BattlefieldsShuffle with its own
// tooltip; see ItemsPlacementHeading / ItemsPlacementHelp.
//
// Preferences the website offers for a normal seed are all listed. Left out:
//   CustomSprites    filled by the "Upload Custom Sprites" file upload (PlayerSprite == "custom")
//   DarkKing         "Load Custom Dark King Sprite" .zip upload, shown only on the beta (dev) site
//   EnableBugFixes, Pazuzu6F   only on the separate "Improved Vanilla" page (Pages/ImprovedVanilla.razor), not on seeds
// AutoDownloadRom is a website-only behaviour (download the ROM automatically); it is listed because the site shows it.

public sealed record RandoChoice(string Value, string Label);           // Value = enum member name
public sealed record RandoOption(string Property, string Section, string Label, string Help, IReadOnlyList<RandoChoice>? Choices, string? VisibleWhenProperty = null, string[]? VisibleWhenValues = null, string[]? HiddenWhenValues = null);

public static class RandoOptionInfo
{
    public const string ItemsPlacementHeading = "Items Placement";
    public const string ItemsPlacementHelp = "Govern how shuffled Quest Items will be placed.\n\nPrioritize: Quest Items will always be found in these locations.\n\nInclude: Quest Items may be found in these locations.\n\nExclude: Quest Items will never be found in these locations.\n\nWhen some locations aren't prioritized (either included or excluded), Quest Items may land in brown boxes, in which case these locations will show up as Chests.";

    public const string PreferencesIntro = "Preferences doesn't affect the randomization and can be enabled/disabled without any impact on gameplay.";

    public static readonly IReadOnlyList<RandoOption> Flags = new RandoOption[]
    {
        new("ChestsShuffle", "Quest Items", "Original Chests",
            "Original Chests are all the red chests locations in the original game, except the Venus Key Chest in Focus Tower and the new Locked Chest in Spencer's Cave, which count as NPCs.\n\nIf a chest doesn't contain a Quest Item, it will show up as a brown box.",
            new RandoChoice[] { new("Prioritize", "Prioritize"), new("Include", "Include") }),
        new("NpcsShuffle", "Quest Items", "NPCs",
            "NPCs are all the NPC locations in the original game, as well as the new Reuben item in Mine, the Venus Key Chest in Focus Tower and the new Locked Chest in Spencer's Cave.",
            new RandoChoice[] { new("Prioritize", "Prioritize"), new("Include", "Include"), new("Exclude", "Exclude") }),
        new("BattlefieldsShuffle", "Quest Items", "Battlefields",
            "Battlefields are all the battlefields that gave a Quest Item in the original game; if Shuffle Battlefields Rewards is enabled, the locations will change, but the same number of battlefields will offer an item.",
            new RandoChoice[] { new("Prioritize", "Prioritize"), new("Include", "Include"), new("Exclude", "Exclude") }),
        new("LogicOptions", "Quest Items", "Logic",
            "Placement logic sets the rules that will be applied when placing items.\n\nFriendly: Required Items to clear a dungeon will never be placed in that dungeon to avoid the need to revisit it. Also, the Magic Mirror and the Mask will always be available before Ice Pyramid and Volcano, respectively. Note: If Dungeons are shuffled, Friendly logic will only ensure the availability of the Mirror and the Mask.\n\nStandard: Items are randomly placed and logic merely verifies that they're all accessible. As for Region access, only the Coins are considered.\n\nExpert: Same as Standard, but Items Placement logic also includes other routes than Coins: the Crests Teleporters, the Fireburg-Aquaria Lava bridge, the Aquaria-Spencer's Cave-Rainbow Bridge path and the Sealed Temple Exit trick.",
            new RandoChoice[] { new("Friendly", "Friendly"), new("Standard", "Standard"), new("Expert", "Expert") }),
        new("SkyCoinMode", "Quest Items", "Sky Coin Mode",
            "Configure how the Sky Coin is acquired.\n\nStandard: The Sky Coin will be found in a chest.\n\nStart With: The Sky Coin will be in your inventory at the start of the game.\n\nSave the Crystals: The Sky Coin will be acquired once you save all 4 crystals.\n\nShattered: The Sky Coin is split in 40 fragments; you can enter Doom Castle once the required amount is found.",
            new RandoChoice[] { new("Standard", "Standard"), new("StartWith", "Start With"), new("SaveTheCrystals", "Save the Crystals"), new("ShatteredSkyCoin", "Shattered Sky Coin") }),
        new("SkyCoinFragmentsQty", "Quest Items", "Sky Fragments Quantity",
            "Set the number of Sky Coin Fragments required to enter Doom Castle.\n\nRandom select one of the 3 previous options at random.",
            new RandoChoice[] { new("Low16", "Low (16)"), new("Mid24", "Mid (24)"), new("High32", "High (32)"), new("RandomNarrow", "Random 16-32"), new("RandomWide", "Random 10-38") },
            VisibleWhenProperty: "SkyCoinMode", VisibleWhenValues: new[] { "ShatteredSkyCoin" }),
        new("RandomStartingWeapon", "Quest Items", "Random Starting Weapon",
            "Replace the usual starting weapon with the Steel Sword, the Axe, the Cat Claw or the Bomb.",
            null),
        new("ProgressiveGear", "Quest Items", "Progressive Gear",
            "Pieces of gear are always acquired from weakest to strongest in a set.\n\nEg. you'll always received the Steel Sword first, then the Knight Sword and finally Excalibur, irrespective of the order the chests are opened.",
            null),
        new("ShuffleBoxesContent", "Consumables", "Shuffle Boxes' Content",
            "If enabled, the content of brown boxes will be shuffled amongst themselves.",
            null),
        new("BoxesDontReset", "Consumables", "Boxes Don't Reset",
            "If enabled, brown boxes don't reset once opened.",
            null),
        new("SeedVendorsSetting", "Consumables", "Seed Vendors",
            "Set Seed Vendors requirements.\n\nStandard: No requirement for Fireburg Vendor, Windia Vendor needs Dullahan to be defeated.\n\nNo Vendors: No vendors sell seeds. This include the vendor on Mac Ship.\n\nDefeat Jinn: Fireburg Vendor requires Jinn to be defeated, Windia Vendor still requires Dullahan.\n\nRandom Bosses: Both Vendors require a random boss to be defeated.",
            new RandoChoice[] { new("Standard", "Standard"), new("NoVendors", "No Vendors"), new("DefeatJinn", "Defeat Jinn"), new("RandomBosses", "Random Bosses") }),
        new("SeedQuantity", "Consumables", "World Seed Supply",
            "Set the number of locations containing Seeds.\n\nRegardless of the option selected, the Hero Chest before the Dark King will always contain Seeds and isn't included in the count.",
            new RandoChoice[] { new("Zero", "0"), new("One", "1"), new("Two", "2"), new("Five", "5"), new("Ten", "10"), new("TwentyFive", "25"), new("Random210", "Random 2-10"), new("Random025", "Random 0-25") }),
        new("DisableDuping", "Consumables", "Disable Seed Duping",
            "Fix the bug allowing you to duplicate consumable items when cancelling the command and running away from battle.",
            null),
        new("EnemiesScalingLower", "Enemies", "Standard Enemies Scaling: From",
            "Randomly adjust enemies stats by the selected range percentage.\n\nInclude mini-bosses' weaker clones.",
            new RandoChoice[] { new("Quarter", "25%"), new("Half", "50%"), new("ThreeQuarter", "75%"), new("Normal", "100%"), new("OneAndQuarter", "125%"), new("OneAndHalf", "150%"), new("Double", "200%"), new("DoubleAndHalf", "250%"), new("Triple", "300%") }),
        new("EnemiesScalingUpper", "Enemies", "Standard Enemies Scaling: To",
            "Randomly adjust enemies stats by the selected range percentage.\n\nInclude mini-bosses' weaker clones.",
            new RandoChoice[] { new("Quarter", "25%"), new("Half", "50%"), new("ThreeQuarter", "75%"), new("Normal", "100%"), new("OneAndQuarter", "125%"), new("OneAndHalf", "150%"), new("Double", "200%"), new("DoubleAndHalf", "250%"), new("Triple", "300%") }),
        new("BossesScalingLower", "Enemies", "Bosses Scaling: From",
            "Randomly adjust bosses stats by the selected range percentage.\n\nInclude Mini-Bosses, Bosses, Bosses' refights and the Dark King.",
            new RandoChoice[] { new("Quarter", "25%"), new("Half", "50%"), new("ThreeQuarter", "75%"), new("Normal", "100%"), new("OneAndQuarter", "125%"), new("OneAndHalf", "150%"), new("Double", "200%"), new("DoubleAndHalf", "250%"), new("Triple", "300%") }),
        new("BossesScalingUpper", "Enemies", "Bosses Scaling: To",
            "Randomly adjust bosses stats by the selected range percentage.\n\nInclude Mini-Bosses, Bosses, Bosses' refights and the Dark King.",
            new RandoChoice[] { new("Quarter", "25%"), new("Half", "50%"), new("ThreeQuarter", "75%"), new("Normal", "100%"), new("OneAndQuarter", "125%"), new("OneAndHalf", "150%"), new("Double", "200%"), new("DoubleAndHalf", "250%"), new("Triple", "300%") }),
        new("EnemizerAttacks", "Enemies", "Enemizer",
            "Modify enemies.\n\nDisabled: No modification.\n\nBalanced: Randomize every attack, but remove self-destruct and multiply; only the Dark Castle's bosses can get Dark King attacks.\n\nBalanced Expert: Same as balanced, but enemies tends to have stronger attacks.\n\nElemental: Enemies are assigned an element. They get an appropriate Elemental attack, resist that element and become weak to the opposite element.\nFire: Weak to Water.\nWater: Weak to Earth.\nEarth: Weak to Air.\nAir: Weak to Fire.\nThunder: Weak to Fire & Earth.\n\nChaos Randomization: Randomize every attack. Any attack is possible.\n\nSelf-destruct: Every enemy self destructs\n\nScript Shuffle: Shuffle the whole attack script between each enemies.",
            new RandoChoice[] { new("Normal", "Disabled"), new("SimpleShuffle", "Script Shuffle"), new("Balanced", "Balanced"), new("BalancedExpert", "Balanced Expert"), new("Elemental", "Elemental"), new("Chaos", "Chaos Randomization"), new("SelfDestruct", "Self-Destruct") }),
        new("EnemizerGroups", "Enemies", "Enemizer Groups",
            "Set which enemies groups will be affected by Enemizer.",
            new RandoChoice[] { new("MobsOnly", "Mobs Only"), new("MobsBosses", "Mobs & Bosses"), new("MobsBossesDK", "Mobs, Bosses & Dark King") },
            VisibleWhenProperty: "EnemizerAttacks", HiddenWhenValues: new[] { "Normal" }),
        new("ShuffleResWeakType", "Enemies", "Shuffle Resist/Weakness Types",
            "Resistance and weakness types are shuffled for all enemies.",
            null),
        new("EnemiesDensity", "Enemies", "Enemies Density",
            "Set how many enemies are on each maps.",
            new RandoChoice[] { new("All", "100%"), new("ThreeQuarter", "75%"), new("Half", "50%"), new("Quarter", "25%"), new("None", "0%") }),
        new("ShuffleEnemiesPosition", "Enemies", "Shuffle Enemies' Positions",
            "Instead of their original position in a given map, enemies are randomly placed.",
            null),
        new("ProgressiveFormations", "Enemies", "Progressive Formations",
            "Enemies' formations are selected by regions, with the weakest formations always selected in Foresta and the strongest in Windia.\n\nDisabled: Standard formations are used.\n\nBy Regions (Strict): Formations will come exclusively from the current region, whatever the map is.\n\nBy Regions (Keep Type): Formations will keep the original formation type and match with the nearest power level.",
            new RandoChoice[] { new("Disabled", "Disabled"), new("RegionsStrict", "By Regions (Strict)"), new("RegionsKeepType", "By Regions (Keep Type)") }),
        new("DoomCastleMode", "Maps", "Doom Castle",
            "Change how you reach the Dark King.\n\nStandard: You need to defeat all four bosses and their floors to reach the Dark King.\n\nBoss Rush: Only the bosses are blocking your way in the corridor to the Dark King's room.\n\nDark King Only: The way to the Dark King is free of any obstacle.",
            new RandoChoice[] { new("Standard", "Standard"), new("BossRush", "Boss Rush"), new("DarkKingOnly", "Dark King Only") }),
        new("DoomCastleAccess", "Maps", "Doom Castle Access",
            "Set how accessible Doom Castle is.\n\nStandard: You need to free Mac's Ship with the MegaGrenades and give Mac his cap to reach Doom Castle.\n\nFreed Ship: Mac's Ship is already freed, you just need the Captain Cap.\n\nShortcut: Create a shortcut granting access from the start to Doom Castle at Focus Tower's entrance.\n\nThe Freed Ship and Shortcut options also modify the Desert floor so it can be navigated without the Mega Grenades and the Dragon Claw.",
            new RandoChoice[] { new("Standard", "Standard"), new("FreedShip", "Freed Ship"), new("FocusTowerShortcut", "Shortcut") }),
        new("TweakedDungeons", "Maps", "Tweak Frustrating Dungeons",
            "Make some small changes to a few of the most annoying dungeons.\n\nIce Pyramid: Add 3 shortcuts on the 1st floor.\n\nGiant Tree: Add shortcuts on the 1st and 4th floors and curtail mushrooms population.\n\nPazuzu's Tower: Staircases are devoid of enemies (regardless of Enemies Density settings).",
            null),
        new("OverworldShuffle", "Maps", "Overworld Shuffle",
            "Shuffle the Overworld.",
            null),
        new("CrestShuffle", "Maps", "Crests Shuffle",
            "Shuffle the Crest tiles amongst themselves.",
            null),
        new("MapShuffling", "Maps", "Maps Shuffle",
            "Shuffle locations.\n\nNone: No shuffle.\n\nDungeons Internal: Shuffle each individual dungeons' floors. Temples and Towns aren't included.\n\nDungeons Mixed: Mix up all dungeons' floors amongst themselves. \n\nEverything: Shuffle the dungeons, temples and towns' floors all amongst each others.\n\nWhen dungeons are shuffled, defeating Pazuzu won't teleport you to the 7th floor, you have to get there normally to save the Crystal and get Pazuzu's Chest. Some one ways have been blocked in Lava Dome, Giant Tree & Pazuzu's Tower to avoid softlock.",
            new RandoChoice[] { new("None", "None"), new("DungeonsInternal", "Dungeons Internal"), new("DungeonsMixed", "Dungeons Mixed"), new("Everything", "Everything") }),
        new("StartingCompanion", "Companions", "Starting Companion",
            "Set a companion to start with.\n\nRandom: Randomly select one companion.\n\nRandom+None: Randomly select a companion, with the possibility of none selected.",
            new RandoChoice[] { new("None", "None"), new("Kaeli", "Kaeli"), new("Tristam", "Tristam"), new("Phoebe", "Phoebe"), new("Reuben", "Reuben"), new("Random", "Random"), new("RandomPlusNone", "Random+None") }),
        new("AvailableCompanions", "Companions", "Available Companions",
            "Select randomly which companions will join your party. Unavailable companions can still be reached to get their items and complete their quests if needed.\n\nNote: If a Starting Companion is selected, it will always be available, regardless of this setting.",
            new RandoChoice[] { new("Four", "4"), new("Three", "3"), new("Two", "2"), new("One", "1"), new("Zero", "0"), new("Random14", "Random 1-4"), new("Random04", "Random 0-4") }),
        new("CompanionsLocations", "Companions", "Companions' Locations",
            "Set the primary location of companions. Their secondary location is always the same.\n\nStandard: Companions will be at the same locations as in the original game.\n\nShuffled: Companions' locations are shuffled amongst themselves.\n\nShuffled Extended: Add all the Temples, as well as Phoebe's House and the Rope Bridge as possible locations.",
            new RandoChoice[] { new("Standard", "Standard"), new("Shuffled", "Shuffled"), new("ShuffledExtended", "Shuffled Extended") }),
        new("KaelisMomFightMinotaur", "Companions", "Kaeli's Mom Fight Minotaur",
            "Transfer Kaeli's requirements (Tree Wither, Elixir) and the two items she's giving to her mom. Kaeli will be available to join the party right away without the Tree Wither.",
            null),
        new("CompanionLevelingType", "Companions", "Leveling Type",
            "Set how companions gain levels.\n\nQuests: Complete each companion's individual quest for them to promote to their second version.\n\nQuests Extended: Each companion has four exclusive quests, leveling each time a quest is completed.\n\nSave the Crystals (All): Each time a Crystal is saved, all companions gain levels.\n\nSave the Crystals (Individual): Each companion will level to their second version when a specific Crystal is saved.\n\nBenjamin Level: Companions' level tracks Benjamin's.",
            new RandoChoice[] { new("Quests", "Quests"), new("QuestsExtended", "Quests Extended"), new("SaveCrystalsIndividual", "Save the Crystals (Individual)"), new("SaveCrystalsAll", "Save the Crystals (All)"), new("BenPlus0", "Benjamin Level"), new("BenPlus5", "Benjamin Level + 5"), new("BenPlus10", "Benjamin Level + 10") }),
        new("CompanionSpellbookType", "Companions", "Spellbook Type",
            "Update companions' spellbook.\n\nStandard: Original game spellbooks.\n\nStandard Extended: Add some extra spells. Tristam gains Exit and Quake and Reuben gets Blizzard. For some leveling settings, Kaeli also gains Meteor and Tristam receives Flare.\n\nRandom Balanced: Randomize the spellbooks with an appropriate mix of spells.\n\nRandom Chaos: Randomize the spellbooks in total free-for-all.",
            new RandoChoice[] { new("Standard", "Standard"), new("Extended", "Extended"), new("RandomBalanced", "Random Balanced"), new("RandomChaos", "Random Chaos") }),
        new("LevelingCurve", "Other", "Leveling Curve",
            "Adjust the quantity of XP needed to gain levels.\n\nA curve of 2x means that leveling will be twice faster.",
            new RandoChoice[] { new("Half", "0.5x"), new("Normal", "1x"), new("OneAndHalf", "1.5x"), new("Double", "2x"), new("DoubleAndHalf", "2.5x"), new("Triple", "3x"), new("Quadruple", "4x") }),
        new("ShuffleBattlefieldRewards", "Other", "Shuffle Battlefields Rewards",
            "Shuffle the type of reward (Item, XP, GP) given by battlefields and color code them by reward type.\n\nBlue: Give an item.\n\nGrey: Give XP.\n\nGreen: Give GP.",
            null),
        new("BattlesQuantity", "Other", "Battlefields Battles Quantity",
            "Adjust the number of battles that need to be fought to get a battlefield's reward.",
            new RandoChoice[] { new("Ten", "10"), new("Seven", "7"), new("Five", "5"), new("Three", "3"), new("One", "1"), new("RandomHigh", "Random 1-10"), new("RandomLow", "Random 1-5") }),
        new("HintMode", "Other", "Hint NPCs",
            "Four NPCs, one in each INN, will reveal the location of an item. NPCs will never hint for an item already in your inventory, so hints may change during playthrough.\nIf Enemy Density is set to 0%, NPCs will refuse to give hints until you have enough GPs to also cover any remaining vendor items. \n\nNone: No Hints.\n\nFree: Hints are given for free.\n\nFixed: All hints will cost that amount of GPs.\n\nProgressive: Each time you buy a hint, the cost of the other hints will increment by that amount.",
            new RandoChoice[] { new("None", "None"), new("Free", "Free"), new("Fixed250", "250 GP Fixed"), new("Fixed500", "500 GP Fixed"), new("Fixed1000", "1000 GP Fixed"), new("Prog125", "125 GP Progressive"), new("Prog250", "250 GP Progressive"), new("Prog500", "500 GP Progressive") }),
        new("DisableSpoilers", "Other", "Disable Spoilers File",
            "Prevent the generation of a spoilers file with each Key Item's locations, only the GameInfo screen data will be included.",
            null),
        new("HiddenFlags", "Other", "Mystery Flags",
            "Hide the flags options. This flag cannot be undone; it is recommended to backup or export your flags before enabling this option.",
            null),
    };

    public static readonly IReadOnlyList<RandoOption> Preferences = new RandoOption[]
    {
        new("RandomBenjaminPalette", "Preferences", "Randomize Benjamin's Palette",
            "Randomly select Benjamin's palette, giving him a brand new look!",
            null),
        // Value = sprite file name in FFMQRLib/sprites/customsprites.zip (what Preferences.PlayerSprite stores), Label = its display name.
        // Site order: Default/Benjamin, the bundled sprites sorted by name (PlayerSprites.LoadMetadata: OrderBy(s => s.name)), Random.
        // The site's last item, "Upload Custom Sprites" (Value "custom", fills Preferences.CustomSprites from a .bmp/.png), is left out.
        new("PlayerSprite", "Preferences", "Custom Player Sprite",
            "Select a custom sprite set to replace the main character.\n\nDefault/Benjamin will keep the rom original sprite or an hacked rom sprite.\n\nUpload Custom Sprites allows you to upload your own spritesheet.",
            new RandoChoice[]
            {
                new("default", "Default/Benjamin"), new("adol", "Adol (Ys)"), new("aerith", "Aerith"), new("airship", "Airship"),
                new("ant", "Ant"), new("arion", "Arion"), new("knightarmor", "Armored Knight"), new("astronaut-lal", "Astronaut"),
                new("baronguard", "Baron Guard"), new("bartz", "Bartz"), new("alienbehemoth-lal", "Behemoth (Live A Live)"), new("beholder", "Beholder"),
                new("blackchocobo", "Black Chocobo"), new("blackmage", "Black Mage"), new("bluelizard", "Blue Lizard"), new("bomb-ff4", "Bomb"),
                new("boyacky", "Boyacky"), new("bunjamin", "Bunjamin (Brown)"), new("pink_bunjamin", "Bunjamin (Pink)"), new("white_bunjamin", "Bunjamin (White)"),
                new("captainmac", "Captain Mac"), new("emeraldcarb", "Carbuncle"), new("dcecil", "Cecil (Dark Knight)"), new("pcecil", "Cecil (Paladin)"),
                new("charlie-nash-sfa", "Charlie Nash (Alpha)"), new("charlie-nash-sf5", "Charlie Nash (V)"), new("chicken", "Chicken"), new("cid-4", "Cid (FF4)"),
                new("cid-5", "Cid (FF5)"), new("cid-7", "Cid (FF7)"), new("cloudff7", "Cloud"), new("whitecolffmq", "Cloud Man"),
                new("core", "Core"), new("crab", "Crab"), new("cube", "Cube"), new("cyan-ff6", "Cyan"),
                new("cyrus", "Cyrus"), new("dancer", "Dancer"), new("darthvader", "Darth Vader"), new("dino", "Dino"),
                new("doronjo", "Doronjo"), new("dragon", "Dragon"), new("dragonclaw", "Dragon Claw"), new("edgar", "Edgar"),
                new("edge", "Edge"), new("edward", "Edward"), new("calebegg", "Egg"), new("eggblock_blue", "Egg Block (Blue)"),
                new("eggblock_green", "Egg Block (Green)"), new("eggblock_red", "Egg Block (Red)"), new("eggblock_yellow", "Egg Block (Yellow)"), new("exdeath", "Exdeath"),
                new("faris", "Faris"), new("nesfighter", "Fighter (NES)"), new("fighter", "Fighter (PR)"), new("firebrand", "Firebrand"),
                new("firion", "Firion"), new("freedy_fazbear", "Freddy"), new("fusoya", "FuSoYa"), new("ghido-turtle", "Ghido"),
                new("golbez", "Golbez"), new("golem", "Golem"), new("hebinx", "Hebinx"), new("hsienko", "Hsien-Ko"),
                new("ffl2-pc", "Human"), new("impff5", "Imp"), new("kain", "Kain"), new("kefka", "Kefka"),
                new("kirby", "Kirby"), new("ct-kittyadolfo", "Kitty (Adolfo)"), new("ct-kitty", "Kitty (Beige)"), new("ct-kittycalico", "Kitty (Calico)"),
                new("ct-kittytabby", "Kitty (Tabby)"), new("ct-kittyellow", "Kitty (Yellow)"), new("krile", "Krile"), new("lamia", "Lamia"),
                new("lea", "Lea"), new("lenna", "Lenna"), new("linklttp", "Link (ALTTP)"), new("gblink", "Link (GB)"),
                new("neslink", "Link (NES)"), new("locke", "Locke"), new("lonewolf", "Lone Wolf"), new("mario-nes", "Mario"),
                new("may", "May"), new("megaman", "MegaMan"), new("mini", "Mini"), new("mogff6", "Mog"),
                new("moogle", "Moogle"), new("oneeye", "Mr S"), new("namingway", "Namingway"), new("ness", "Ness"),
                new("ff1ninja", "Ninja"), new("old_man", "Old Man"), new("old_woman", "Old Woman"), new("omega", "Omega"),
                new("onionknight", "Onion Knight"), new("cid-mq", "Otto"), new("pazuzu", "Pazuzu"), new("pig-ff4", "Pig"),
                new("pikachu", "Pikachu"), new("pirate", "Pirate"), new("prinny", "Prinny"), new("quote", "Quote"),
                new("ram", "Ram"), new("rashid-sf6", "Rashid\u00e8"), new("ray-sots", "Ray"), new("pokemontrainer", "Red"),
                new("redmage", "Red Mage"), new("relm", "Relm"), new("richter", "Richter"), new("roan", "Roan"),
                new("rooks", "Rooks"), new("rosa", "Rosa"), new("roto", "Roto"), new("rydia", "Rydia (Adult)"),
                new("rydia-child", "Rydia (Child)"), new("sabin", "Sabin"), new("oldsage", "Sage"), new("samus", "Samus"),
                new("shadow-ff6", "Shadow"), new("shark", "Shark"), new("skeleton", "Skeleton"), new("slime_green", "Slime"),
                new("slime_jelly", "Slime (Jelly)"), new("slime_ooze", "Slime (Ooze)"), new("snolid", "Snolid Ice"), new("sora", "Sora"),
                new("spencer", "Spencer"), new("subrosian", "Subrosian"), new("sveta_human", "Sveta (Human)"), new("sveta_wolf", "Sveta (Wolf)"),
                new("tellah", "Tellah"), new("terra", "Terra"), new("thief-ff1", "Thief"), new("tifa", "Tifa"),
                new("tigerman", "Tigerman"), new("tonberry", "Tonberry"), new("tonzura", "Tonzura"), new("ultros", "Ultros"),
                new("vega", "Vega"), new("white_mage", "White Mage"), new("x10mascot", "x10power"), new("yang", "Yang"),
                new("yoshi_blue", "Yoshi (Blue)"), new("yoshi_green", "Yoshi (Green)"), new("yoshi_red", "Yoshi (Red)"), new("yoshi_yellow", "Yoshi (Yellow)"),
                new("zidane", "Zidane"), new("zuh", "Zuh"), new("random", "Random"),
            }),
        new("DarkKingTrueForm", "Preferences", "Randomize Dark King's True Form",
            "Dark King's True Form will be randomly selected and replace his Space Spider form.",
            null),
        new("MusicMode", "Preferences", "Music Mode",
            "Set Music mode.\n\nNormal: Normal game music is played.\n\nShuffle: Music tracks are shuffled.\n\nMute: Music is muted.",
            new RandoChoice[] { new("Normal", "Normal"), new("Shuffle", "Shuffle Tracks"), new("Mute", "Mute Music") }),
        // A colour picker on the site, not a list: Preferences.WindowPalette is a ushort SNES BGR555 colour
        // (r/8 + (g/8)*32 + (b/8)*1024, default 0x5140 = #0050A0), so Choices is null even though it is not a bool.
        new("WindowPalette", "Preferences", "Default Window Palette",
            "Set the Window starting palette.\n\nDefault blue is RGB 0, 80, 160 (#0050A0).",
            null),
        new("AutoDownloadRom", "Preferences", "Automatically Download ROM",
            "Automatically download the ROM file once it's generated instead of having to click the download button.",
            null),
        new("ReduceBattleFlash", "Preferences", "Reduce Battle Flashes",
            "Remove flash effects at the start of battle and when swinging the Sword, the Axe and the Morning Star.",
            null),
        new("DisableSpeedHacks", "Preferences", "Disable Speed Hacks",
            "Disable the movement speedup for Ben.",
            null),
    };
}
