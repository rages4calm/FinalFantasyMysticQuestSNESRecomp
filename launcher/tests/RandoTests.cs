using System.Globalization;
using System.Security.Cryptography;
using Companion.Launcher.Core;

/// <summary>
/// The built-in randomizer: website links, the title hash, the cfg overlay, which mods a seed may use, and with the
/// player's own ROMs (FFMQ_TEST_ROMS) that seeds are byte-identical to www.ffmqrando.net's on any Windows language.
/// FFMQ_TEST_SETUP_PACK + FFMQ_TEST_ROM_FILE also build a seed's game for real (no window; nothing is played).
/// </summary>
internal static class RandoTests
{
    private static void Check(bool condition, string what) { if (!condition) throw new Exception("expected: " + what); }
    private static void Equal<T>(T expected, T actual, string what) { if (!EqualityComparer<T>.Default.Equals(expected, actual)) throw new Exception($"expected {what}: {expected}, got {actual}"); }

    // Hashes of the website's own downloads (www.ffmqrando.net, 1.7.3, default cosmetics), fetched 2026-12-12.
    private const string DefaultSha = "52a1d2f4b50307c7687032abe11fd5464ca50940ea7194b73b4ed0b05b97313a";
    private const string HeavySha = "b647b600712fa35206bf7601baf693cd7492baa34b77a85fa1e3a3615d0ef57c";
    private const string Sgl26Sha = "5f246181658b06c5915e63e3f84703a25d8b23e1eeeb6436ed6ac773010ede78";

    public static void Links()
    {
        var p = RandoLink.Parse("https://www.ffmqrando.net/?s=1A2B3C4D&f=OIwwGolut0gJ")!;
        Equal("1A2B3C4D", p.Seed, "seed from a link"); Equal("OIwwGolut0gJ", p.Flags, "flags from a link");
        p = RandoLink.Parse("https://www.ffmqrando.net/#flags?s=c0ffee&f=FT21EP2XlHSdAAAA")!;
        Equal("00C0FFEE", p.Seed, "short seed padded and upper-cased, after a #section");
        p = RandoLink.Parse("FFMQR_1.7.3_DEADBEEF_yXJiXS3WuEoJ.sfc")!;
        Equal("DEADBEEF", p.Seed, "seed from a file name"); Equal("yXJiXS3WuEoJ", p.Flags, "flags"); Equal("1.7.3", p.Version, "version");
        p = RandoLink.Parse("FFMQR_1.7.3_DEADBEEF_yXJiXS3WuEoJ");
        Check(p is { Seed: "DEADBEEF", Flags: "yXJiXS3WuEoJ", Version: "1.7.3" }, "a file name copied while Windows hides .sfc");
        p = RandoLink.Parse(@"C:\Downloads\FFMQR_Spoilers_1.7.3_DEADBEEF_ab_cd-~.txt")!;
        Equal("ab_cd-~", p.Flags, "flags with _ from a spoiler log name");
        p = RandoLink.Parse("FFMQR_1.6.2_00000001_OIClL_x-OBUA.sfc")!;
        Equal("1.6.2", p.Version, "an older version is reported");
        Equal("dev", RandoLink.Parse("https://dev.ffmqrando.net/?s=12345678&f=abcdEFGH")!.Version, "the beta site is reported");
        Equal("OIwwGolut0gJ", RandoLink.Parse("  OIwwGolut0gJ ")!.Flags, "a bare flag string");
        Check(RandoLink.Parse("hello world") is null, "not a link");
        Check(RandoLink.Parse("") is null, "empty");
        Equal("https://www.ffmqrando.net/?s=1A2B3C4D&f=OIwwGolut0gJ", RandoLink.Format("1A2B3C4D", "OIwwGolut0gJ"), "share link");
        Check(RandoLink.IsSeed(RandoLink.Roll()) && RandoLink.Roll().Length == 8, "roll gives 8 hex digits");
    }

