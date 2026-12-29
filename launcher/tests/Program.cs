using System.Globalization;
using System.Net;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;
using Companion.Launcher.Core;
using Companion.Launcher.Input;
using Companion.Launcher.RetroAchievements;
using Companion.Launcher.Windows;

/// <summary>
/// The launcher's tests. Everything happens in a fresh temporary folder: a stand-in game folder (an empty file named
/// like the game's exe), the repo's own mod manifests copied in, and synthetic packages. No window is shown, no sound
/// plays, no controller is opened (the SDK's simulated backend stands in), and RetroAchievements is a fake server.
///
/// Optional extras:
///   FFMQ_TEST_ROMS=DIR        a folder holding the player's own Rev 1 and v1.0 ROMs, only read: checks both are told apart
///   FFMQ_TEST_GAME_COPY=DIR   a COPY of an installed game folder: reads it the way the launcher does, and applies a
///                             change to it (so never point this at the real install)
/// </summary>
internal static class Program
{
    private static int failures, passes;
    private static readonly string Repo = FindRepo();
    private static readonly string Scratch = Path.Combine(Path.GetTempPath(), "ffmq-launcher-tests-" + Guid.NewGuid().ToString("N")[..8]);

    [STAThread]
    private static int Main()
    {
        Directory.CreateDirectory(Scratch);
        try
        {
            Test("AchievementRules mirrors kFfmqRaRules in src/ffmq_ra.c", RulesMirrorGame);
            Test("RomCheck mirrors rom_identity.txt", RomConstantsMirrorRepo);
            Test("the repo's mod manifests all load", RepoManifestsLoad);
            Test("a new package shows up with no launcher change; .cheats go to Cheats", NewPackagesAppear);
            Test("config.ini: only changed keys are written; comments, unknown keys, maps, BOM, CRLF stay", ConfigRoundTrip);
            Test("widescreen.txt holds the widescreen shape", WidescreenShape);
            Test("run_button.txt holds the hold-to-run button; no file is R2", RunButton);
            Test("no config.ini yet: game settings are refused, launcher settings still save", MissingConfigRefused);
            Test("a file changed outside the launcher is a conflict, and nothing is written", StaleConflict);
            Test("a failed write puts the earlier files back", CommitRollsBack);
            Test("state.toml: features and settings are written the runner's way; other lines stay", StateEdits);
            Test("mod rules: requires, step grid, rival plugins", ModValidation);
            Test("RetroAchievements: blocking features are named, the rest are not", AchievementBlocking);
            Test("ROM check: missing, wrong and unreadable files are refused with plain words", RomRefusals);
            Test("game folder: found beside the launcher or above it, saved one wins while it holds the game", GameFolderDiscovery);
            Test("controllers: imported from config.ini and written back to Controls and the deadzone only", Controllers);
            Test("RetroAchievements sign-in writes retroachievements.token beside the game (fake server)", SignIn);
            Test("music tools import a pack, refuse one without tracks, and put the original music back", MusicTools);
            Test("Import Music Pack.cmd's script: the music folder itself, or a pack without music, loses no track", MusicScript);
            Test("hidden launcher window builds every page (never shown)", HiddenWindow);
            Test("updater: feed, verification, in-place install, rollback, refusals (Gaia's suite)", () => Task.Run(UpdateTests.RunAsync).GetAwaiter().GetResult());
            Test("release pack: Game setup builds it, again after an update; Play plays build\\; a developer folder is never a pack", SetupPackPlay);
            Test("real ROMs (FFMQ_TEST_ROMS)", RealRoms);
            Test("the real release zip updates an older copy in place (FFMQ_TEST_RELEASE_ZIP)", RealReleaseZip);
            Test("copy of an installed game (FFMQ_TEST_GAME_COPY)", InstalledCopy);
            Test("Game setup builds an unzipped release from a ROM, with no window (FFMQ_TEST_SETUP_PACK)", RealSetupBuild);
            Test("the build tools download, unpack and are found (FFMQ_TEST_TOOLCHAIN_DOWNLOAD)", ToolchainDownload);
            Test("randomizer window, flag editor and cosmetics build (never shown; FFMQ_TEST_SCREENSHOTS saves pictures)", RandoWindows);
            Test("randomizer window: a pasted seed rolls a weighted preset's flags, as a typed one does", PastedSeed);
            Test("randomizer: links, flag strings and seed file names are read like the website", RandoTests.Links);
            Test("randomizer: title hash, flags, presets (also on a Turkish Windows)", RandoTests.HashAndFlags);
            Test("randomizer: the cfg overlay applies to recomp\\ and refuses stale rules", () => RandoTests.Overlay(Repo, Scratch));
            Test("randomizer: seed mods target the seed ROM; conflicting mods are always off", () => RandoTests.Mods(Repo, Scratch));
            Test("one build per game folder: setup and seeds never overlap; updates wait", () => RandoTests.BuildLock(Scratch));
            Test("randomizer: seeds are the website's, byte for byte (FFMQ_TEST_ROMS)", RandoTests.RealSeeds);
            Test("randomizer: a seed's game builds beside the release, which stays untouched (FFMQ_TEST_SETUP_PACK)", () => RandoTests.RealSeedBuild(Scratch));
        }
        finally
        {
            try { Directory.Delete(Scratch, true); } catch (Exception) { }
        }
        Console.WriteLine($"{passes} passed, {failures} failed");
        return failures == 0 ? 0 : 1;
    }

    // ---------------------------------------------------------------- harness

    private static void Test(string name, Action body)
    {
        // FFMQ_TEST_ONLY=WORDS|WORDS: just the tests whose names hold one of them.
        if (Environment.GetEnvironmentVariable("FFMQ_TEST_ONLY") is { Length: > 0 } only && !only.Split('|').Any(words => name.Contains(words, StringComparison.OrdinalIgnoreCase))) return;
        try { body(); passes++; Console.WriteLine("ok    " + name); }
        catch (RandoTests.SkipException skip) { passes++; Console.WriteLine("skip  " + name + " (" + skip.Message + ")"); }
        catch (SkipException skip) { passes++; Console.WriteLine("skip  " + name + " (" + skip.Message + ")"); }
        catch (Exception error) { failures++; Console.WriteLine("FAIL  " + name + "\n      " + error.ToString().Replace("\n", "\n      ")); }
    }

    private sealed class SkipException : Exception { public SkipException(string message) : base(message) { } }

    private static void Check(bool condition, string what) { if (!condition) throw new Exception("expected: " + what); }
    private static void Equal<T>(T expected, T actual, string what)
    {
        if (!EqualityComparer<T>.Default.Equals(expected, actual)) throw new Exception($"{what}: expected [{expected}] but got [{actual}]");
    }
    private static T Throws<T>(Action body, string what) where T : Exception
    {
        try { body(); }
        catch (T error) { return error; }
        throw new Exception("expected " + typeof(T).Name + ": " + what);
    }

    private static string FindRepo()
    {
        for (var directory = new DirectoryInfo(AppContext.BaseDirectory); directory is not null; directory = directory.Parent)
            if (File.Exists(Path.Combine(directory.FullName, "rom_identity.txt")) && Directory.Exists(Path.Combine(directory.FullName, "launcher")))
                return directory.FullName;
        throw new InvalidOperationException("Run the tests from inside the FFMQ repository.");
    }

    private static string NewFolder(string name)
    {
        var folder = Path.Combine(Scratch, name + "-" + Guid.NewGuid().ToString("N")[..6]);
        Directory.CreateDirectory(folder);
        return folder;
    }

    /// <summary>A stand-in game folder: an empty file named like the exe, optionally config.ini and the repo's manifests.</summary>
    private static string MakeGame(string name, string? config = null, bool repoMods = true, bool crlf = true, bool bom = true)
    {
        var folder = NewFolder(name);
        File.WriteAllBytes(Path.Combine(folder, GameProcess.ExeName), Array.Empty<byte>());
        if (config is not null) File.WriteAllBytes(Path.Combine(folder, "config.ini"), Bytes(config, crlf, bom));
        if (repoMods) CopyTree(Path.Combine(Repo, "mods", "preloaded", "packages"), ModCatalog.PackagesRoot(folder));
        return folder;
    }

    private static byte[] Bytes(string text, bool crlf, bool bom)
    {
        var body = Encoding.UTF8.GetBytes(crlf ? text.Replace("\r\n", "\n").Replace("\n", "\r\n") : text);
        return bom ? new byte[] { 0xef, 0xbb, 0xbf }.Concat(body).ToArray() : body;
    }

    private static void CopyTree(string from, string to)
    {
        foreach (var directory in Directory.EnumerateDirectories(from, "*", SearchOption.AllDirectories))
            Directory.CreateDirectory(Path.Combine(to, Path.GetRelativePath(from, directory)));
        Directory.CreateDirectory(to);
        foreach (var file in Directory.EnumerateFiles(from, "*", SearchOption.AllDirectories))
            File.Copy(file, Path.Combine(to, Path.GetRelativePath(from, file)));
    }

    private static void WritePackage(string game, string id, string version, string manifest)
    {
        var directory = Path.Combine(ModCatalog.PackagesRoot(game), id, version);
        Directory.CreateDirectory(directory);
        File.WriteAllText(Path.Combine(directory, "manifest.toml"), manifest);
    }

    private static GameAdapter Adapter(string game, string? dataRoot = null) =>
        new(dataRoot ?? NewFolder("data"), game) { RaHttpHandler = new RefuseNetwork(), RaEndpoint = new Uri("http://127.0.0.1:9/dorequest.php") };

