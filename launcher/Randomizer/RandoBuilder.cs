using System.Diagnostics;
using System.Security.Cryptography;
using System.Text;
using Companion.Launcher.Core;

/// <summary>
/// Turns a seed ROM into a game to play, inside a release folder (the pack):
///
///   seeds\&lt;id&gt;\        seed.json, rom.sfc, spoiler.txt, and the game built for this seed with its own saves
///   build-rando\         one shared build tree for every seed (cfg\, gen\, mods\, build\), rebuilt per seed
///
/// The build is the pack's own setup program (--companion-build) with the variant settings it reads from the
/// environment (snesrecomp host/snesrecomp_codegen_host.c, companion_build_variant): the seed's ROM identity, a copy
/// of recomp\ with recomp\randomizer\overlay.txt applied, and CMake values that build a randomizer seed (no
/// RetroAchievements; seed-incompatible options off). The original game in build\ is never touched.
/// </summary>
public static class RandoBuilder
{
    public const string SeedsFolder = "seeds", TreeFolder = "build-rando";

    /// <summary>What a seed's game needs beside its exe, copied out of the shared build tree.</summary>
    private static readonly string[] RuntimeFolders = { "assets", "mods", "shared-cores" };
    private static readonly string[] RuntimeFiles = { GameProcess.ExeName, "snesrecomp-profile-Release.json", SetupPack.Marker };

    /// <summary>The settings files a seed takes from the original game when they are newer (never saves).</summary>
    private static readonly string[] SharedSettings = { "config.ini", "keybinds.ini", "widescreen.txt" };

    /// <summary>The release folder a game folder belongs to, or a reason seeds cannot be made there.</summary>
    public static string Pack(string gameFolder, out string? problem)
    {
        problem = null;
        var pack = SetupPack.Find(gameFolder);
        if (pack is null)
        {
            problem = "Randomizer seeds are built by the release's setup program. Open the Companion from the folder you unzipped the release into (it has a setup folder and SOURCE_REVISIONS).";
            return "";
        }
        if (!Directory.Exists(Path.Combine(pack, "recomp", "randomizer")))
            problem = "This release has no randomizer files (recomp\\randomizer). Update the game, or extract the release again.";
        else if (!Path.GetFullPath(pack).All(c => c < 128))
            problem = "This folder's path has non-English characters, which the build tools cannot take for seeds. Move the whole game folder somewhere such as C:\\Games\\FFMQ; your saves move with it.";
        return pack;
    }

    public static string SeedsRoot(string pack) => Path.Combine(pack, SeedsFolder);

    // ---------------------------------------------------------------- making a seed

    /// <summary>Makes the seed ROM and its folder (no build yet). An existing seed with the same ROM is returned as it is.</summary>
    public static RandoSeed Create(string pack, string inputRomPath, string seed, string flags, string preset,
        IReadOnlyDictionary<string, string> cosmetics, bool race)
    {
        seed = RandoLink.Normalize(seed);
        flags = RandoGenerator.Canonical(flags);
        var id = RandoSeed.MakeId(RandoGenerator.Version, seed, flags, cosmetics, race);
        var folder = Path.Combine(SeedsRoot(pack), id);
        if (RandoSeed.Load(folder) is { } existing && File.Exists(existing.RomPath)) return existing;
        var input = RandoGenerator.ReadInputRom(inputRomPath);
        var result = RandoGenerator.Generate(input, seed, flags, cosmetics);
        if (result.Flags != flags) throw new InvalidDataException("The randomizer read the flags as " + result.Flags + ", not " + flags + ".");
        Directory.CreateDirectory(folder);
        File.WriteAllBytes(Path.Combine(folder, RandoSeed.RomFile), result.Rom);
        // A seed made with "Disable spoilers" has an empty log, as on the website.
        if (result.Spoiler.Length > 0) File.WriteAllText(Path.Combine(folder, RandoSeed.SpoilerFile), result.Spoiler, new UTF8Encoding(false));
        if (result.GameInfo.Length > 0) File.WriteAllText(Path.Combine(folder, RandoSeed.GameInfoFile), result.GameInfo, new UTF8Encoding(false));
        var info = new RandoSeed
        {
            Folder = folder,
            RandomizerVersion = RandoGenerator.Version,
            RandomizerCommit = RandoGenerator.Commit,
            Seed = seed,
            Flags = flags,
            Preset = preset,
            Cosmetics = new Dictionary<string, string>(cosmetics),
            Hash = result.Hash,
            RomSha256 = Convert.ToHexString(SHA256.HashData(result.Rom)).ToLowerInvariant(),
            RomSha1 = Convert.ToHexString(SHA1.HashData(result.Rom)).ToLowerInvariant(),
            RomMd5 = Convert.ToHexString(MD5.HashData(result.Rom)).ToLowerInvariant(),
            RomCrc32 = Crc32(result.Rom),
            Race = race,
            Created = DateTime.Now,
        };
        info.Save();
        return info;
    }