    public static void HashAndFlags()
    {
        Equal("NMMIOOON", RandoGenerator.TitleHash("1A2B3C4D", "OIwwGolut0gJ"), "title hash (the website's spoiler log and title screen)");
        Equal("OIwwGolut0gJ", RandoGenerator.WriteFlags(new FFMQLib.Flags()), "new Flags() is the library default");
        Equal("OIwwGolut0gJ", RandoGenerator.Canonical("OIwwGolut0gJ"), "canonical flags read back the same");
        // Another version's flag string usually reads as valid 1.7.3 flags too (with another meaning); the window
        // says which version it makes, and a file name's version is checked (RandoLink.Parse).
        Check(Throws(() => RandoGenerator.Canonical("!!!!")), "garbage flags are refused");
        var presets = RandoGenerator.Presets();
        Equal(14, presets.Count, "the website's 14 presets ship beside the launcher");
        Check(presets.Any(p => p.File == RandoGenerator.DefaultPreset), "the website's default preset is there");
        Equal("FT21EP2XlHSdAAAA", RandoGenerator.ResolvePreset("sgl2026", "00C0FFEE"), "SGL 2026 resolves per seed like the website");
        // The same under a Turkish culture on the calling thread (the library breaks there without the invariant thread).
        var before = CultureInfo.CurrentCulture;
        try { CultureInfo.CurrentCulture = new CultureInfo("tr-TR"); Equal("FT21EP2XlHSdAAAA", RandoGenerator.ResolvePreset("sgl2026", "00C0FFEE"), "same under tr-TR"); }
        finally { CultureInfo.CurrentCulture = before; }
        var a = RandoSeed.MakeId("1.7.3", "1A2B3C4D", "OIwwGolut0gJ", new Dictionary<string, string>());
        var b = RandoSeed.MakeId("1.7.3", "1A2B3C4D", "OIwwGolut0gJ", new Dictionary<string, string> { ["MusicMode"] = "Mute" });
        Check(a.StartsWith("1.7.3-1A2B3C4D-") && a != b && b.Contains("-c"), "one folder per distinct ROM: " + a + " / " + b);
    }

    public static void Overlay(string repo, string scratch)
    {
        var target = Path.Combine(scratch, "rando-cfg");
        RandoBuilder.WriteCfg(Path.Combine(repo, "recomp"), target);
        var dropped = Directory.EnumerateFiles(target).Sum(f => File.ReadLines(f).Count(l => l.StartsWith("# randomizer overlay: ", StringComparison.Ordinal)));
        Equal(15, dropped, "lines commented out by recomp/randomizer/overlay.txt");
        Check(File.ReadAllText(Path.Combine(target, "bank0d.cfg")).Contains("# randomizer overlay: mod_hook        81fc"), "the music hook is out");
        Check(File.ReadAllText(Path.Combine(target, "bank02.cfg")).Contains("\nmod_hook        a71c FfmqAllyWeaknessScan"), "smarter allies stay in");
        Check(File.Exists(Path.Combine(target, "generate.toml")) && File.Exists(Path.Combine(target, "symbols.toml")), "the rest of recomp/ is copied");
        Check(!Directory.Exists(Path.Combine(target, "randomizer")), "the overlay itself is not copied");
        // A rule that matches nothing stops the build.
        var fake = Path.Combine(scratch, "fake-recomp");
        Directory.CreateDirectory(Path.Combine(fake, "randomizer"));
        File.WriteAllText(Path.Combine(fake, "bank02.cfg"), "mod_hook 1234 X\n");
        File.WriteAllText(Path.Combine(fake, "randomizer", "overlay.txt"), "randomizer " + RandoGenerator.Version + "\ndrop bank02.cfg mod_hook 9999\n");
        Check(Throws(() => RandoBuilder.WriteCfg(fake, Path.Combine(scratch, "fake-out"))), "a stale rule stops the build");
        File.WriteAllText(Path.Combine(fake, "randomizer", "overlay.txt"), "randomizer 0.0.1\n");
        Check(Throws(() => RandoBuilder.WriteCfg(fake, Path.Combine(scratch, "fake-out"))), "an overlay for another version stops the build");
    }