    /// <summary>Any RetroAchievements request in a test that should not make one fails it.</summary>
    private sealed class RefuseNetwork : HttpMessageHandler
    {
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken) =>
            throw new InvalidOperationException("A test tried to reach " + request.RequestUri);
    }

    private static Dictionary<string, JsonElement> Draft(SettingsSnapshot snapshot) => snapshot.Values.ToDictionary(pair => pair.Key, pair => pair.Value.Clone(), StringComparer.Ordinal);

    private static void Apply(GameAdapter adapter, Action<Dictionary<string, JsonElement>> change)
    {
        var snapshot = adapter.ReadSettings(GameAdapter.Original);
        var values = Draft(snapshot);
        change(values);
        adapter.ApplySettings(GameAdapter.Original, values, snapshot.Revision);
    }

    private static readonly string Config = ConfigText.Replace("\r\n", "\n") + "\n";   // the game ends its file with a newline
    private const string ConfigText = """
        # Final Fantasy Mystic Quest settings
        [General]
        Autosave = 0
        RunAhead = 1
        RetroAchievements = 1
        SomethingNew = keep me

        [Graphics]
        WindowScale = 3 # three times the SNES picture
        Fullscreen = 0
        Widescreen = 1
        DisplayAspect = 4:3
        LinearFiltering = false
        VSync = 1

        [Sound]
        EnableAudio = 1
        Volume = 80

        [KeyMap]
        Controls = Up, Down, Left, Right, Right Shift, Return, x, z, s, a, c, v

        [GamepadMap]
        Controls = DpadUp, DpadDown, DpadLeft, DpadRight, Back, Start, B, A, Y, X, Lb, Rb
        ControlsP2 = DpadUp, DpadDown, DpadLeft, DpadRight, Back, Start, B, A, Y, X, Lb, Rb
        GamepadDeadzone = 3277

        [Controller]
        DeadzoneP1 = 15
        DeadzoneP2 = 10
        """;

    // ---------------------------------------------------------------- tests

    private static void RulesMirrorGame()
    {
        var source = File.ReadAllText(Path.Combine(Repo, "src", "ffmq_ra.c"));
        var start = source.IndexOf("kFfmqRaRules[] = {", StringComparison.Ordinal);
        Check(start >= 0, "src/ffmq_ra.c defines kFfmqRaRules");
        var table = source[start..source.IndexOf("};", start, StringComparison.Ordinal)];
        var rows = Regex.Matches(table, "\\{\\s*\"([^\"]+)\"\\s*,\\s*\"([^\"]+)\"\\s*,\\s*([01])\\s*,\\s*(?:\"([^\"]*)\"|NULL)\\s*\\}")
            .Select(m => new AchievementRules.Rule(m.Groups[1].Value, m.Groups[2].Value, m.Groups[3].Value == "1", m.Groups[4].Success ? m.Groups[4].Value : null)).ToList();
        Check(rows.Count > 0, "rows were read from kFfmqRaRules");
        Equal(rows.Count, AchievementRules.Rules.Count, "row count");
        for (var i = 0; i < rows.Count; i++) Equal(rows[i], AchievementRules.Rules[i], "row " + i);
    }

    private static void RomConstantsMirrorRepo()
    {
        var identity = File.ReadAllLines(Path.Combine(Repo, "rom_identity.txt"))
            .Select(line => line.Split('#')[0]).Where(line => line.Contains('='))
            .ToDictionary(line => line.Split('=', 2)[0].Trim(), line => line.Split('=', 2)[1].Trim().Trim('"'));
        Equal(identity["rom_file"], RomCheck.FileName, "rom_file");
        Equal(identity["expected_sha256"], RomCheck.Rev1Sha256, "sha256");
        Equal(identity["expected_crc32"], RomCheck.Rev1Crc32, "crc32");
        Equal(identity["expected_md5"], RomCheck.Rev1Md5, "md5");
        Equal(long.Parse(identity["rom_size"], CultureInfo.InvariantCulture), RomCheck.Rev1Size, "rom_size");
        Check(File.ReadAllText(Path.Combine(Repo, "rom_identity.txt")).Contains("game " + RomCheck.RetroAchievementsGameId), "rom_identity.txt names RetroAchievements game 909");
    }

    private static void RepoManifestsLoad()
    {
        var game = MakeGame("manifests");
        var catalog = ModCatalog.Load(game);
        Equal(0, catalog.Warnings.Count, "warnings: " + string.Join("; ", catalog.Warnings));
        var installed = Directory.EnumerateDirectories(ModCatalog.PackagesRoot(game)).Count(directory => Directory.EnumerateDirectories(directory).Any());
        Equal(installed, catalog.Packages.Count, "every package with a version folder is listed");
        foreach (var package in catalog.Packages)
            foreach (var feature in package.Features)
            {
                var field = catalog.FeatureField(package.Id, feature.Id);
                Check(field is not null, $"{package.Id}/{feature.Id} has an on/off option");
                Equal(package.Page, field!.Option.Section, $"{package.Id}/{feature.Id} page");
                Equal(AchievementRules.Blocks(package.Id, feature.Id), field.Option.Help.Contains("Turns RetroAchievements off"), $"{package.Id}/{feature.Id} says whether it turns RetroAchievements off");
                foreach (var setting in feature.Settings)
                    Check(catalog.Fields.Any(f => f.Setting == setting && f.Option.Section == package.Page), $"{package.Id}/{feature.Id}/{setting.Id} has an option");
            }
        if (catalog.Packages.FirstOrDefault(p => p.Id == "ffmq.music") is { } music)
            Check(!catalog.FeatureField("ffmq.music", music.Features[0].Id)!.Option.Help.Contains("RetroAchievements off"), "Replacement music keeps RetroAchievements");
        // The adapter puts them all into its definition, after the game's own settings.
        var adapter = Adapter(game);
        foreach (var field in catalog.Fields) Check(adapter.Definition.Options.Any(option => option.Id == field.Option.Id), field.Option.Id + " is a launcher option");
    }

    private const string ExtraPackage = """
        format_version = 1
        id = "test.extra"
        version = "2.0.0"
        name = "Extra test pack"
        description = "Synthetic package for the launcher tests."

        [[target]]
        game_id = "finalfantasymysticquest-usa"

        [[feature]]
        id = "base"
        name = "Base feature"
        description = "Others need it."
        default_enabled = false

        [[feature]]
        id = "dependent"
        name = "Dependent feature"
        description = "Needs the base feature." # an inline comment
        requires = "test.extra/base"
        default_enabled = false

        [[option]]
        feature = "dependent"
        id = "level"
        label = "Level"
        description = "How much."
        type = "integer"
        default = 0
        min = 0
        max = 100
        step = 10

        [[option]]
        feature = "dependent"
        id = "mode"
        label = "Mode"
        type = "choice"
        default = "b"

        [[option.choice]]
        value = "a"
        label = "Mode A"

        [[option.choice]]
        value = "b"
        label = "Mode B"

        [[option]]
        feature = "dependent"
        id = "loud"
        label = "Loud # not a comment"
        type = "boolean"
        default = true

        [[feature]]
        id = "rival1"
        name = "Rival one"
        description = "One way."

        [[plugin]]
        feature = "rival1"
        id = "test.shared"

        [[feature]]
        id = "rival2"
        name = "Rival two"
        description = "The other way."

        [[plugin]]
        feature = "rival2"
        id = "test.shared"
        """;

    private const string ExtraCheats = """
        format_version = 1
        id = "test.cheats"
        version = "1.0.0"
        name = "More cheats"
        description = "Synthetic cheats."

        [[feature]]
        id = "lots"
        name = "Lots of everything"
        description = "Synthetic."
        """;

    private static void NewPackagesAppear()
    {
        var game = MakeGame("newpack", Config);
        WritePackage(game, "test.extra", "1.0.0", ExtraPackage.Replace("version = \"2.0.0\"", "version = \"1.0.0\""));
        WritePackage(game, "test.extra", "2.0.0", ExtraPackage);
        WritePackage(game, "test.cheats", "1.0.0", ExtraCheats);
        var adapter = Adapter(game);
        var options = adapter.Definition.Options.ToDictionary(option => option.Id);
        Check(options.ContainsKey("mod.test.extra.dependent"), "test.extra/dependent appears");
        Equal("Mods", options["mod.test.extra.dependent"].Section, "test.extra goes on Mods");
        Equal(OptionKind.Integer, options["mod.test.extra.dependent.set.level"].Kind, "integer setting");
        Equal(100, options["mod.test.extra.dependent.set.level"].Maximum, "integer maximum");
        Equal<int?>(10, options["mod.test.extra.dependent.set.level"].Step, "the arrows move by the manifest's step");
        Equal("b", options["mod.test.extra.dependent.set.mode"].DefaultValue.GetString(), "choice default");
        Equal("Loud # not a comment", options["mod.test.extra.dependent.set.loud"].Label, "a # inside quotes is text");
        Equal("Needs the base feature.", adapter.Catalog.Packages.Single(p => p.Id == "test.extra").Features.Single(f => f.Id == "dependent").Description, "inline comment stripped");
        Equal("2.0.0", adapter.Catalog.Packages.Single(p => p.Id == "test.extra").Version, "the last version folder is used when state.toml names none");
        Equal("Cheats", options["mod.test.cheats.lots"].Section, "a .cheats package goes on Cheats");
        Check(options["mod.test.cheats.lots"].Help.Contains("Turns RetroAchievements off"), "a cheat says it turns RetroAchievements off");
        Check(options["mod.test.extra.base"].Help.Contains("Turns RetroAchievements off"), "an unlisted feature turns RetroAchievements off");
        Check(adapter.Definition.Description.Contains("mod packages"), "the description counts packages");

        // The version state.toml names is the one used.
        Directory.CreateDirectory(Path.GetDirectoryName(ModCatalog.StatePath(game))!);
        File.WriteAllText(ModCatalog.StatePath(game), "format_version = 1\n\n[[package]]\nid = \"test.extra\"\nversion = \"1.0.0\"\n");
        Equal("1.0.0", ModCatalog.Load(game).Packages.Single(p => p.Id == "test.extra").Version, "state.toml's version wins");

        // A broken package is left out and named; the rest still load.
        WritePackage(game, "test.broken", "1.0.0", "id = \"test.broken\"\nversion = \"1.0.0\"\n[[mystery]]\n");
        var catalog = ModCatalog.Load(game);
        Check(catalog.Warnings.Any(w => w.Contains("test.broken")), "the broken package is named");
        Check(catalog.Packages.Any(p => p.Id == "test.extra"), "the others still load");
    }

    private static void ConfigRoundTrip()
    {
        var game = MakeGame("config", Config);
        var before = File.ReadAllBytes(Path.Combine(game, "config.ini"));
        var adapter = Adapter(game);
        var snapshot = adapter.ReadSettings(GameAdapter.Original);
        Equal(3, snapshot.Values["video.scale"].GetInt32(), "WindowScale with an inline comment");
        Equal(true, snapshot.Values["video.widescreen"].GetBoolean(), "Widescreen");
        Equal(80, snapshot.Values["audio.volume"].GetInt32(), "Volume");
        Equal(1, snapshot.Values["video.runahead"].GetInt32(), "RunAhead");
        Equal(true, snapshot.Values[NativeConfig.RetroAchievementsId].GetBoolean(), "RetroAchievements");
        Equal("fit", snapshot.Values[NativeConfig.WidescreenShapeId].GetString(), "no widescreen.txt reads as Fit");

        Apply(adapter, values =>
        {
            values["video.scale"] = OptionValue.From(4);
            values[NativeConfig.RetroAchievementsId] = OptionValue.From(false);
            values["video.smooth"] = OptionValue.From(true);
        });
        var expected = Bytes(Config.Replace("WindowScale = 3 # three", "WindowScale = 4 # three").Replace("RetroAchievements = 1", "RetroAchievements = 0")
            .Replace("LinearFiltering = false", "LinearFiltering = true"), crlf: true, bom: true);
        var after = File.ReadAllBytes(Path.Combine(game, "config.ini"));
        Check(after.SequenceEqual(expected), "only the three changed values differ:\n" + Encoding.UTF8.GetString(after));
        Check(!File.Exists(Path.Combine(game, "widescreen.txt")), "widescreen.txt is not created when the shape did not change");
        Check(!File.Exists(Path.Combine(adapter.ProfileDirectory(GameAdapter.Original), "settings.json")), "the launcher's settings.json is not written for game settings");
        var rom = Path.Combine(Scratch, "picked.sfc");
        Apply(adapter, values => values[GameAdapter.RomId] = OptionValue.From(rom));
        var json = File.ReadAllText(Path.Combine(adapter.ProfileDirectory(GameAdapter.Original), "settings.json"));
        Check(json.Contains("rom.path") && !json.Contains("video.") && !json.Contains("mod.") && !json.Contains("retroachievements"),
            "settings.json holds only what was chosen for the launcher: " + json);
        expected = File.ReadAllBytes(Path.Combine(game, "config.ini"));

        // Reading again gives what was applied, and applying nothing changes nothing.
        var again = adapter.ReadSettings(GameAdapter.Original);
        Equal(4, again.Values["video.scale"].GetInt32(), "re-read WindowScale");
        Equal(false, again.Values[NativeConfig.RetroAchievementsId].GetBoolean(), "re-read RetroAchievements");
        Apply(adapter, _ => { });
        Check(File.ReadAllBytes(Path.Combine(game, "config.ini")).SequenceEqual(expected), "an empty Apply leaves config.ini alone");

        // Plain LF, no BOM, true/false spelling kept.
        var plain = MakeGame("config-lf", "[Graphics]\nLinearFiltering = true\nWindowScale=2\n", repoMods: false, crlf: false, bom: false);
        Apply(Adapter(plain), values => { values["video.smooth"] = OptionValue.From(false); values["video.scale"] = OptionValue.From(5); values["audio.volume"] = OptionValue.From(55); });
        Equal("[Graphics]\nLinearFiltering = false\nWindowScale=5\n\n[Sound]\nVolume=55\n", File.ReadAllText(Path.Combine(plain, "config.ini")), "LF file, missing section added");
    }

    private static void WidescreenShape()
    {
        var game = MakeGame("shape", Config, repoMods: false);
        File.WriteAllText(Path.Combine(game, "widescreen.txt"), "21:9 # set by hand\n");
        var adapter = Adapter(game);
        Equal("21:9", adapter.ReadSettings(GameAdapter.Original).Values[NativeConfig.WidescreenShapeId].GetString(), "first word of widescreen.txt");
        Apply(adapter, values => values[NativeConfig.WidescreenShapeId] = OptionValue.From("32:9"));
        Equal("32:9\n", File.ReadAllText(Path.Combine(game, "widescreen.txt")), "widescreen.txt");
        File.WriteAllText(Path.Combine(game, "widescreen.txt"), "nonsense");
        Equal("fit", adapter.ReadSettings(GameAdapter.Original).Values[NativeConfig.WidescreenShapeId].GetString(), "unknown word reads as Fit, as the game does");
    }

    private static void RunButton()
    {
        var game = MakeGame("runbutton", Config, repoMods: false);
        var adapter = Adapter(game);
        Equal("R2", adapter.ReadSettings(GameAdapter.Original).Values[NativeConfig.RunButtonId].GetString(), "no run_button.txt reads as R2, the game's default");
        File.WriteAllText(Path.Combine(game, "run_button.txt"), "y\n");
        Equal("Y", adapter.ReadSettings(GameAdapter.Original).Values[NativeConfig.RunButtonId].GetString(), "first word, any case");
        Apply(adapter, values => values[NativeConfig.RunButtonId] = OptionValue.From("SELECT"));
        Equal("SELECT\n", File.ReadAllText(Path.Combine(game, "run_button.txt")), "run_button.txt");
        File.WriteAllText(Path.Combine(game, "run_button.txt"), "nonsense");
        Equal("R2", adapter.ReadSettings(GameAdapter.Original).Values[NativeConfig.RunButtonId].GetString(), "unknown word reads as R2, as the game does");
    }

    private static void MissingConfigRefused()
    {
        var game = MakeGame("noconfig", repoMods: false);
        var adapter = Adapter(game);
        var error = Throws<InvalidOperationException>(() => Apply(adapter, values => values["video.scale"] = OptionValue.From(5)), "config.ini is missing");
        Check(error.Message.Contains("Start the game once"), "the refusal says what to do: " + error.Message);
        Check(!File.Exists(Path.Combine(game, "config.ini")), "config.ini is not created");
        var rom = Path.Combine(Scratch, "picked-noconfig.sfc");
        Apply(adapter, values => values[GameAdapter.RomId] = OptionValue.From(rom));
        Equal(rom, adapter.ReadSettings(GameAdapter.Original).Values[GameAdapter.RomId].GetString(), "launcher-only settings still save");
    }

    private static void StaleConflict()
    {
        var game = MakeGame("stale", Config, repoMods: false);
        var adapter = Adapter(game);
        var snapshot = adapter.ReadSettings(GameAdapter.Original);
        var outside = Config.Replace("Volume = 80", "Volume = 20");
        File.WriteAllBytes(Path.Combine(game, "config.ini"), Bytes(outside, true, true));
        var values = Draft(snapshot);
        values["video.scale"] = OptionValue.From(6);
        Throws<SettingsConflictException>(() => adapter.ApplySettings(GameAdapter.Original, values, snapshot.Revision), "a stale Apply");
        Check(File.ReadAllBytes(Path.Combine(game, "config.ini")).SequenceEqual(Bytes(outside, true, true)), "the outside change stays");
        Check(!File.Exists(Path.Combine(adapter.ProfileDirectory(GameAdapter.Original), "settings.json")), "nothing else was written");

        // state.toml counts too.
        var mods = MakeGame("stale-mods", Config);
        var modAdapter = Adapter(mods);
        var modSnapshot = modAdapter.ReadSettings(GameAdapter.Original);
        Directory.CreateDirectory(Path.GetDirectoryName(ModCatalog.StatePath(mods))!);
        File.WriteAllText(ModCatalog.StatePath(mods), "format_version = 1\n");
        Throws<SettingsConflictException>(() => modAdapter.ApplySettings(GameAdapter.Original, Draft(modSnapshot), modSnapshot.Revision), "state.toml changed");
    }

    private static void CommitRollsBack()
    {
        var folder = NewFolder("rollback");
        var a = Path.Combine(folder, "a.txt");
        File.WriteAllText(a, "old a");
        var b = Path.Combine(folder, "b.txt");
        var (aBytes, aRevision) = new NativeFileStore(a).Read();
        var edits = new[]
        {
            new FileEdit(a, aBytes, aRevision, Encoding.UTF8.GetBytes("new a")),
            new FileEdit(b, null, "missing", Encoding.UTF8.GetBytes("new b")),
            new FileEdit(Path.Combine(folder, "c.txt"), null, "stale-revision", Encoding.UTF8.GetBytes("new c")),
        };
        Throws<SettingsConflictException>(() => GameAdapter.Commit(edits, () => { }), "the third write is stale");
        Equal("old a", File.ReadAllText(a), "a is put back");
        Check(!File.Exists(b), "b, which did not exist, is removed again");
        Throws<IOException>(() => GameAdapter.Commit(edits.Take(2).ToArray(), () => throw new IOException("settings.json failed")), "the last step fails");
        Equal("old a", File.ReadAllText(a), "a is put back after the last step fails");
        Check(!File.Exists(b), "b is removed after the last step fails");
    }

    private static void StateEdits()
    {
        var game = MakeGame("state", Config);
        WritePackage(game, "test.extra", "2.0.0", ExtraPackage);
        const string state = "# written by the game\r\nformat_version = 1\r\n\r\n[[package]]\r\nid = \"ffmq.music\"\r\nversion = \"1.0.0\"\r\n\r\n" +
                             "[[feature]]\r\npackage_id = \"ffmq.music\"\r\nid = \"tracks\"\r\nenabled = true # imported\r\n\r\n" +
                             "[[resource]]\r\nid = \"something\"\r\npath = \"x\"\r\n";
        Directory.CreateDirectory(Path.GetDirectoryName(ModCatalog.StatePath(game))!);
        File.WriteAllText(ModCatalog.StatePath(game), state);
        var adapter = Adapter(game);
        var snapshot = adapter.ReadSettings(GameAdapter.Original);
        var music = adapter.Catalog.FeatureField("ffmq.music", "tracks")!;
        Equal(true, snapshot.Values[music.Option.Id].GetBoolean(), "music on from state.toml");
        Equal(false, snapshot.Values["mod.test.extra.dependent"].GetBoolean(), "unlisted feature: manifest default");

        Apply(adapter, values =>
        {
            values["mod.test.extra.base"] = OptionValue.From(true);
            values["mod.test.extra.dependent.set.level"] = OptionValue.From(30);   // its feature stays off
            values[music.Option.Id] = OptionValue.From(false);
        });
        var text = File.ReadAllText(ModCatalog.StatePath(game));
        Check(text.StartsWith("# written by the game\r\nformat_version = 1\r\n\r\n[[package]]\r\nid = \"ffmq.music\"", StringComparison.Ordinal), "the top is unchanged:\n" + text);
        Check(text.Contains("enabled = false # imported\r\n"), "music turned off in place, comment kept:\n" + text);
        Check(text.Contains("[[resource]]\r\nid = \"something\"\r\npath = \"x\"\r\n"), "the resource block is untouched");
        Check(text.Contains("[[package]]\r\nid = \"test.extra\"\r\nversion = \"2.0.0\"\r\n"), "test.extra is installed beside ffmq.music");
        Check(text.IndexOf("id = \"test.extra\"", StringComparison.Ordinal) < text.IndexOf("[[feature]]", StringComparison.Ordinal), "package entries come before features");
        Check(text.Contains("[[feature]]\r\npackage_id = \"test.extra\"\r\nid = \"base\"\r\nenabled = true\r\n"), "base on:\n" + text);
        Check(text.Contains("[[feature]]\r\npackage_id = \"test.extra\"\r\nid = \"dependent\"\r\nenabled = false\r\n\r\n[feature.values]\r\nlevel = \"30\"\r\n"), "a setting is written as a quoted string under its feature:\n" + text);
        Check(!Regex.IsMatch(text, "(?<!\r)\n"), "the file keeps CRLF");

        var reread = adapter.ReadSettings(GameAdapter.Original).Values;
        Equal(30, reread["mod.test.extra.dependent.set.level"].GetInt32(), "level re-read");
        Equal(true, reread["mod.test.extra.base"].GetBoolean(), "base re-read");
        Equal(false, reread[music.Option.Id].GetBoolean(), "music re-read");

        // A second change edits the same lines rather than adding new ones.
        Apply(adapter, values => values["mod.test.extra.dependent.set.level"] = OptionValue.From(40));
        var second = File.ReadAllText(ModCatalog.StatePath(game));
        Equal(1, Regex.Matches(second, "level = ").Count, "one level line");
        Check(second.Contains("level = \"40\""), "level updated");

        // A state.toml that does not exist yet is created.
        var fresh = MakeGame("state-new", Config);
        var freshAdapter = Adapter(fresh);
        var gold = freshAdapter.Catalog.Fields.FirstOrDefault(field => field.Package.IsCheats && field.Setting is { Type: "integer" });
        var anyFeature = freshAdapter.Catalog.Fields.First(field => field.Setting is null);
        Apply(freshAdapter, values => values[anyFeature.Option.Id] = OptionValue.From(!values[anyFeature.Option.Id].GetBoolean()));
        var created = File.ReadAllText(ModCatalog.StatePath(fresh));
        Check(created.StartsWith("format_version = 1\n\n[[package]]\nid = \"" + anyFeature.Package.Id + "\"", StringComparison.Ordinal), "new state.toml:\n" + created);
        if (gold is not null)
        {
            Apply(freshAdapter, values => values[gold.Option.Id] = OptionValue.From(77000));
            Equal(77000, freshAdapter.ReadSettings(GameAdapter.Original).Values[gold.Option.Id].GetInt32(), "a cheat's integer setting round-trips");
        }

        // The same feature listed twice is not guessed at.
        File.AppendAllText(ModCatalog.StatePath(fresh), "\n[[feature]]\npackage_id = \"" + anyFeature.Package.Id + "\"\nid = \"" + anyFeature.Feature.Id + "\"\nenabled = true\n");
        var duplicated = Adapter(fresh);
        duplicated.ReadSettings(GameAdapter.Original);
        Check(duplicated.ReadProblem?.Contains("more than once") == true, "the duplicate is reported: " + duplicated.ReadProblem);
        Check(duplicated.CheckReady(GameAdapter.Original, duplicated.ReadSettings(GameAdapter.Original).Values).Summary.Contains("more than once") ||
              !duplicated.CheckReady(GameAdapter.Original, duplicated.ReadSettings(GameAdapter.Original).Values).Ready, "Play shows it too");
        var stateBefore = File.ReadAllBytes(ModCatalog.StatePath(fresh));
        var refusal = Throws<InvalidOperationException>(() => Apply(duplicated, values => values[anyFeature.Option.Id] = OptionValue.From(!values[anyFeature.Option.Id].GetBoolean())), "no mod writes while state.toml is ambiguous");
        Check(refusal.Message.Contains("more than once"), refusal.Message);
        Check(File.ReadAllBytes(ModCatalog.StatePath(fresh)).SequenceEqual(stateBefore), "state.toml untouched");
        Apply(duplicated, values => values["video.scale"] = OptionValue.From(2));
        Check(File.ReadAllText(Path.Combine(fresh, "config.ini")).Contains("WindowScale = 2"), "Display settings still apply");
    }

    private static void ModValidation()
    {
        var game = MakeGame("validate", Config, repoMods: false);
        WritePackage(game, "test.extra", "2.0.0", ExtraPackage);
        var adapter = Adapter(game);
        var values = Draft(adapter.ReadSettings(GameAdapter.Original));
        Equal(0, adapter.ValidateCustom(GameAdapter.Original, values).Count, "defaults are valid");

        values["mod.test.extra.dependent"] = OptionValue.From(true);
        Check(adapter.ValidateCustom(GameAdapter.Original, values).Any(e => e.Contains("needs Base feature on")), "requires");
        values["mod.test.extra.base"] = OptionValue.From(true);
        Equal(0, adapter.ValidateCustom(GameAdapter.Original, values).Count, "requirement met");

        values["mod.test.extra.dependent.set.level"] = OptionValue.From(35);
        Check(adapter.ValidateCustom(GameAdapter.Original, values).Any(e => e.Contains("multiple of 10")), "step grid");
        values["mod.test.extra.dependent.set.level"] = OptionValue.From(40);

        values["mod.test.extra.rival1"] = OptionValue.From(true);
        values["mod.test.extra.rival2"] = OptionValue.From(true);
        Check(adapter.ValidateCustom(GameAdapter.Original, values).Any(e => e.Contains("cannot be on together")), "rivals");
        values["mod.test.extra.rival2"] = OptionValue.From(false);
        Equal(0, adapter.ValidateCustom(GameAdapter.Original, values).Count, "one rival");

        values[GameAdapter.FolderId] = OptionValue.From("relative\\folder");
        Check(adapter.ValidateCustom(GameAdapter.Original, values).Any(e => e.StartsWith("Game folder")), "the game folder must be a full path");
        var refused = Throws<SettingsValidationException>(() => adapter.ApplySettings(GameAdapter.Original, values, adapter.ReadSettings(GameAdapter.Original).Revision), "invalid Apply");
        Check(refused.Errors.Count > 0, "errors are listed");
    }

    private static void AchievementBlocking()
    {
        var game = MakeGame("ra-block", Config);
        WritePackage(game, "test.extra", "2.0.0", ExtraPackage);
        IRetroAchievementsGame adapter = Adapter(game);
        var values = Draft(((GameAdapter)adapter).ReadSettings(GameAdapter.Original));
        foreach (var field in ((GameAdapter)adapter).Catalog.Fields.Where(f => f.Setting is null)) values[field.Option.Id] = OptionValue.From(false);
        Equal<string?>(null, adapter.BlockedReason(GameAdapter.Original, values), "nothing on");
        if (((GameAdapter)adapter).Catalog.FeatureField("ffmq.music", "tracks") is { } music)
        {
            values[music.Option.Id] = OptionValue.From(true);
            Equal<string?>(null, adapter.BlockedReason(GameAdapter.Original, values), "replacement music keeps RetroAchievements");
        }
        if (((GameAdapter)adapter).Catalog.FeatureField("ffmq.cheats", "gold") is { } gold)
        {
            values[gold.Option.Id] = OptionValue.From(true);
            Check(adapter.BlockedReason(GameAdapter.Original, values)!.StartsWith("A cheat is on"), "a cheat blocks");
            values[gold.Option.Id] = OptionValue.From(false);
        }
        values["mod.test.extra.base"] = OptionValue.From(true);
        Check(adapter.BlockedReason(GameAdapter.Original, values)!.StartsWith("Base feature is on"), "an unlisted feature blocks, by name");
        if (((GameAdapter)adapter).Catalog.FeatureField("ffmq.gameplay", "rewards") is { } rewards)
        {
            values[rewards.Option.Id] = OptionValue.From(true);
            Check(adapter.BlockedReason(GameAdapter.Original, values)!.StartsWith("Battle rewards is on"), "listed rules come first, in table order");
        }
        var notes = (IOptionAvailability)adapter;
        if (((GameAdapter)adapter).Catalog.FeatureField("ffmq.gameplay", "difficulty") is { } difficulty && ((GameAdapter)adapter).Catalog.FeatureField("ffmq.gameplay", "enemy_hp") is { } enemyHp)
        {
            values[enemyHp.Option.Id] = OptionValue.From(true);
            Equal(0, notes.CheckOptions(GameAdapter.Original, values).Notes.Count, "Enemy HP alone needs no note");
            values[difficulty.Option.Id] = OptionValue.From(true);
            var both = notes.CheckOptions(GameAdapter.Original, values);
            Equal(2, both.Notes.Count, "both on: each says what it sets");
            Equal(0, both.Options.Count, "and neither is greyed out");
        }
        if (((GameAdapter)adapter).Catalog.Fields.SingleOrDefault(f => f.Package.Id == "ffmq.gameplay" && f.Feature.Id == "enemy_hp" && f.Setting is not null) is { } percent)
        {
            foreach (var field in ((GameAdapter)adapter).Catalog.Fields.Where(f => f.Setting is null)) values[field.Option.Id] = OptionValue.From(field.Feature.Id == "enemy_hp");
            values[percent.Option.Id] = OptionValue.From(percent.Option.DefaultValue.GetInt32() + percent.Option.Step!.Value);
            Equal(225, values[percent.Option.Id].GetInt32(), "one press moves Enemy HP by 25");
            Equal(0, ((GameAdapter)adapter).ValidateCustom(GameAdapter.Original, values).Count, "and is accepted");
        }
        Equal("retroachievements.enabled", adapter.EnabledOptionId, "the RetroAchievements switch is config.ini's");
        Equal(false, adapter.HardcoreSupported, "Casual only");
    }

    private static void RomRefusals()
    {
        Equal(RomCheck.Kind.Missing, RomCheck.Check("").Kind, "empty path");
        Equal(RomCheck.Kind.Missing, RomCheck.Check(Path.Combine(Scratch, "nope.sfc")).Kind, "no file");
        var fake = Path.Combine(NewFolder("roms"), "fake.sfc");
        File.WriteAllBytes(fake, new byte[524288]);
        var other = RomCheck.Check(fake);
        Equal(RomCheck.Kind.Other, other.Kind, "a file of the right size with other bytes");
        Check(other.Message.Contains("not the Final Fantasy Mystic Quest (USA) Rev 1 ROM"), other.Message);

        var game = MakeGame("rom-ready", Config, repoMods: false);
        var adapter = Adapter(game);
        var values = Draft(adapter.ReadSettings(GameAdapter.Original));
        Equal(Path.Combine(game, RomCheck.FileName), values[GameAdapter.RomId].GetString(), "the suggested ROM is the usual file name in the game folder");
        values[GameAdapter.RomId] = OptionValue.From(fake);
        var ready = adapter.CheckReady(GameAdapter.Original, values);
        Check(!ready.Ready && ready.Summary == other.Message, "not ready with a wrong ROM: " + ready.Summary);
        Throws<InvalidOperationException>(() => adapter.BuildLaunchPlan(GameAdapter.Original, values, false), "no launch with a wrong ROM");
        Equal<RaGameReference?>(null, ((IRetroAchievementsGame)adapter).GameFor(GameAdapter.Original, values), "no RetroAchievements set for a wrong ROM");
        values[GameAdapter.FolderId] = OptionValue.From(NewFolder("empty"));
        Check(adapter.CheckReady(GameAdapter.Original, values).Summary.StartsWith("Choose the game folder"), "a folder without the game");

        // rom.cfg is used when it names an existing file.
        File.WriteAllText(Path.Combine(game, "rom.cfg"), fake + "\n");
        Equal(fake, GameAdapter.DefaultRom(game), "rom.cfg's ROM is suggested when no Rev 1 is found");

        // The player keeps the ROM in the unzipped folder and moves that folder: rom.cfg and the saved choice still
        // hold the old full path, but the ROM came along.
        var pack = Path.Combine(NewFolder("rom-moves"), "old");
        Directory.CreateDirectory(Path.Combine(pack, SetupPack.BuildFolder));
        MakeSource(pack);
        File.WriteAllText(Path.Combine(pack, SetupPack.Marker), "rev 1");
        File.WriteAllText(Path.Combine(pack, SetupPack.BuildFolder, GameProcess.ExeName), "game");
        var mine = Path.Combine(pack, "My copy.sfc");
        File.Copy(fake, mine);
        var data = NewFolder("data");
        Apply(Adapter(pack, data), draft => draft[GameAdapter.RomId] = OptionValue.From(mine));
        File.WriteAllText(Path.Combine(pack, SetupPack.BuildFolder, GameAdapter.RomConfigFile), mine + "\n");
        var moved = Path.Combine(Path.GetDirectoryName(pack)!, "new");
        Directory.Move(pack, moved);
        mine = Path.Combine(moved, "My copy.sfc");
        Equal(mine, Adapter(moved, NewFolder("data")).ReadSettings(GameAdapter.Original).Values[GameAdapter.RomId].GetString(), "rom.cfg's ROM after a move");
        File.Delete(Path.Combine(moved, SetupPack.BuildFolder, GameAdapter.RomConfigFile));
        Equal(mine, Adapter(moved, data).ReadSettings(GameAdapter.Original).Values[GameAdapter.RomId].GetString(), "the saved ROM after a move");
    }

    private static void GameFolderDiscovery()
    {
        var game = MakeGame("discover", repoMods: false);
        var launcher = Path.Combine(game, "tools", "launcher");
        Directory.CreateDirectory(launcher);
        Equal(game, GameAdapter.FindGameFolder(null, null, game), "the launcher's own folder");
        Equal(game, GameAdapter.FindGameFolder(null, null, launcher), "a folder above the launcher");
        var other = MakeGame("discover-other", repoMods: false);
        Equal(other, GameAdapter.FindGameFolder(null, other, launcher), "a saved folder that still holds the game wins");
        Equal(game, GameAdapter.FindGameFolder(null, Path.Combine(Scratch, "gone"), launcher), "a saved folder without the game loses to the launcher's");
        Equal(other, GameAdapter.FindGameFolder(other, game, launcher), "--game wins over everything");

        // Changing the folder saves only the choice; the new folder's own settings are then read, not overwritten.
        var first = MakeGame("folder-a", Config, repoMods: false);
        var second = MakeGame("folder-b", Config.Replace("WindowScale = 3", "WindowScale = 7"), repoMods: false);
        var data = NewFolder("data");
        var adapter = Adapter(first, data);
        Apply(adapter, values => { values[GameAdapter.FolderId] = OptionValue.From(second); values["video.scale"] = OptionValue.From(1); });
        Check(File.ReadAllText(Path.Combine(first, "config.ini")).Contains("WindowScale = 3"), "the old folder is untouched");
        Check(File.ReadAllText(Path.Combine(second, "config.ini")).Contains("WindowScale = 7"), "the new folder is not overwritten");
        Equal(7, adapter.ReadSettings(GameAdapter.Original).Values["video.scale"].GetInt32(), "the new folder's settings are shown");
        Equal(second, new GameAdapter(data) { RaHttpHandler = new RefuseNetwork() }.StartupFolder, "the next start opens the saved folder");

        // The player moves that folder, launcher and all: the launcher finds the game beside itself, and settings,
        // Play, saves and sign-in must follow it instead of the old path.
        var moved = second + "-moved";
        Directory.Move(second, moved);
        adapter = Adapter(moved, data);
        Equal(moved, adapter.ReadSettings(GameAdapter.Original).Values[GameAdapter.FolderId].GetString(), "the game folder after a move");
        Equal(7, adapter.ReadSettings(GameAdapter.Original).Values["video.scale"].GetInt32(), "the moved folder's settings are shown");
        Equal(Path.Combine(moved, "saves"), adapter.SaveSources(GameAdapter.Original).Single(), "backups read the moved folder's saves");
    }

    private static void Controllers()
    {
        var game = MakeGame("pad", Config, repoMods: false);
        var data = NewFolder("data");
        var adapter = Adapter(game, data);
        var imported = ((IControllerAwareGame)adapter).ImportExisting(GameAdapter.Original)!;
        var profile = imported.DefaultProfile;
        Equal("East", profile.BindingsFor("snes.a").Single().Control.ToString(), "SNES A from Controls (pad B = East)");
        Equal("South", profile.BindingsFor("snes.b").Single().Control.ToString(), "SNES B from Controls (pad A = South)");
        Equal("LeftShoulder", profile.BindingsFor("snes.l").Single().Control.ToString(), "Lb reads as the left shoulder");
        Equal(0.15, profile.LeftStick.InnerDeadzone, "DeadzoneP1 = 15 wins over GamepadDeadzone");

        // The SDK's controller session, as the Controller page drives it, with a simulated backend.
        using var session = new ControllerSession(adapter, GameAdapter.Original, new SimulatedControllerBackend());
        Check(session.Migrated, "the first document is imported from config.ini");
        session.Assign("snes.a", new PadBinding(PhysicalControl.North), 0, ConflictPolicy.Swap);
        session.SetLeftStick(session.Profile.LeftStick with { InnerDeadzone = 0.20 });
        session.Apply();
        var text = File.ReadAllText(Path.Combine(game, "config.ini"));
        var expected = Config.Replace("[GamepadMap]\nControls = DpadUp, DpadDown, DpadLeft, DpadRight, Back, Start, B, A, Y, X, Lb, Rb",
                "[GamepadMap]\nControls = DpadUp, DpadDown, DpadLeft, DpadRight, Back, Start, Y, A, B, X, Lb, Rb")
            .Replace("GamepadDeadzone = 3277", "GamepadDeadzone = 6553").Replace("DeadzoneP1 = 15", "DeadzoneP1 = 20").Replace("\n", "\r\n");
        Equal(expected, text.TrimStart('\ufeff'), "only Controls (P1) and the deadzone change; ControlsP2, DeadzoneP2 and [KeyMap] stay");
        Check(File.Exists(Path.Combine(data, GameAdapter.GameId, "controllers.json")), "the controller document is the launcher's own");
        Check(!File.Exists(Path.Combine(game, "companion-input.ini")), "no file the game does not read");

        // Old generated default deadzone (10000) reads as the game reads it.
        var old = MakeGame("pad-old", "[GamepadMap]\nControls = DpadUp, DpadDown, DpadLeft, DpadRight, Back, Start, B, A, Y, X, L1, R1\nGamepadDeadzone = 10000\n", repoMods: false);
        var oldProfile = ((IControllerAwareGame)Adapter(old)).ImportExisting(GameAdapter.Original)!.DefaultProfile;
        Check(Math.Abs(oldProfile.LeftStick.InnerDeadzone - 0.10) < 0.001, "10000 is read as 10%");

        // No config.ini: refused with a plain reason.
        var none = MakeGame("pad-none", repoMods: false);
        var noneAdapter = Adapter(none);
        Equal<ControllerConfiguration?>(null, ((IControllerAwareGame)noneAdapter).ImportExisting(GameAdapter.Original), "nothing to import");
        var error = Throws<InvalidOperationException>(() => ((IControllerAwareGame)noneAdapter).ExportToRuntime(GameAdapter.Original, ControllerConfiguration.CreateDefault(noneAdapter.InputActions)), "no config.ini");
        Check(error.Message.Contains("Start the game once"), error.Message);
        Equal(false, ((IControllerAwareGame)adapter).RuntimeFeatures.PerDeviceProfiles, "one pad map, as the game has");
    }

    private sealed class FakeRetroAchievements : HttpMessageHandler
    {
        public List<string> Requests { get; } = new();
        protected override async Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
        {
            var form = await request.Content!.ReadAsStringAsync(cancellationToken);
            Requests.Add(request.RequestUri!.Host + " " + form);
            var reply = form.Contains("r=login2") ? "{\"Success\":true,\"User\":\"TestPlayer\",\"Token\":\"fake-token-not-real\",\"Score\":10,\"SoftcoreScore\":5}"
                : "{\"Success\":false,\"Error\":\"not faked\"}";
            return new HttpResponseMessage(HttpStatusCode.OK) { Content = new StringContent(reply, Encoding.UTF8, "application/json") };
        }
    }

    private static void SignIn()
    {
        var game = MakeGame("ra", Config, repoMods: false);
        var server = new FakeRetroAchievements();
        var adapter = new GameAdapter(NewFolder("data"), game) { RaHttpHandler = server, RaEndpoint = new Uri("http://127.0.0.1:9/dorequest.php") };
        using var service = new RetroAchievementsService(adapter);
        Equal<RaCredentials?>(null, service.Account(GameAdapter.Original), "not signed in yet");
        var account = service.SignInAsync(GameAdapter.Original, "TestPlayer", "not-a-real-password").GetAwaiter().GetResult();
        Equal("TestPlayer", account.User, "signed in");
        var token = Path.Combine(game, GameAdapter.TokenFile);
        Equal("TestPlayer\nfake-token-not-real\n", File.ReadAllText(token), "the token file the game reads");
        Check(!File.ReadAllText(token).Contains("not-a-real-password"), "the password is not stored");
        Check(server.Requests.Count == 1 && server.Requests[0].StartsWith("127.0.0.1 "), "one request, to the fake server only: " + string.Join(" | ", server.Requests));
        var values = adapter.ReadSettings(GameAdapter.Original).Values;
        Check(service.SessionSummary(GameAdapter.Original, values).Contains("no RetroAchievements set") || service.SessionSummary(GameAdapter.Original, values).StartsWith("Casual"), "a summary is given");
        service.SignOut(GameAdapter.Original);
        Check(!File.Exists(token), "signing out deletes the token file");
    }

    private static void MusicTools()
    {
        var game = MakeGame("music", Config, repoMods: false);
        var adapter = Adapter(game);
        var tools = ((IGameTools)adapter).Tools;
        Equal("music.import,music.remove,music.guide,randomizer.open", string.Join(",", tools.Select(tool => tool.Id)), "tools");
        byte[] Song(string text) => Encoding.ASCII.GetBytes("MSU1").Concat(new byte[4]).Concat(Encoding.ASCII.GetBytes(text)).ToArray();
        string Track(int n) => Path.Combine(game, "music", $"ffmq_msu1-{n}.pcm");
        // A pack with two sets of tracks (the fuller one wins), a broken track and a number the game does not have.
        var zip = Path.Combine(Scratch, "pack.zip");
        using (var archive = System.IO.Compression.ZipFile.Open(zip, System.IO.Compression.ZipArchiveMode.Create))
            foreach (var (name, bytes) in new[] { ("Pack/best-1.pcm", Song("one")), ("Pack/best-2.pcm", Song("two")), ("Pack/best-3.pcm", Encoding.ASCII.GetBytes("RIFFnope")), ("Pack/best-27.pcm", Song("x")), ("alt/other-1.pcm", Song("alt")), ("readme.txt", new byte[1]) })
                using (var stream = archive.CreateEntry(name).Open()) stream.Write(bytes);
        Directory.CreateDirectory(Path.Combine(game, "music"));
        File.WriteAllBytes(Track(9), Song("an older pack"));
        var said = MusicImport.Import(game, new[] { zip });
        Check(said.Contains("2 of 26") && said.Contains("best-3.pcm"), said);
        Check(File.ReadAllBytes(Track(1)).SequenceEqual(Song("one")) && File.Exists(Track(2)) && !File.Exists(Track(3)) && !File.Exists(Track(9)) && !File.Exists(Track(27)), "the fuller set is copied, the older pack is gone");
        var state = File.ReadAllText(ModCatalog.StatePath(game));
        Check(Regex.IsMatch(state, "package_id = \"ffmq\\.music\"\\s+id = \"tracks\"\\s+enabled = true"), "Replacement music is on: " + state);
        // The patch kit has no music in it: nothing changes.
        var empty = Path.Combine(Scratch, "ffmq_msu1.zip");
        using (var archive = System.IO.Compression.ZipFile.Open(empty, System.IO.Compression.ZipArchiveMode.Create)) archive.CreateEntry("ffmq_msu1.ips");
        Check(Throws<InvalidOperationException>(() => MusicImport.Import(game, new[] { empty }), "no tracks").Message.Contains("nothing was changed") && File.Exists(Track(1)), "a pack without tracks leaves the music alone");
        MusicImport.Remove(game);
        Check(!File.Exists(Track(1)) && File.ReadAllText(ModCatalog.StatePath(game)).Contains("enabled = false"), "the original music is back");
        // Through the tool: the files the window's picker returns.
        HostSystem.PickMusic = _ => Task.FromResult<IReadOnlyList<string>?>(new[] { zip });
        try
        {
            var values = adapter.ReadSettings(GameAdapter.Original).Values;
            tools.Single(tool => tool.Id == "music.import").RunAsync(new LauncherToolContext(GameAdapter.Original, values, null, null, CancellationToken.None)).GetAwaiter().GetResult();
        }
        finally { HostSystem.PickMusic = null; }
        Check(File.Exists(Track(1)), "the tool imports");
        Check(!Directory.EnumerateDirectories(game, ".music-import-*").Any(), "no temporary folder is left");
        Check(File.Exists(Path.Combine(Repo, "player", "music", "README.txt")), "the repo ships the guide");
    }

    private static void MusicScript()
    {
        if (!HostSystem.Windows) throw new SkipException("the script runs in Windows PowerShell");
        var game = NewFolder("music-script");
        File.Copy(Path.Combine(Repo, "player", "import_music.ps1"), Path.Combine(game, "import_music.ps1"));
        var music = Path.Combine(game, "music");
        byte[] Song(string text) => Encoding.ASCII.GetBytes("MSU1").Concat(new byte[4]).Concat(Encoding.ASCII.GetBytes(text)).ToArray();
        string Tracks() => !Directory.Exists(music) ? "" : string.Join(" ", Directory.EnumerateFiles(music).Order(StringComparer.Ordinal)
            .Select(file => Path.GetFileName(file) + "=" + Encoding.ASCII.GetString(File.ReadAllBytes(file)[8..])));
        string Run(params string[] arguments)
        {
            var info = new System.Diagnostics.ProcessStartInfo("powershell.exe") { UseShellExecute = false, CreateNoWindow = true, RedirectStandardInput = true, RedirectStandardOutput = true };
            foreach (var argument in new[] { "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", Path.Combine(game, "import_music.ps1") }.Concat(arguments)) info.ArgumentList.Add(argument);
            using var process = System.Diagnostics.Process.Start(info)!;
            process.StandardInput.Close();
            var said = process.StandardOutput.ReadToEnd();
            process.WaitForExit();
            return said;
        }
        // Tracks copied into music\ by hand (docs/MUSIC.md), then that folder dropped on Import Music Pack.cmd.
        Directory.CreateDirectory(music);
        File.WriteAllBytes(Path.Combine(music, "mine-1.pcm"), Song("one"));
        File.WriteAllBytes(Path.Combine(music, "mine-2.pcm"), Song("two"));
        var said = Run(music);
        Equal("ffmq_msu1-1.pcm=one ffmq_msu1-2.pcm=two", Tracks(), "the player's own tracks after importing the music folder itself");
        Check(said.Contains("Imported 2 of 26") && File.ReadAllText(ModCatalog.StatePath(game)).Contains("enabled = true"), "imported and switched on: " + said);
        // A pack whose files are not MSU-1 audio changes nothing.
        var broken = NewFolder("broken-pack");
        File.WriteAllText(Path.Combine(broken, "other-1.pcm"), "RIFFnope, not a track");
        said = Run(broken);
        Equal("ffmq_msu1-1.pcm=one ffmq_msu1-2.pcm=two", Tracks(), "the tracks after a pack without music");
        Check(said.Contains("No changes made"), said);
        // A real pack still replaces the old one, read-only tracks included, and -Remove still clears it.
        File.SetAttributes(Path.Combine(music, "ffmq_msu1-2.pcm"), FileAttributes.ReadOnly);
        var pack = NewFolder("next-pack");
        File.WriteAllBytes(Path.Combine(pack, "next-3.pcm"), Song("three"));
        Run(pack);
        Equal("ffmq_msu1-3.pcm=three", Tracks(), "the next pack replaces the old one");
        Check(!Directory.EnumerateDirectories(game, ".music-import-*").Any(), "no temporary folder is left");
        Run("-Remove");
        Equal("", Tracks(), "-Remove");
    }

    private static void HiddenWindow()
    {
        var game = MakeGame("window", Config);
        WritePackage(game, "test.cheats", "1.0.0", ExtraCheats);
        var adapter = Adapter(game);
        var controller = new LauncherController(adapter);
        using var form = new LauncherForm(controller, null, new SimulatedControllerBackend());
        Check(form.ControllerSession is not null, "the SDK's Controller page is there");
        Check(form.RetroAchievements is not null, "the SDK's RetroAchievements page is there");
        SetupButton.Attach(form, () => true);
        RandomizerButton.Attach(form, () => (game, ""));
        _ = form.Handle;   // a handle without showing the window, so queued UI work runs
        var keys = new List<string> { "play", "section:Game", "section:Display", "section:Audio", "section:Mods", "section:Cheats", "controller", "retroachievements", "saves", "tools" };
        // The shell catches a page that throws and shows the error instead; read it so a broken page fails the test.
        var pageError = typeof(LauncherForm).GetField("pageError", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic);
        Check(pageError is not null, "the shell still records page errors where this test looks");
        foreach (var key in keys)
        {
            form.Navigate(key);
            Equal(key, form.CurrentPage, "navigated");
            if (pageError?.GetValue(form) is Exception error) throw new Exception("page " + key + " failed", error);
            if (key == "section:Cheats")
            {
                Check(form.Controls.Find("option:mod.test.cheats.lots", true).Length == 1, "the synthetic cheat is on the Cheats page");
                if (adapter.Catalog.FeatureField("ffmq.cheats", "gold") is { } gold) Check(form.Controls.Find("option:" + gold.Option.Id, true).Length == 1, "the gold cheat is on the Cheats page");
            }
            if (key == "section:Mods")
                Check(adapter.Catalog.Fields.Where(f => !f.Package.IsCheats).All(f => form.Controls.Find("option:" + f.Option.Id, true).Length == 1), "every mod option is on the Mods page");
            if (key == "play")
            {
                Application.DoEvents();
                var setup = form.Controls.Find("setup.beside-play", true);
                Check(setup.Length == 1 && setup[0].Parent!.Controls.Cast<Control>().Any(c => c is Button { Text: "Play" }), "Run setup sits beside Play when the game needs building");
                var rando = form.Controls.Find("randomizer.beside-play", true);
                Check(rando.Length == 1 && rando[0].Parent == setup[0].Parent, "Randomizer sits beside Play");
            }
            if (key == "section:Game")
            {
                Application.DoEvents();
                foreach (var id in new[] { GameAdapter.RomId, GameAdapter.FolderId })
                    Check(form.Controls.Find("option:" + id, true).Length == 1 && adapter.Definition.Options.Single(o => o.Id == id) is { Kind: OptionKind.Path, Picker: not null }, id + " has the kit's Browse button");
            }
            if (key == "section:Display") Check(form.Controls.Find("option:video.widescreen-shape", true).Length == 1, "widescreen shape is on Display");
        }
        Check(!form.Visible, "the window was never shown");
    }

    /// <summary>The source files a pack is recognised by.</summary>
    private static void MakeSource(string pack)
    {
        Directory.CreateDirectory(Path.Combine(pack, "snesrecomp"));
        File.WriteAllText(Path.Combine(pack, SetupBuild.SourceCli), "");
        File.WriteAllText(Path.Combine(pack, "CMakeLists.txt"), "");
    }

    /// <summary>A release pack's game lives in build\; Game setup builds it until build\SOURCE_REVISIONS matches.</summary>
    private static void SetupPackPlay()
    {
        var pack = Path.Combine(Scratch, "pack");
        Directory.CreateDirectory(Path.Combine(pack, "build"));
        MakeSource(pack);
        File.WriteAllText(Path.Combine(pack, SetupPack.Marker), "rev 1");
        Check(SetupPack.IsPack(pack) && SetupPack.NeedsRebuild(pack), "an unbuilt pack needs building");
        Check(GameAdapter.FindGameFolder(pack, null) == pack, "before the first build the pack itself is the game folder");
        File.WriteAllText(Path.Combine(pack, "build", GameProcess.ExeName), "game");
        File.WriteAllText(Path.Combine(pack, "build", SetupPack.Marker), "rev 1");
        Check(!SetupPack.NeedsRebuild(pack), "built from this source: ready");
        var build = Path.Combine(pack, "build");
        Check(GameAdapter.FindGameFolder(pack, null) == build && GameAdapter.FindGameFolder(null, build) == build, "then build\\ holds the settings and saves");
        Check(SetupPack.PackOf(build) == pack, "build\\ knows its pack");
        File.WriteAllText(Path.Combine(pack, SetupPack.Marker), "rev 2");
        Check(SetupPack.NeedsRebuild(pack), "an update changed SOURCE_REVISIONS: rebuild first");
        Check(SetupPack.Find(build) == pack && SetupPack.Find(pack) == pack, "either folder finds the pack");
        // Saving the pack root as the game folder (Browse… applies the whole Game page) must still read back as build\,
        // or the launcher restarts onto build\ forever (issue 1, 0.4.1).
        var packAdapter = Adapter(pack);
        var profile = packAdapter.Profiles[0];
        var snapshot = packAdapter.ReadSettings(profile);
        var values = new Dictionary<string, System.Text.Json.JsonElement>(snapshot.Values) { [GameAdapter.FolderId] = OptionValue.From(pack) };
        packAdapter.ApplySettings(profile, values, snapshot.Revision);
        Equal(build, packAdapter.ReadSettings(profile).Values[GameAdapter.FolderId].GetString(), "a saved pack root reads back as build\\");
        // A saved ROM that is gone (another copy's, since deleted) falls back to this copy's rom.cfg.
        var ownRom = Path.Combine(Scratch, "own.sfc");
        File.WriteAllText(ownRom, "rom");
        File.WriteAllText(Path.Combine(build, GameAdapter.RomConfigFile), ownRom);
        snapshot = packAdapter.ReadSettings(profile);
        values = new Dictionary<string, System.Text.Json.JsonElement>(snapshot.Values) { [GameAdapter.RomId] = OptionValue.From(Path.Combine(Scratch, "deleted-test-copy", "rom.sfc")) };
        packAdapter.ApplySettings(profile, values, snapshot.Revision);
        Equal(ownRom, packAdapter.ReadSettings(profile).Values[GameAdapter.RomId].GetString(), "a missing saved ROM falls back to this copy's rom.cfg");
        // Older releases' setup program and the top-level forwarder go; a player's own file in setup\ stays.
        Directory.CreateDirectory(Path.Combine(pack, SetupPack.OldSetupFolder, "assets"));
        File.WriteAllText(Path.Combine(pack, SetupPack.OldSetupFolder, GameProcess.ExeName), "setup");
        File.WriteAllText(Path.Combine(pack, GameProcess.ExeName), "forwarder");
        Check(SetupPack.RemoveOldPrograms(pack) && !File.Exists(Path.Combine(pack, GameProcess.ExeName)) && !Directory.Exists(Path.Combine(pack, SetupPack.OldSetupFolder)), "the old programs are removed");
        Directory.CreateDirectory(Path.Combine(pack, SetupPack.OldSetupFolder));
        File.WriteAllText(Path.Combine(pack, SetupPack.OldSetupFolder, GameProcess.ExeName), "setup");
        File.WriteAllText(Path.Combine(pack, SetupPack.OldSetupFolder, "notes.txt"), "mine");
        SetupPack.RemoveOldPrograms(pack);
        Check(File.Exists(Path.Combine(pack, SetupPack.OldSetupFolder, "notes.txt")) && File.Exists(Path.Combine(build, GameProcess.ExeName)), "the player's file and the built game stay");
        // RecompLauncher's setup step: a wrong ROM is refused by name, a built game is done at once.
        var prepare = new GameAdapter(NewFolder("data"), pack);
        string Prepare(out int code, params string[] args)
        {
            using var output = new StringWriter();
            code = RecompLauncherPrepare.Run(prepare, args, null, output);
            return output.ToString();
        }
        Check(Prepare(out var refused, RecompLauncherPrepare.Flag, "--rom=" + ownRom).Contains("wrong-input game") && refused == RecompLauncherPrepare.WrongInput, "a wrong ROM is refused");
        File.WriteAllText(Path.Combine(build, SetupPack.Marker), "rev 2");
        Check(Prepare(out var done, RecompLauncherPrepare.Flag).Contains("Already built") && done == 0, "a built game needs nothing");
        // Started by RecompLauncher: always the game it was started for, with the ROM picked there, even when the settings
        // copied from another Companion on this computer name that one's folder and a ROM that is gone or wrong.
        var elsewhere = MakeGame("elsewhere");
        var copied = NewFolder("data");
        var other = new GameAdapter(copied, elsewhere);
        var before = other.ReadSettings(profile);
        other.ApplySettings(profile, new Dictionary<string, System.Text.Json.JsonElement>(before.Values) { [GameAdapter.FolderId] = OptionValue.From(elsewhere), [GameAdapter.RomId] = OptionValue.From(ownRom) }, before.Revision);
        var offered = Path.Combine(Scratch, "picked in RecompLauncher.sfc");
        File.WriteAllText(offered, "rom");
        try
        {
            Environment.SetEnvironmentVariable("RECOMPLAUNCHER", "1");
            GameAdapter.OfferRom(new[] { "--rom", offered });
            Equal(build, GameAdapter.FindGameFolder(null, elsewhere, pack), "RecompLauncher's own copy wins over a saved folder");
            var there = new GameAdapter(copied, pack).ReadSettings(profile).Values;
            Equal(build, there[GameAdapter.FolderId].GetString(), "and stays the one whose settings and saves are used");
            Equal(offered, there[GameAdapter.RomId].GetString(), "the ROM picked in RecompLauncher is used");
        }
        finally
        {
            Environment.SetEnvironmentVariable("RECOMPLAUNCHER", null);
            Environment.SetEnvironmentVariable("FFMQ_COMPANION_ROM", null);
        }
        var dev = Path.Combine(Scratch, "devcopy");
        Directory.CreateDirectory(dev);
        File.WriteAllText(Path.Combine(dev, GameProcess.ExeName), "game");
        File.WriteAllText(Path.Combine(dev, UpdateService.LauncherName), "launcher");
        Check(!SetupPack.IsPack(dev) && SetupPack.PackOf(dev) == null && !UpdateService.IsInstalledRelease(dev),
            "a developer's folder (no SOURCE_REVISIONS) is neither a pack nor updatable");
    }


    /// <summary>
    /// FFMQ_TEST_RELEASE_ZIP=PATH: the real release zip installed in place over an older copy of itself that holds
    /// everything a player has (a built game, its saves and settings, generated code, music). Only scratch folders
    /// are written; nothing is downloaded.
    /// </summary>
    private static void RealReleaseZip()
    {
        var zip = Environment.GetEnvironmentVariable("FFMQ_TEST_RELEASE_ZIP");
        if (string.IsNullOrEmpty(zip)) { Console.WriteLine("      (skipped: FFMQ_TEST_RELEASE_ZIP not set)"); return; }
        var name = Path.GetFileName(zip);
        var m = Regex.Match(name, @"^finalfantasymysticquest-(.+)-windows-x64\.zip$");
        Check(m.Success && ReleaseVersion.TryParse(m.Groups[1].Value, out _), "zip is named the way the updater looks for it: " + name);
        var version = ReleaseVersion.Parse(m.Groups[1].Value);
        var top = name[..^4];
        var root = Path.Combine(Scratch, "realzip");
        var stage = Path.Combine(root, "stage");
        var files = UpdateService.ExtractVerified(zip, stage, top);
        Check(files.Contains(UpdateService.LauncherName) && files.Contains(SetupPack.Marker) && files.Contains(SetupBuild.SourceCli), "the zip carries the launcher, the source and SOURCE_REVISIONS");
        var topExes = files.Where(f => !f.Contains('/') && f.EndsWith(".exe", StringComparison.OrdinalIgnoreCase)).OrderBy(f => f, StringComparer.Ordinal).ToList();
        Equal(GameProcess.ExeName + "|" + UpdateService.LauncherName, string.Join("|", topExes), "the top holds the launcher and the forwarder older launchers' updaters require");
        Check(new FileInfo(Path.Combine(stage, top, GameProcess.ExeName)).Length < 512 * 1024, "the top-level exe is the small forwarder, not a second launcher");
        Check(!files.Any(f => f.StartsWith("setup/", StringComparison.OrdinalIgnoreCase) || f.StartsWith("recomp-ui/", StringComparison.OrdinalIgnoreCase)), "no separate setup program and no recomp-ui");
        Check(!files.Any(f => f.StartsWith("build/", StringComparison.OrdinalIgnoreCase) || f.StartsWith("src/gen/", StringComparison.OrdinalIgnoreCase)
                              || f.Equals("config.ini", StringComparison.OrdinalIgnoreCase) || f.StartsWith("saves/", StringComparison.OrdinalIgnoreCase)),
            "the zip ships nothing the updater keeps for the player (build/, src/gen/, saves/, config.ini)");

        // The "old" install: this same pack, but built from other source, with a player's data in it.
        var install = Path.Combine(root, "Games", "Final Fantasy Mystic Quest");
        Directory.CreateDirectory(Path.GetDirectoryName(install)!);
        Directory.Move(Path.Combine(stage, top), install);
        void Put(string rel, string text) { var p = Path.Combine(install, rel); Directory.CreateDirectory(Path.GetDirectoryName(p)!); File.WriteAllText(p, text); }
        Put(SetupPack.Marker, "older source");
        Put("build/" + GameProcess.ExeName, "game built from the older source");
        Put("build/" + SetupPack.Marker, "older source");
        Put("build/saves/save.srm", "battery save");
        Put("build/saves/save0.sav", "save state");
        Put("build/config.ini", "[Graphics]\r\nWidescreen = 1\r\n");
        Put("src/gen/bank00.c", "generated from the player's ROM");
        Put("music/track-1.pcm", "imported track");
        Put("rom.cfg", @"C:\Games\Mystic Quest.sfc");
        var before = Directory.EnumerateFiles(install, "*", SearchOption.AllDirectories)
            .Select(f => Path.GetRelativePath(install, f).Replace('\\', '/'))
            .Where(r => !files.Contains(r, StringComparer.OrdinalIgnoreCase))
            .ToDictionary(r => r, r => File.ReadAllText(Path.Combine(install, r)));
        Check(UpdateService.IsInstalledRelease(install), "an extracted pack counts as an installed release");
        Check(!SetupPack.NeedsRebuild(install), "before the update the built game matches its source");

        var release = new UpdateRelease(version, "v" + version, "v" + version, "", new UpdateAsset(name, new Uri("https://github.com/x/" + name), new FileInfo(zip).Length, null), null, null);
        var work = Path.Combine(install, ".companion-update-test");
        Directory.CreateDirectory(work);
        var result = UpdateService.Install(install, release, zip, work);
        Check(result.NewDirectory == install && result.Removed.Count == 0, "updated in place, nothing removed");
        foreach (var (rel, text) in before)
            Check(File.Exists(Path.Combine(install, rel)) && File.ReadAllText(Path.Combine(install, rel)) == text, "player file untouched: " + rel);
        var shipped = File.ReadAllBytes(Path.Combine(install, SetupPack.Marker));
        using (var archive = System.IO.Compression.ZipFile.OpenRead(zip))
        {
            using var s = archive.GetEntry(top + "/" + SetupPack.Marker)!.Open();
            using var copy = new MemoryStream(); s.CopyTo(copy);
            Check(copy.ToArray().AsSpan().SequenceEqual(shipped), "SOURCE_REVISIONS is the release's");
        }
        Check(SetupPack.NeedsRebuild(install), "after the update Game setup has to build again");
        var done = UpdateService.FinishPending(install, TimeSpan.Zero);
        Check(done.State == "updated", "first start finishes the update: " + done.State + " " + done.Message);
    }

    /// <summary>
    /// FFMQ_TEST_SETUP_PACK=DIR (an unzipped release) + FFMQ_TEST_ROM_FILE=PATH: Game setup's real build, through the
    /// same code the Setup page runs. Takes minutes; writes only inside DIRuild.
    /// </summary>
    [System.Runtime.InteropServices.DllImport("user32.dll")] private static extern bool ShowWindow(IntPtr window, int command);

    private static void RandoWindows()
    {
        var pack = Environment.GetEnvironmentVariable("FFMQ_TEST_SETUP_PACK");
        var folder = string.IsNullOrEmpty(pack) ? MakeGame("rando-window", Config) : pack;
        var adapter = Adapter(MakeGame("rando-owner", Config));
        using var owner = new LauncherForm(new LauncherController(adapter), null, new SimulatedControllerBackend());
        _ = owner.Handle;
        var shots = Environment.GetEnvironmentVariable("FFMQ_TEST_SCREENSHOTS");
        void Shot(Form f, string name)
        {
            _ = f.Handle;
            f.PerformLayout();
            Application.DoEvents();
            if (string.IsNullOrEmpty(shots)) return;
            // Only for pictures: shown far off every screen, fully transparent, out of the taskbar and never
            // activated, so nothing appears or takes focus on the desktop. WM_PRINT needs visible child windows.
            f.StartPosition = FormStartPosition.Manual;
            f.Location = new System.Drawing.Point(-20000, -20000);
            f.ShowInTaskbar = false;
            f.Opacity = 0;
            ShowWindow(f.Handle, 4 /* SW_SHOWNOACTIVATE */);
            foreach (Control c in f.Controls) c.Visible = true;
            f.PerformLayout();
            for (var i = 0; i < 5; i++) { Application.DoEvents(); Thread.Sleep(30); }
            Directory.CreateDirectory(shots);
            using var bitmap = new System.Drawing.Bitmap(f.Width, f.Height);
            f.DrawToBitmap(bitmap, new System.Drawing.Rectangle(0, 0, f.Width, f.Height));
            bitmap.Save(Path.Combine(shots, name + ".png"), System.Drawing.Imaging.ImageFormat.Png);
        }
        using (var window = new RandomizerForm(() => (folder, ""), owner)) { Shot(window, "randomizer"); Reachable(window, window.Body, "randomizer window"); }
        using (var flags = new RandoOptionsForm(RandoGenerator.ReadFlags("OIwwGolut0gJ"), owner)) { Shot(flags, "randomizer-flags"); Reachable(flags, flags.Body, "flag editor"); }
        using (var cosmetics = new RandoCosmeticsForm(new Dictionary<string, string>(), owner)) { Shot(cosmetics, "randomizer-cosmetics"); Reachable(cosmetics, cosmetics.Body, "cosmetics"); }
        // A streamer at 125-150% display scaling could not scroll to the last flags: text grows there while fixed
        // pixel sizes did not. The same windows with 1.5x text must still reach every row.
        var normal = owner.Font;
        owner.Font = new System.Drawing.Font(normal.FontFamily, normal.Size * 1.5f);
        using (var window = new RandomizerForm(() => (folder, ""), owner)) Reachable(window, window.Body, "randomizer window, 1.5x text");
        using (var flags = new RandoOptionsForm(RandoGenerator.ReadFlags("OIwwGolut0gJ"), owner)) { Shot(flags, "randomizer-flags-150"); Reachable(flags, flags.Body, "flag editor, 1.5x text"); }
        using (var cosmetics = new RandoCosmeticsForm(new Dictionary<string, string>(), owner)) Reachable(cosmetics, cosmetics.Body, "cosmetics, 1.5x text");
        owner.Font = normal;
        owner.Navigate("play");
        Application.DoEvents();
        Shot(owner, "companion-play");
    }

    /// <summary>Oops picks its flags from the seed: the seed box, the flags and the title hash must always belong together.</summary>
    private static void PastedSeed()
    {
        var folder = MakeGame("rando-paste", Config);
        using var window = new RandomizerForm(() => (folder, ""), null);
        _ = window.Handle;
        IEnumerable<Control> Inside(Control control) => control.Controls.Cast<Control>().SelectMany(child => Inside(child).Prepend(child));
        var boxes = Inside(window).OfType<TextBox>().ToList();
        var paste = boxes.Single(box => box.PlaceholderText.StartsWith("https://", StringComparison.Ordinal));
        var seed = boxes.Single(box => box.MaxLength == 8);
        var flags = boxes.Single(box => box != paste && box != seed);
        var preset = Inside(window).OfType<ComboBox>().Single();
        preset.SelectedItem = "Oops";
        seed.Text = "1A2B3C4D";
        var typed = flags.Text;
        seed.Text = "DEADBEEF";
        Check(flags.Text != typed, "Oops has other flags for another seed");
        paste.Text = "1A2B3C4D";
        Equal("1A2B3C4D", seed.Text, "the pasted seed");
        Equal("Oops", (string)preset.SelectedItem!, "the preset stays");
        Equal(typed, flags.Text, "Oops flags of the pasted seed");
        // A link brings its own flags, which no preset may replace.
        paste.Text = "https://www.ffmqrando.net/?s=DEADBEEF&f=OIwwGolut0gJ";
        Equal("DEADBEEF OIwwGolut0gJ", seed.Text + " " + flags.Text, "seed and flags of a pasted link");
    }

    /// <summary>Scrolled to the end, every visible row of a scrolling window is inside the view, which ends above
    /// the window's button bar; and no label runs into the control beside it.</summary>
    private static void Reachable(Form f, TableLayoutPanel body, string what)
    {
        f.StartPosition = FormStartPosition.Manual;
        f.Location = new System.Drawing.Point(-20000, -20000);
        f.ShowInTaskbar = false;
        f.Opacity = 0;
        ShowWindow(f.Handle, 4 /* SW_SHOWNOACTIVATE */);
        f.PerformLayout();
        for (var i = 0; i < 3; i++) Application.DoEvents();
        var screen = Screen.PrimaryScreen!.WorkingArea;
        Check(f.Width <= screen.Width && f.Height <= screen.Height, $"{what}: fits the screen ({f.Size} in {screen.Size})");
        var scroller = (ScrollableControl)body.Parent!;
        scroller.AutoScrollPosition = new System.Drawing.Point(0, body.Height + 1000);
        for (var i = 0; i < 3; i++) Application.DoEvents();
        var view = scroller.ClientRectangle;
        var rows = body.Controls.Cast<Control>().Where(c => c.Visible).ToList();
        Check(rows.Count > 0, what + ": has rows");
        var lowest = rows.Max(c => scroller.PointToClient(body.PointToScreen(new System.Drawing.Point(0, c.Bottom))).Y);
        Check(lowest <= view.Bottom, $"{what}: the last row ends at {lowest}, inside the view ({view.Bottom}) when scrolled to the end");
        foreach (Control other in f.Controls)
            if (other != scroller && other.Visible && other.Dock == DockStyle.Bottom)
                Check(scroller.Bottom <= other.Top, $"{what}: the list ends above the button bar ({scroller.Bottom} > {other.Top})");
        for (var row = 0; row < body.RowCount; row++)
        {
            var left = body.GetControlFromPosition(0, row); var right = body.GetControlFromPosition(1, row);
            if (left is null || right is null || left == right || !left.Visible || !right.Visible) continue;
            Check(left.Right <= right.Left, $"{what}: '{left.Text}' does not run into its control");
        }
        f.Hide();
    }

    /// <summary>FFMQ_TEST_TOOLCHAIN_DOWNLOAD=EMPTY FOLDER: the real download, about 800 MB, into that folder only.</summary>
    private static void ToolchainDownload()
    {
        var cache = Environment.GetEnvironmentVariable("FFMQ_TEST_TOOLCHAIN_DOWNLOAD");
        if (string.IsNullOrEmpty(cache)) throw new SkipException("FFMQ_TEST_TOOLCHAIN_DOWNLOAD not set");
        Environment.SetEnvironmentVariable("RETCOMM_TOOLCHAIN_CACHE", cache);
        SetupBuild.Toolchain.OnlyNamedCache = true;
        try
        {
            var seen = new List<OperationProgress>();
            var clock = System.Diagnostics.Stopwatch.StartNew();
            SetupBuild.Tools Get()
            {
                using var log = new SetupBuild.BuildLog(Path.Combine(Scratch, "tools.log"));
                return SetupBuild.Toolchain.EnsureAsync(Scratch, new SetupBuild.Span(new SyncProgressOf(seen), 0, 0.2), log, CancellationToken.None).GetAwaiter().GetResult();
            }
            var tools = Get();
            Console.WriteLine($"      {clock.Elapsed.TotalSeconds:0}s, {seen.Count} progress reports");
            Equal(Path.Combine(cache, "latest"), tools.Description, "installed as latest");
            Check(File.Exists(tools.CMake) && File.Exists(tools.Python), "the tools are there");
            Check(seen.Zip(seen.Skip(1)).All(pair => pair.First.Fraction <= pair.Second.Fraction) && seen[^1].Fraction <= 0.2001, "the bar only moves forward, within its part");
            Check(Directory.GetFileSystemEntries(Path.Combine(cache, "dl")).Length == 0 && Directory.GetDirectories(cache, ".new-*").Length == 0, "the download is cleaned up");
            var count = seen.Count;
            Get();
            Equal(count, seen.Count, "the second time nothing is downloaded");
        }
        finally { SetupBuild.Toolchain.OnlyNamedCache = false; Environment.SetEnvironmentVariable("RETCOMM_TOOLCHAIN_CACHE", null); }
    }

    private static void RealSetupBuild()
    {
        var pack = Environment.GetEnvironmentVariable("FFMQ_TEST_SETUP_PACK");
        var rom = Environment.GetEnvironmentVariable("FFMQ_TEST_ROM_FILE");
        if (string.IsNullOrEmpty(pack) || string.IsNullOrEmpty(rom)) throw new SkipException("FFMQ_TEST_SETUP_PACK / FFMQ_TEST_ROM_FILE not set");
        Check(SetupPack.IsPack(pack) && SetupPack.NeedsRebuild(pack), "an unbuilt release");
        var adapter = Adapter(pack);
        var values = Draft(adapter.ReadSettings(GameAdapter.Original));
        values[GameAdapter.RomId] = OptionValue.From(rom);
        var ready = adapter.CheckReady(GameAdapter.Original, values);
        Check(!ready.Ready && ready.Summary.Contains("Run setup"), "not ready until built, and it says how: " + ready.Summary);
        var seen = new List<OperationProgress>();
        var progress = new SyncProgressOf(seen);
        var clock = System.Diagnostics.Stopwatch.StartNew();
        SetupPack.BuildAsync(pack, rom, progress, CancellationToken.None).GetAwaiter().GetResult();
        Console.WriteLine($"      built in {clock.Elapsed.TotalSeconds:0}s; {seen.Count} progress reports, last: {seen.LastOrDefault()?.Detail}");
        Check(seen.Any(p => p.Fraction is > 0.5 and < 1), "progress moved through the build");
        Check(!SetupPack.NeedsRebuild(pack), "build\\ matches the release");
        Check(adapter.CheckReady(GameAdapter.Original, values).Ready, "then Play is ready");
        var plan = adapter.BuildLaunchPlan(GameAdapter.Original, values, false);
        Equal(Path.Combine(pack, SetupPack.BuildFolder, GameProcess.ExeName), plan.Executable, "Play starts the built game");
        Equal("--no-launcher|--rom|" + rom, string.Join("|", plan.Arguments), "directly");
    }

    private sealed class SyncProgressOf : IProgress<OperationProgress>
    {
        private readonly List<OperationProgress> seen;
        public SyncProgressOf(List<OperationProgress> seen) => this.seen = seen;
        public void Report(OperationProgress value) { lock (seen) seen.Add(value); }
    }

    private static void RealRoms()
    {
        var directory = Environment.GetEnvironmentVariable("FFMQ_TEST_ROMS");
        if (string.IsNullOrEmpty(directory)) throw new SkipException("FFMQ_TEST_ROMS not set");
        var rev1 = Path.Combine(directory, RomCheck.FileName);
        var v10 = Path.Combine(directory, "Final Fantasy - Mystic Quest (USA).sfc");
        var good = RomCheck.Check(rev1);
        Equal(RomCheck.Kind.Rev1, good.Kind, "Rev 1");
        Equal(RomCheck.Rev1Crc32, good.Identity!.Crc32.ToLowerInvariant(), "Rev 1 CRC32");
        Equal(RomCheck.Rev1Md5, good.Identity.Md5.ToLowerInvariant(), "Rev 1 MD5");
        var old = RomCheck.Check(v10);
        Equal(RomCheck.Kind.V10, old.Kind, "v1.0");
        Check(old.Message.Contains("the first 1992 printing (v1.0); this port needs Rev 1"), old.Message);

        var game = MakeGame("real-rom", Config, repoMods: false);
        var adapter = Adapter(game);
        var values = Draft(adapter.ReadSettings(GameAdapter.Original));
        values[GameAdapter.RomId] = OptionValue.From(rev1);
        var ready = adapter.CheckReady(GameAdapter.Original, values);
        Check(ready.Ready, ready.Summary);
        var plan = adapter.BuildLaunchPlan(GameAdapter.Original, values, false);
        Equal(Path.Combine(game, GameProcess.ExeName), plan.Executable, "the game's exe");
        Equal(game, plan.WorkingDirectory, "run in the game folder");
        Equal("--no-launcher|--rom|" + rev1, string.Join("|", plan.Arguments), "Play starts the game directly");
        File.WriteAllText(Path.Combine(game, GameAdapter.PlaytestScript), "@echo off" + Environment.NewLine);
        var logged = adapter.BuildLaunchPlan(GameAdapter.Original, values, false);
        Equal(Path.Combine(game, GameAdapter.PlaytestScript), logged.Executable, "a developer copy plays through its playtest wrapper");
        Equal("--no-launcher|--rom|" + rev1, string.Join("|", logged.Arguments), "with the same arguments");
        File.Delete(Path.Combine(game, GameAdapter.PlaytestScript));
        Check(!adapter.Definition.Options.Any(o => o.Id == "launch.mode"), "there is no second launcher to choose");
        var reference = ((IRetroAchievementsGame)adapter).GameFor(GameAdapter.Original, values)!;
        Equal(909, reference.GameId, "RetroAchievements game");
        Equal(RomCheck.Rev1Md5, reference.Hash, "RetroAchievements hash");
        values[GameAdapter.RomId] = OptionValue.From(v10);
        Equal(old.Message, adapter.CheckReady(GameAdapter.Original, values).Summary, "v1.0 is refused by name");
        Throws<NotSupportedException>(() => adapter.BuildLaunchPlan(GameAdapter.Original, values, true), "no resume");
    }

    private static void InstalledCopy()
    {
        var copy = Environment.GetEnvironmentVariable("FFMQ_TEST_GAME_COPY");
        if (string.IsNullOrEmpty(copy)) throw new SkipException("FFMQ_TEST_GAME_COPY not set");
        Check(!Path.GetFullPath(copy).TrimEnd('\\').EndsWith("\\FFMQ\\play", StringComparison.OrdinalIgnoreCase), "FFMQ_TEST_GAME_COPY must be a copy, not the install");
        var adapter = Adapter(copy);
        Equal(copy, adapter.StartupFolder, "the copy is the game folder");
        Equal(0, adapter.Catalog.Warnings.Count, "its manifests load: " + string.Join("; ", adapter.Catalog.Warnings));
        Console.WriteLine("      packages: " + string.Join(", ", adapter.Catalog.Packages.Select(p => $"{p.Id} {p.Version} ({p.Features.Count} features, page {p.Page})")));
        var snapshot = adapter.ReadSettings(GameAdapter.Original);
        Check(adapter.ReadProblem is null, "its files read: " + adapter.ReadProblem);
        foreach (var option in NativeConfig.Options) Console.WriteLine($"      {option.Id} = {snapshot.Values[option.Id].GetRawText()}");
        foreach (var field in adapter.Catalog.Fields) Console.WriteLine($"      {field.Option.Id} = {snapshot.Values[field.Option.Id].GetRawText()}");
        var ready = adapter.CheckReady(GameAdapter.Original, snapshot.Values);
        Console.WriteLine($"      ready: {ready.Ready} ({ready.Summary})");
        Console.WriteLine($"      ROM: {snapshot.Values[GameAdapter.RomId].GetString()}");

        // Apply one change and check only that line moved.
        var config = Path.Combine(copy, "config.ini");
        var before = File.ReadAllLines(config);
        var scale = snapshot.Values["video.scale"].GetInt32();
        Apply(adapter, values => values["video.scale"] = OptionValue.From(scale == 8 ? 7 : scale + 1));
        var after = File.ReadAllLines(config);
        Equal(before.Length, after.Length, "same number of lines");
        var changed = before.Zip(after).Where(pair => pair.First != pair.Second).ToList();
        Equal(1, changed.Count, "one line changed");
        Check(changed[0].Second.StartsWith("WindowScale", StringComparison.OrdinalIgnoreCase), "the WindowScale line: " + changed[0].Second);
        Apply(adapter, values => values["video.scale"] = OptionValue.From(scale));
        Check(File.ReadAllLines(config).SequenceEqual(before), "and back");

        // The game's own music script, run by the Tools page (no window: -Remove never asks for files).
        if (File.Exists(Path.Combine(copy, "import_music.ps1")) && adapter.Catalog.FeatureField("ffmq.music", "tracks") is { } music)
        {
            var remove = ((IGameTools)adapter).Tools.Single(tool => tool.Id == "music.remove");
            var messages = new List<string>();
            remove.RunAsync(new LauncherToolContext(GameAdapter.Original, adapter.ReadSettings(GameAdapter.Original).Values, null,
                new SyncProgress(messages), CancellationToken.None)).GetAwaiter().GetResult();
            Console.WriteLine("      music.remove said: " + string.Join(" / ", messages));
            Equal(false, adapter.ReadSettings(GameAdapter.Original).Values[music.Option.Id].GetBoolean(), "Replacement music is off after -Remove");
        }
    }

    private sealed class SyncProgress : IProgress<OperationProgress>
    {
        private readonly List<string> messages;
        public SyncProgress(List<string> messages) => this.messages = messages;
        public void Report(OperationProgress value) => messages.Add(value.Detail);
    }
}