    // ---------------------------------------------------------------- building its game

    /// <summary>Builds the seed's game (about a minute the first time, less after) and copies it into the seed's folder.</summary>
    public static async Task BuildAsync(string pack, RandoSeed seed, IProgress<OperationProgress>? progress, CancellationToken cancellationToken)
    {
        if (!File.Exists(seed.RomPath)) throw new InvalidOperationException("This seed's ROM (" + seed.RomPath + ") is missing. Delete the seed and make it again.");
        var rom = File.ReadAllBytes(seed.RomPath);
        if (!Convert.ToHexString(SHA256.HashData(rom)).Equals(seed.RomSha256, StringComparison.OrdinalIgnoreCase))
            throw new InvalidOperationException("This seed's ROM was changed since it was made. Delete the seed and make it again.");
        if (GameProcess.IsRunning(seed.Folder)) throw new InvalidOperationException("Close this seed's game first.");
        if (!CanBuild(seed))
            throw new InvalidOperationException("This seed was made with randomizer " + seed.RandomizerVersion + ", and this Companion builds " + RandoGenerator.Version
                + " seeds. " + (seed.IsBuilt ? "Its game still plays as it was built." : "Make the seed again to play it with " + RandoGenerator.Version + "."));
        var tree = Path.Combine(pack, TreeFolder);
        Directory.CreateDirectory(tree);
        progress?.Report(new("Preparing the seed's build…", 0));

        // Generate reads identity_file = "rom_identity.txt" from generate.toml, relative to the cfg folder's parent,
        // and it may not leave that folder: so the identity sits at build-rando\rom_identity.txt.
        var identity = Path.Combine(tree, "rom_identity.txt");
        File.WriteAllText(identity, Identity(seed), new UTF8Encoding(false));
        var cfg = Path.Combine(tree, "cfg");
        WriteCfg(Path.Combine(pack, "recomp"), cfg);
        var mods = Path.Combine(tree, "mods", "preloaded");
        WriteMods(Path.Combine(pack, "mods", "preloaded"), mods, seed.RomSha256);
        var gen = Path.Combine(tree, "gen");
        var build = Path.Combine(tree, "build");
        var variant = new Dictionary<string, string>
        {
            ["SNESRECOMP_ROM_IDENTITY_FILE"] = identity,
            ["SNESRECOMP_CFG_DIR"] = cfg,
            ["SNESRECOMP_GEN_DIR"] = gen,
            ["SNESRECOMP_CMAKE_ARGS"] = string.Join(";",
                "-DFFMQ_ROM_IDENTITY=" + Slash(identity),
                "-DFFMQ_GEN_DIR=" + Slash(gen),
                "-DFFMQ_MOD_CATALOG=" + Slash(mods),
                "-DFFMQ_RANDOMIZER=ON",
                "-DSNESRECOMP_DISABLE_RETROACHIEVEMENTS=ON"),
        };
        // Old generated code of another seed must never be built into this one.
        TryDeleteFolder(gen);
        TryDelete(Path.Combine(build, GameProcess.ExeName));
        await SetupPack.BuildAsync(pack, seed.RomPath, progress, cancellationToken, variant, build).ConfigureAwait(false);

        progress?.Report(new("Copying the seed's game…", 0.99));
        // Until the copy has finished, the seed must not look built: the exe and the build marker go first and
        // come back last, so an interrupted copy shows "not built" and Play builds again.
        TryDelete(Path.Combine(seed.Folder, SetupPack.Marker));
        TryDelete(seed.ExePath);
        if (File.Exists(seed.ExePath)) throw new InvalidOperationException("Close this seed's game first.");
        foreach (var name in RuntimeFolders)
        {
            var source = Path.Combine(build, name);
            if (!Directory.Exists(source)) continue;
            var target = Path.Combine(seed.Folder, name);
            if (name == "mods") { TryDeleteFolder(Path.Combine(target, "preloaded", "packages")); }
            else TryDeleteFolder(target);
            CopyFolder(source, target, skip: name == "mods" ? "state.toml" : null);
        }
        Directory.CreateDirectory(Path.Combine(seed.Folder, "saves"));
        // The seed's game reads its ROM from beside itself.
        File.WriteAllText(Path.Combine(seed.Folder, GameAdapter.RomConfigFile), seed.RomPath + Environment.NewLine);
        foreach (var name in RuntimeFiles.Where(n => n != GameProcess.ExeName && n != SetupPack.Marker).Append(GameProcess.ExeName).Append(SetupPack.Marker))
            if (File.Exists(Path.Combine(build, name))) File.Copy(Path.Combine(build, name), Path.Combine(seed.Folder, name), true);
        seed.BuiltWith = System.Reflection.CustomAttributeExtensions.GetCustomAttribute<System.Reflection.AssemblyInformationalVersionAttribute>(typeof(RandoBuilder).Assembly)?.InformationalVersion ?? "";
        seed.Save();
    }