    public static void Mods(string repo, string scratch)
    {
        var target = Path.Combine(scratch, "rando-mods");
        RandoBuilder.WriteMods(Path.Combine(repo, "mods", "preloaded"), target, new string('a', 64));
        foreach (var manifest in Directory.EnumerateFiles(target, "manifest.toml", SearchOption.AllDirectories))
        {
            var text = File.ReadAllText(manifest);
            Check(text.Contains("rom_sha256 = \"" + new string('a', 64) + "\"") && !text.Contains(RomCheck.Rev1Sha256), "targets the seed: " + manifest);
        }
        // Seeds: the three fixes the randomizer has itself are always off; race seeds also lose rule-changing mods.
        var main = "format_version = 1\n\n[[package]]\nid = \"ffmq.fixes\"\nversion = \"1.0.0\"\n\n[[feature]]\npackage_id = \"ffmq.fixes\"\nid = \"life_undead\"\nenabled = true\n\n[[feature]]\npackage_id = \"ffmq.gameplay\"\nid = \"battle_speed\"\nenabled = true\n\n[[feature]]\npackage_id = \"ffmq.gameplay\"\nid = \"weapon_switch_walking\"\nenabled = true\n";
        var casual = SeedRules.SeedState(main, race: false);
        Check(!SeedRules.IsOn(casual, "ffmq.fixes", "life_undead"), "Life fix off in seeds");
        Check(casual.Contains("id = \"companion_gear\"\nenabled = false") || !SeedRules.IsOn(casual, "ffmq.fixes", "companion_gear"), "companion fix off in seeds");
        Check(SeedRules.IsOn(casual, "ffmq.gameplay", "battle_speed"), "battle speed kept for a casual seed");
        Check(SeedRules.IsOn(casual, "ffmq.gameplay", "weapon_switch_walking"), "weapon switching kept");
        var race = SeedRules.SeedState(main, race: true);
        Check(!SeedRules.IsOn(race, "ffmq.gameplay", "battle_speed"), "battle speed off for a race");
        Check(race.Contains("id = \"smart_allies\"") && !SeedRules.IsOn(race, "ffmq.gameplay", "smart_allies"), "smarter allies (on by default) written off for a race");
        Check(SeedRules.IsOn(race, "ffmq.gameplay", "weapon_switch_walking"), "weapon switching kept for a race");
        var none = SeedRules.SeedState(null, race: false);
        Check(!SeedRules.IsOn(none, "ffmq.fixes", "pazuzu_floor6") && none.Contains("pazuzu_floor6"), "no state.toml yet: still written off");
        Check(SeedRules.Effects(main, false).Any(e => e.StartsWith("life undead")), "the window says why the Life fix is off");
    }

    public static void BuildLock(string scratch)
    {
        var pack = Path.Combine(scratch, "lock-pack");
        Directory.CreateDirectory(pack);
        Check(!SetupPack.IsBuilding(pack), "no build yet");
        Check(!File.Exists(Path.Combine(pack, SetupPack.BuildLockFile)), "checking leaves no lock file behind");
        using (new FileStream(Path.Combine(pack, SetupPack.BuildLockFile), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None, 1, FileOptions.DeleteOnClose))
        {
            Check(SetupPack.IsBuilding(pack), "a held lock is a running build");
            Check(UpdateService.IsGameRunning(pack), "an update waits for a running build");
            try { SetupPack.BuildAsync(pack, "rom.sfc", null, CancellationToken.None).GetAwaiter().GetResult(); throw new Exception("expected: a second build is refused"); }
            catch (InvalidOperationException error) { Check(error.Message.Contains("already being built"), "says why: " + error.Message); }
        }
        Check(!SetupPack.IsBuilding(pack) && !File.Exists(Path.Combine(pack, SetupPack.BuildLockFile)), "the lock goes with the build");
        var old = new RandoSeed { RandomizerVersion = "1.6.2", Folder = scratch };
        Check(!RandoBuilder.CanBuild(old), "a seed of another randomizer version is never rebuilt with this overlay");
    }

    public static void RealSeeds()
    {
        var directory = Environment.GetEnvironmentVariable("FFMQ_TEST_ROMS");
        if (string.IsNullOrEmpty(directory)) throw new SkipException("FFMQ_TEST_ROMS not set");
        var rev1 = RandoGenerator.ReadInputRom(Path.Combine(directory, RomCheck.FileName));
        string Sha(byte[] b) => Convert.ToHexString(SHA256.HashData(b)).ToLowerInvariant();
        var none = new Dictionary<string, string>();
        var d = RandoGenerator.Generate(rev1, "1A2B3C4D", "OIwwGolut0gJ", none);
        Equal(DefaultSha, Sha(d.Rom), "default flags: the website's ROM"); Equal("NMMIOOON", d.Hash, "hash");
        Check(d.Spoiler.Contains("NMMIOOON"), "spoiler log made");
        Equal(HeavySha, Sha(RandoGenerator.Generate(rev1, "DEADBEEF", "yXJiXS3WuEoJ", none).Rom), "heavy shuffle flags: the website's ROM");
        var before = CultureInfo.CurrentCulture;
        try
        {
            CultureInfo.CurrentCulture = CultureInfo.CurrentUICulture = new CultureInfo("tr-TR");
            Equal(Sgl26Sha, Sha(RandoGenerator.Generate(rev1, "00C0FFEE", RandoGenerator.ResolvePreset("sgl2026", "00C0FFEE"), none).Rom), "SGL 2026 preset on a Turkish Windows: the website's ROM");
        }
        finally { CultureInfo.CurrentCulture = CultureInfo.CurrentUICulture = before; }
        var v10Path = Path.Combine(directory, "Final Fantasy - Mystic Quest (USA).sfc");
        if (File.Exists(v10Path))
            Equal(DefaultSha, Sha(RandoGenerator.Generate(RandoGenerator.ReadInputRom(v10Path), "1A2B3C4D", "OIwwGolut0gJ", none).Rom), "the 1.0 ROM makes the same seed");
        var cosm = RandoGenerator.Generate(rev1, "1A2B3C4D", "OIwwGolut0gJ", new Dictionary<string, string> { ["MusicMode"] = "Mute" });
        Check(Sha(cosm.Rom) != DefaultSha && cosm.Hash == "NMMIOOON", "cosmetics change the file, never the hash");
    }