    /// <summary>A seed has to be built again after a game update (its SOURCE_REVISIONS differs from the pack's).</summary>
    public static bool NeedsBuild(string pack, RandoSeed seed)
    {
        if (!seed.IsBuilt) return true;
        // Built with another randomizer version: this Companion cannot build it again, so its game plays as it is.
        if (!CanBuild(seed)) return false;
        try
        {
            var mine = Path.Combine(seed.Folder, SetupPack.Marker);
            return !File.Exists(mine) || !File.ReadAllBytes(Path.Combine(pack, SetupPack.Marker)).AsSpan().SequenceEqual(File.ReadAllBytes(mine));
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return true; }
    }

    /// <summary>Only seeds of this Companion's randomizer version can be built (the overlay is checked for that version).</summary>
    public static bool CanBuild(RandoSeed seed) => seed.RandomizerVersion == RandoGenerator.Version;

    /// <summary>The identity file the seed's build verifies the seed ROM against (rom_identity.txt format).</summary>
    public static string Identity(RandoSeed seed) => string.Join("\n",
        "# A randomizer seed made by the Companion (launcher/Randomizer). Written before every seed build.",
        "display_name    = Final Fantasy Mystic Quest Randomizer seed " + seed.Hash,
        "rom_file        = " + RandoSeed.RomFile,
        "expected_crc32  = " + seed.RomCrc32,
        "expected_md5    = " + seed.RomMd5,
        "expected_sha1   = " + seed.RomSha1,
        "expected_sha256 = " + seed.RomSha256,
        "rom_size        = 1048576",
        "mapping         = lorom",
        "region          = USA",
        "game_id         = finalfantasymysticquest-usa",
        "");