    public static void RealSeedBuild(string scratch)
    {
        var pack = Environment.GetEnvironmentVariable("FFMQ_TEST_SETUP_PACK");
        var rom = Environment.GetEnvironmentVariable("FFMQ_TEST_ROM_FILE");
        if (string.IsNullOrEmpty(pack) || string.IsNullOrEmpty(rom)) throw new SkipException("FFMQ_TEST_SETUP_PACK / FFMQ_TEST_ROM_FILE not set");
        var where = RandoBuilder.Pack(pack, out var problem);
        Check(problem is null, "the release can make seeds: " + problem);
        foreach (var old in RandoSeed.All(RandoBuilder.SeedsRoot(where)).Where(s => s.Seed == "1A2B3C4D")) RandoBuilder.Delete(old);
        var seed = RandoBuilder.Create(where, rom, "1A2B3C4D", "OIwwGolut0gJ", "", new Dictionary<string, string>(), race: false);
        Equal(DefaultSha, seed.RomSha256, "the seed ROM is the website's");
        Check(RandoBuilder.NeedsBuild(where, seed), "not built yet");
        var seen = new List<OperationProgress>();
        var clock = System.Diagnostics.Stopwatch.StartNew();
        RandoBuilder.BuildAsync(where, seed, new ListProgress(seen), CancellationToken.None).GetAwaiter().GetResult();
        Console.WriteLine($"      seed built in {clock.Elapsed.TotalSeconds:0}s; last: {seen.LastOrDefault()?.Detail}");
        Check(seed.IsBuilt && !RandoBuilder.NeedsBuild(where, seed), "the seed's game is built and current");
        Check(Directory.Exists(Path.Combine(seed.Folder, "assets")) && Directory.Exists(Path.Combine(seed.Folder, "mods", "preloaded", "packages")), "its runtime files are beside it");
        Check(!File.Exists(Path.Combine(pack, SetupPack.BuildFolder, "rom_identity.txt")), "the original game's build\\ is untouched");
        Check(File.ReadAllText(Path.Combine(seed.Folder, GameAdapter.RomConfigFile)).Trim() == seed.RomPath, "rom.cfg names the seed ROM");
        Check(RandoBuilder.Create(where, rom, "1A2B3C4D", "OIwwGolut0gJ", "", new Dictionary<string, string>(), race: false).Id == seed.Id, "the same seed again is the same folder");
        var race = RandoBuilder.Create(where, rom, "1A2B3C4D", "OIwwGolut0gJ", "", new Dictionary<string, string>(), race: true);
        Check(race.Id != seed.Id && race.Race && !RandoSeed.Load(seed.Folder)!.Race, "a race game of the seed is its own folder; the casual one is unchanged");
        Check(RandoBuilder.NeedsBuild(where, race) && !RandoBuilder.NeedsBuild(where, seed), "only the built one is ready");
        RandoBuilder.Delete(race);

        // Play, headless: SDL's dummy drivers are inherited by the game, which is closed again after a few seconds.
        var mainState = ModCatalog.StatePath(pack);
        var before = File.Exists(mainState) ? File.ReadAllText(mainState) : null;
        Environment.SetEnvironmentVariable("SDL_VIDEODRIVER", "dummy");
        Environment.SetEnvironmentVariable("SDL_AUDIODRIVER", "dummy");
        try
        {
            seed = RandoSeed.Load(seed.Folder)!;
            using var game = RandoBuilder.Play(where, seed, pack);
            Check(!game.WaitForExit(6000), "the seed's game keeps running (it did not fail to start)");
            Check(Throws(() => RandoBuilder.Play(where, seed, pack).Dispose()), "a second Play of a running seed is refused");
            Check(Throws(() => RandoBuilder.Delete(seed)), "a running seed cannot be deleted");
            game.Kill(true);
            game.WaitForExit(10000);
        }
        finally
        {
            Environment.SetEnvironmentVariable("SDL_VIDEODRIVER", null);
            Environment.SetEnvironmentVariable("SDL_AUDIODRIVER", null);
        }
        var seedState = File.ReadAllText(ModCatalog.StatePath(seed.Folder));
        Check(!SeedRules.IsOn(seedState, "ffmq.fixes", "life_undead") && !SeedRules.IsOn(seedState, "ffmq.fixes", "pazuzu_floor6"), "Play wrote the seed's mod state with the clashing fixes off");
        Equal(before, File.Exists(mainState) ? File.ReadAllText(mainState) : null, "the main game's mod state is untouched");
        Check(RandoSeed.Load(seed.Folder)!.LastPlayed is not null, "last played is recorded");
    }

    private sealed class ListProgress : IProgress<OperationProgress>
    {
        private readonly List<OperationProgress> seen;
        public ListProgress(List<OperationProgress> seen) => this.seen = seen;
        public void Report(OperationProgress value) { lock (seen) seen.Add(value); }
    }

    private static bool Throws(Action action) { try { action(); return false; } catch (Exception) { return true; } }

    internal sealed class SkipException : Exception { public SkipException(string m) : base(m) { } }
}