    /// <summary>
    /// recomp\ with recomp\randomizer\overlay.txt applied: every line a rule names is commented out. A rule that
    /// matches nothing, or an overlay for another randomizer version, stops the build (the cfgs moved on).
    /// </summary>
    public static void WriteCfg(string recomp, string target)
    {
        var overlay = File.ReadAllLines(Path.Combine(recomp, "randomizer", "overlay.txt"));
        string? version = null;
        var rules = new List<(string File, string[] Tokens, int Line)>();
        for (var i = 0; i < overlay.Length; i++)
        {
            var words = overlay[i].Split('#')[0].Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
            if (words.Length == 0) continue;
            if (words[0] == "randomizer" && words.Length == 2) version = words[1];
            else if (words[0] == "drop" && words.Length >= 3) rules.Add((words[1], words[2..], i + 1));
            else throw new InvalidDataException("recomp\\randomizer\\overlay.txt line " + (i + 1) + " is not understood.");
        }
        if (version != RandoGenerator.Version)
            throw new InvalidDataException("recomp\\randomizer\\overlay.txt is for randomizer " + version + ", but this Companion makes " + RandoGenerator.Version + " seeds. Extract the release again.");
        TryDeleteFolder(target);
        Directory.CreateDirectory(target);
        var used = new HashSet<int>();
        foreach (var path in Directory.EnumerateFiles(recomp))
        {
            var name = Path.GetFileName(path);
            var text = File.ReadAllText(path);
            var newline = text.Contains("\r\n", StringComparison.Ordinal) ? "\r\n" : "\n";
            var lines = text.Replace("\r\n", "\n").Split('\n');
            for (var i = 0; i < lines.Length; i++)
            {
                var words = lines[i].Split('#')[0].Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
                foreach (var rule in rules)
                    if (rule.File == name && words.Length >= rule.Tokens.Length && words.Take(rule.Tokens.Length).SequenceEqual(rule.Tokens))
                    {
                        lines[i] = "# randomizer overlay: " + lines[i];
                        used.Add(rule.Line);
                        break;
                    }
            }
            File.WriteAllText(Path.Combine(target, name), string.Join(newline, lines), new UTF8Encoding(false));
        }
        var unused = rules.Where(rule => !used.Contains(rule.Line)).ToList();
        if (unused.Count > 0)
            throw new InvalidDataException("recomp\\randomizer\\overlay.txt line " + unused[0].Line + " (" + unused[0].File + " " + string.Join(" ", unused[0].Tokens) + ") matches nothing. Extract the release again.");
    }

    /// <summary>The game's mod packages, targeted at the seed ROM instead of the original (the plan checks rom_sha256).</summary>
    public static void WriteMods(string source, string target, string seedSha256)
    {
        TryDeleteFolder(target);
        var packages = Path.Combine(source, "packages");
        if (!Directory.Exists(packages)) { Directory.CreateDirectory(target); return; }
        CopyFolder(packages, Path.Combine(target, "packages"), skip: null);
        foreach (var manifest in Directory.EnumerateFiles(Path.Combine(target, "packages"), "manifest.toml", SearchOption.AllDirectories))
        {
            var lines = File.ReadAllLines(manifest);
            for (var i = 0; i < lines.Length; i++)
                if (lines[i].TrimStart().StartsWith("rom_sha256", StringComparison.Ordinal))
                    lines[i] = "rom_sha256 = \"" + seedSha256 + "\"";
            File.WriteAllText(manifest, string.Join("\n", lines) + "\n", new UTF8Encoding(false));
        }
    }

    // ---------------------------------------------------------------- playing it

    /// <summary>
    /// Brings the seed's settings up to date with the original game's (display, controls, widescreen when they are
    /// newer there; mods with SeedRules applied) and starts it. Saves are the seed's own.
    /// </summary>
    public static Process Play(string pack, RandoSeed seed, string mainFolder)
    {
        if (!seed.IsBuilt) throw new InvalidOperationException("Build this seed first.");
        if (GameProcess.IsRunning(seed.Folder)) throw new InvalidOperationException("This seed is already running.");
        foreach (var name in SharedSettings)
        {
            var from = Path.Combine(mainFolder, name);
            var to = Path.Combine(seed.Folder, name);
            try
            {
                if (File.Exists(from) && (!File.Exists(to) || File.GetLastWriteTimeUtc(from) > File.GetLastWriteTimeUtc(to)))
                    File.Copy(from, to, true);
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        }
        var mainState = File.Exists(ModCatalog.StatePath(mainFolder)) ? File.ReadAllText(ModCatalog.StatePath(mainFolder)) : null;
        var statePath = ModCatalog.StatePath(seed.Folder);
        Directory.CreateDirectory(Path.GetDirectoryName(statePath)!);
        File.WriteAllText(statePath, SeedRules.SeedState(mainState, seed.Race), new UTF8Encoding(false));
        var info = new ProcessStartInfo(seed.ExePath) { WorkingDirectory = seed.Folder, UseShellExecute = false };
        info.ArgumentList.Add("--no-launcher");
        info.ArgumentList.Add("--rom");
        info.ArgumentList.Add(seed.RomPath);
        // Music packs: the tracks stay in the original game's music folder; the randomizer's own MSU-1 driver
        // plays them when Replacement music is on.
        info.Environment.Remove("SNESRECOMP_MSU1");
        var music = Path.Combine(mainFolder, "music");
        if (SeedRules.IsOn(mainState, "ffmq.music", "tracks") && Directory.Exists(music) && Directory.EnumerateFiles(music, "*.pcm").Any())
            info.Environment["SNESRECOMP_MSU1"] = music;
        var process = Process.Start(info) ?? throw new InvalidOperationException("The seed's game did not start.");
        seed.LastPlayed = DateTime.Now;
        seed.Save();
        return process;
    }

    /// <summary>Deletes a seed's folder: its ROM, spoiler log, game and saves.</summary>
    public static void Delete(RandoSeed seed)
    {
        if (GameProcess.IsRunning(seed.Folder)) throw new InvalidOperationException("Close this seed's game first.");
        if (!File.Exists(Path.Combine(seed.Folder, RandoSeed.FileName))) throw new InvalidOperationException("That folder is not a seed.");
        Directory.Delete(seed.Folder, true);
    }

    public static long Size(RandoSeed seed)
    {
        try { return Directory.EnumerateFiles(seed.Folder, "*", SearchOption.AllDirectories).Sum(f => new FileInfo(f).Length); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return 0; }
    }

    // ---------------------------------------------------------------- helpers

    private static string Slash(string path) => path.Replace('\\', '/');

    private static string Crc32(byte[] data)
    {
        uint crc = 0xFFFFFFFF;
        foreach (var b in data)
        {
            crc ^= b;
            for (var k = 0; k < 8; k++) crc = (crc >> 1) ^ (0xEDB88320u & (uint)-(int)(crc & 1));
        }
        return (~crc).ToString("x8");
    }

    private static void CopyFolder(string source, string target, string? skip)
    {
        Directory.CreateDirectory(target);
        foreach (var file in Directory.EnumerateFiles(source))
            if (skip is null || !Path.GetFileName(file).Equals(skip, StringComparison.OrdinalIgnoreCase))
                File.Copy(file, Path.Combine(target, Path.GetFileName(file)), true);
        foreach (var folder in Directory.EnumerateDirectories(source))
            CopyFolder(folder, Path.Combine(target, Path.GetFileName(folder)), skip);
    }

    private static void TryDelete(string path) { try { if (File.Exists(path)) File.Delete(path); } catch (Exception error) when (error is IOException or UnauthorizedAccessException) { } }
    private static void TryDeleteFolder(string path) { if (Directory.Exists(path)) Directory.Delete(path, true); }
}
