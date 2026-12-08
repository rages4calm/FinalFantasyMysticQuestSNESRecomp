using System.Globalization;
using System.Text;
using System.Text.Json;
using Companion.Launcher.Core;
using Companion.Launcher.Input;
using Companion.Launcher.RetroAchievements;

/// <summary>
/// Final Fantasy Mystic Quest on the Companion launcher. The launcher's own choices (game folder, ROM, what Play does)
/// are kept in its settings.json; everything else is the game's own files in the game folder, read fresh each time:
/// config.ini and widescreen.txt for Display, Audio and RetroAchievements, and mods/preloaded/state.toml for Mods and
/// Cheats. The Mods and Cheats pages are built from the game's mod manifests when the launcher opens.
/// </summary>
public sealed class GameAdapter : JsonGameAdapterBase, IRetroAchievementsGame, IControllerAwareGame, IGameSaves, IGameTools, IGameDiagnostics
{
    public const string GameId = "final-fantasy-mystic-quest";
    public const string FolderId = "game.folder", RomId = "rom.path";
    public const string RomConfigFile = "rom.cfg", TokenFile = "retroachievements.token";
    public static readonly ProfileDescriptor Original = new("original", "USA Rev 1", "original");
    // "launch.mode" (Play could open the game's own recomp-ui launcher) was removed in 0.3.8: the Companion is the only
    // launcher a player meets. A saved value is kept in settings.json untouched and ignored.
    private static readonly string[] LauncherKeys = { FolderId, RomId };

    public ModCatalog Catalog { get; }
    /// <summary>The game folder the launcher opened on: the one the Mods and Cheats pages describe.</summary>
    public string StartupFolder { get; }

    private sealed record Startup(string DataRoot, string Folder, ModCatalog Catalog, GameDefinition Definition);

    /// <param name="dataRoot">Where the launcher keeps its own files. Default: COMPANION_DATA_ROOT, else the shared Companion folder.</param>
    /// <param name="gameFolder">The game folder to use instead of the saved one (the --game argument).</param>
    public GameAdapter(string? dataRoot = null, string? gameFolder = null) : this(Prepare(dataRoot, gameFolder)) { }

    private GameAdapter(Startup startup) : base(startup.Definition, new[] { Original }, startup.DataRoot)
    {
        StartupFolder = startup.Folder;
        Catalog = startup.Catalog;
    }

    private static Startup Prepare(string? dataRoot, string? gameFolder)
    {
        var root = Path.GetFullPath(dataRoot ?? Environment.GetEnvironmentVariable("COMPANION_DATA_ROOT") ?? CompanionDataPaths.DesktopRoot());
        string? saved = null;
        try
        {
            var settings = new JsonSettingsStore(Path.Combine(Identity.ProfileDirectory(root, GameId, Original), "settings.json")).Read();
            saved = Text(settings.Values, FolderId);
        }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or JsonException) { }
        var folder = FindGameFolder(gameFolder, saved);
        var catalog = Usable(folder) ? ModCatalog.Load(folder) : ModCatalog.Empty(folder);
        return new(root, folder, catalog, BuildDefinition(folder, catalog));
    }

    /// <summary>
    /// The --game folder if given; else the saved one if it still holds the game; else the folder this launcher sits in,
    /// or one a few levels above it, that holds the game; else whatever was saved.
    /// </summary>
    public static string FindGameFolder(string? requested, string? saved, string? launcherFolder = null)
    {
        // A release pack's settings and saves are those of the game built into its build\ folder.
        if (!string.IsNullOrWhiteSpace(requested)) return SetupPack.GameFolder(Path.GetFullPath(requested));
        if (HoldsGame(saved)) return SetupPack.GameFolder(Path.GetFullPath(saved!));
        for (var directory = new DirectoryInfo(launcherFolder ?? AppContext.BaseDirectory); directory is not null; directory = directory.Parent)
            if (HoldsGame(directory.FullName)) return SetupPack.GameFolder(directory.FullName);
        return saved is { Length: > 0 } && Path.IsPathFullyQualified(saved) ? saved : "";
    }

    public static bool HoldsGame(string? folder) =>
        folder is { Length: > 0 } && Path.IsPathFullyQualified(folder) && (File.Exists(Path.Combine(folder, GameProcess.ExeName)) || SetupPack.IsPack(folder));

    private static bool Usable(string? folder) => folder is { Length: > 0 } && Path.IsPathFullyQualified(folder) && Directory.Exists(folder);

    private static GameDefinition BuildDefinition(string folder, ModCatalog catalog)
    {
        var options = new List<OptionDefinition>
        {
            new(FolderId, "Game", "Game folder", OptionKind.Text, OptionValue.From(folder),
                "The folder holding " + GameProcess.ExeName + ". Its config.ini, mods and saves are the ones changed here. Already set when the launcher sits in that folder."),
            new(RomId, "Game", "Your ROM", OptionKind.Text, OptionValue.From(DefaultRom(folder)),
                "The full path to your own Final Fantasy - Mystic Quest (USA) (Rev 1) ROM. It is checked, never copied. The first 1992 printing (v1.0) does not work with this port."),
        };
        options.AddRange(NativeConfig.Options);
        options.AddRange(catalog.Fields.Select(field => field.Option));
        var description = new StringBuilder("SNES recomp port · USA Rev 1");
        var packages = catalog.Packages.Count;
        if (packages > 0) description.Append(" · ").Append(packages).Append(packages == 1 ? " mod package" : " mod packages");
        foreach (var warning in catalog.Warnings) description.Append(" · Not shown: ").Append(warning);
        return new(GameId, "Final Fantasy Mystic Quest", description.ToString(), options, HasSetup: true,
            Branding: new("#0D1530", "#1A2650", "#F2C75C", "#F4F1E8", "#AAB3CC"));
    }

    /// <summary>The ROM to suggest: whichever of rom.cfg's path and the usual file name in the game folder is Rev 1; else the first that exists.</summary>
    public static string DefaultRom(string folder)
    {
        if (!Usable(folder)) return "";
        var candidates = new List<string>();
        try
        {
            var cached = Path.Combine(folder, RomConfigFile);
            if (File.Exists(cached) && new FileInfo(cached).Length < 8192 &&
                File.ReadAllLines(cached).Select(line => line.Trim().Trim('"')).FirstOrDefault(line => line.Length > 0) is { } line && Path.IsPathFullyQualified(line))
                candidates.Add(line);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or ArgumentException) { }
        candidates.Add(Path.Combine(folder, RomCheck.FileName));
        return candidates.FirstOrDefault(path => RomCheck.Check(path).Kind == RomCheck.Kind.Rev1)
            ?? candidates.FirstOrDefault(File.Exists) ?? candidates[^1];
    }

    // ---------------------------------------------------------------- settings

    public override SettingsSnapshot ReadSettings(ProfileDescriptor profile)
    {
        var stored = base.ReadSettings(profile);
        var values = new Dictionary<string, JsonElement>(StringComparer.Ordinal);
        var folder = Text(stored.Values, FolderId) ?? StartupFolder;
        values[FolderId] = OptionValue.From(folder);
        values[RomId] = OptionValue.From(Text(stored.Values, RomId) ?? DefaultRom(folder));
        string nativeRevision = "none", stateRevision = "none";
        configProblem = stateProblem = null;
        if (Usable(folder))
        {
            try
            {
                var (native, revision) = NativeConfig.Read(folder);
                foreach (var pair in native) values[pair.Key] = pair.Value;
                nativeRevision = revision;
            }
            catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or DecoderFallbackException)
            {
                configProblem = "Cannot read config.ini: " + error.Message;
                nativeRevision = "unreadable";
            }
            try
            {
                foreach (var pair in Catalog.ReadValues(folder, out stateRevision)) values[pair.Key] = pair.Value;
            }
            catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or DecoderFallbackException)
            {
                stateProblem = "Cannot read mods/preloaded/state.toml: " + error.Message;
                stateRevision = "unreadable";
            }
        }
        // Anything not read (no game folder yet, an unreadable file) shows its default.
        foreach (var option in Definition.Options) values.TryAdd(option.Id, option.DefaultValue.Clone());
        var fingerprint = Usable(folder) ? ModCatalog.CurrentFingerprint(folder) : "none";
        var combined = string.Join("|", stored.Revision, folder, nativeRevision, stateRevision, fingerprint);
        return new(values, ModCatalog.Hash(Encoding.UTF8.GetBytes(combined)));
    }

    private string? configProblem, stateProblem;
    /// <summary>Why the last read could not see one of the game's files, or null.</summary>
    public string? ReadProblem => configProblem is null ? stateProblem : stateProblem is null ? configProblem : configProblem + " " + stateProblem;

    public override IReadOnlyList<string> ValidateCustom(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values)
    {
        var errors = new List<string>();
        if (!values.TryGetValue(FolderId, out var folder) || !Path.IsPathFullyQualified(folder.GetString() ?? ""))
            errors.Add("Game folder: enter the full path of the folder holding " + GameProcess.ExeName + ".");
        if (!values.TryGetValue(RomId, out var rom) || !Path.IsPathFullyQualified(rom.GetString() ?? ""))
            errors.Add("Your ROM: enter the full path of your (USA) (Rev 1) ROM.");
        errors.AddRange(Catalog.Validate(values));
        return errors;
    }

    public override void ApplySettings(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values, string expectedRevision)
    {
        var errors = OptionValidation.Validate(Definition, values).Concat(ValidateCustom(profile, values)).ToArray();
        if (errors.Length > 0) throw new SettingsValidationException(errors);
        Directory.CreateDirectory(ProfileDirectory(profile));
        using var gate = new FileStream(Path.Combine(ProfileDirectory(profile), "game-files.lock"), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None);
        var current = ReadSettings(profile);
        if (current.Revision != expectedRevision) throw new SettingsConflictException();

        // The launcher's own file: its three keys, plus anything else a newer launcher saved there.
        var stored = base.ReadSettings(profile);
        var json = stored.Values.Where(pair => !Definition.Options.Any(option => option.Id == pair.Key) || LauncherKeys.Contains(pair.Key))
            .ToDictionary(pair => pair.Key, pair => pair.Value.Clone(), StringComparer.Ordinal);
        foreach (var key in LauncherKeys)
            // A value never chosen stays unsaved, so it keeps following the game folder.
            if (stored.Values.ContainsKey(key) || !Same(values[key], current.Values[key])) json[key] = values[key].Clone();
        var jsonChanged = json.Count != stored.Values.Count || json.Any(pair => !stored.Values.TryGetValue(pair.Key, out var old) || !Same(old, pair.Value));
        void WriteJson() { if (jsonChanged) Store(profile).Write(json, stored.Revision); }

        var folder = values[FolderId].GetString()!;
        // A different game folder: save the choice only. Its own settings are read from it next, not overwritten with these.
        if (!SamePath(folder, current.Values[FolderId].GetString()))
        {
            WriteJson();
            return;
        }

        var nativeChanged = NativeConfig.Options.Any(option => !Same(values[option.Id], current.Values[option.Id]));
        var modsChanged = Catalog.Fields.Any(field => !Same(values[field.Option.Id], current.Values[field.Option.Id]));
        if (nativeChanged || modsChanged)
        {
            if (!HoldsGame(folder)) throw new InvalidOperationException($"There is no {GameProcess.ExeName} in {folder}. Set the Game folder first.");
            // A file that could not be read is never overwritten from defaults.
            if (nativeChanged && configProblem is not null) throw new InvalidOperationException(configProblem);
            if (modsChanged && stateProblem is not null) throw new InvalidOperationException(stateProblem);
            if (GameProcess.IsRunning(folder))
                throw new InvalidOperationException("Close the game before changing its settings, mods or cheats here. The game saves its own settings when it closes, which would undo these.");
        }
        if (modsChanged && (!SamePath(folder, Catalog.Folder) || ModCatalog.CurrentFingerprint(folder) != Catalog.Fingerprint))
            throw new InvalidOperationException("The game's mod packages changed since the launcher opened. Close and reopen the launcher, then change Mods or Cheats.");

        var edits = new List<FileEdit>();
        if (nativeChanged) edits.AddRange(NativeConfig.Plan(folder, current.Values, values));
        if (modsChanged)
        {
            var store = new NativeFileStore(ModCatalog.StatePath(folder));
            var (bytes, revision) = store.Read();
            if (Catalog.Edit(bytes, current.Values, values) is { } updated) edits.Add(new(store.FilePath, bytes, revision, updated));
        }
        Commit(edits, WriteJson);
    }

    /// <summary>Writes every file, then <paramref name="last"/>. If any step fails, the files already written are put back.</summary>
    internal static void Commit(IReadOnlyList<FileEdit> edits, Action last)
    {
        var done = new List<(FileEdit Edit, string Revision)>();
        try
        {
            foreach (var edit in edits)
            {
                new NativeFileStore(edit.Path).Write(edit.Updated, edit.Revision);
                done.Add((edit, NativeFileStore.Revision(edit.Updated)));
            }
            last();
        }
        catch
        {
            foreach (var (edit, revision) in Enumerable.Reverse(done))
                try
                {
                    if (edit.Original is not null) new NativeFileStore(edit.Path).Write(edit.Original, revision);
                    else if (File.Exists(edit.Path) && NativeFileStore.Revision(File.ReadAllBytes(edit.Path)) == revision) File.Delete(edit.Path);
                }
                catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
            throw;
        }
    }

    public override Readiness CheckReady(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values)
    {
        var folder = values.TryGetValue(FolderId, out var f) ? f.GetString() ?? "" : "";
        if (!HoldsGame(folder)) return new(false, $"Set the Game folder on the Game page to the folder holding {GameProcess.ExeName}, then Apply.");
        var rom = RomCheck.Check(values.TryGetValue(RomId, out var r) ? r.GetString() ?? "" : "");
        if (rom.Kind != RomCheck.Kind.Rev1) return new(false, rom.Message);
        if (SetupPack.Find(folder) is { } pack && SetupPack.NeedsRebuild(pack))
            return new(false, File.Exists(Path.Combine(pack, SetupPack.BuildFolder, GameProcess.ExeName))
                ? "This release has not been built yet. Open Game setup and press Run setup (a few minutes, once per update); your saves stay."
                : "Your ROM is ready. Open Game setup and press Run setup to build the game (a few minutes, only the first time and after updates).");
        var summary = new StringBuilder(rom.Message);
        if (!SamePath(folder, Catalog.Folder) || ModCatalog.CurrentFingerprint(folder) != Catalog.Fingerprint)
            summary.Append(" The game's mods changed: reopen the launcher to see them.");
        if (ReadProblem is not null) summary.Append(' ').Append(ReadProblem);
        return new(true, summary.ToString());
    }

    public override LaunchPlan BuildLaunchPlan(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values, bool resume)
    {
        if (resume) throw new NotSupportedException("This game has no resume.");
        var ready = CheckReady(profile, values);
        if (!ready.Ready) throw new InvalidOperationException(ready.Summary);
        var folder = values[FolderId].GetString()!;
        // A pack's game is the one built into build\ (the folder setting can still name the pack itself right after
        // the first build, until the launcher reopens on build\).
        if (SetupPack.Find(folder) is { } built) folder = Path.Combine(built, SetupPack.BuildFolder);
        var arguments = new[] { "--no-launcher", "--rom", values[RomId].GetString()! };
        // A developer's own copy keeps a playtest wrapper beside the game (it logs the session, inputs, interpreted
        // code and frame times, then writes the gap report). Release builds never ship it, so players start the
        // game itself and nothing is logged.
        var playtest = Path.Combine(folder, PlaytestScript);
        if (File.Exists(playtest)) return new(playtest, folder, arguments);
        return new(Path.Combine(folder, GameProcess.ExeName), folder, arguments);
    }

    /// <summary>Raised on the calling thread after Game setup built the game (Program reopens the launcher on build\).</summary>
    public event Action? SetupFinished;

    /// <summary>Game setup: builds the game into build\ from the player's ROM, with progress here and no other window.</summary>
    public override async Task SetupAsync(ProfileDescriptor profile, IProgress<OperationProgress>? progress, CancellationToken cancellationToken)
    {
        var values = ReadSettings(profile).Values;
        var folder = values.TryGetValue(FolderId, out var f) ? f.GetString() ?? "" : "";
        var pack = SetupPack.Find(folder) ?? throw new InvalidOperationException(
            "Game setup builds a release folder (the one with SOURCE_REVISIONS and the setup folder). This game folder is not one; it is played as it is.");
        var romPath = values.TryGetValue(RomId, out var r) ? r.GetString() ?? "" : "";
        var rom = RomCheck.Check(romPath);
        if (rom.Kind != RomCheck.Kind.Rev1) throw new InvalidOperationException(rom.Message + " Choose your ROM on the Game page and Apply, then run setup.");
        if (GameProcess.IsRunning(Path.Combine(pack, SetupPack.BuildFolder))) throw new InvalidOperationException("Close the game first: it is being rebuilt.");
        progress?.Report(new("Starting the build…", 0));
        await SetupPack.BuildAsync(pack, Path.GetFullPath(romPath), progress, cancellationToken).ConfigureAwait(true);
        progress?.Report(new("The game is built. Press Play.", 1));
        SetupFinished?.Invoke();
    }

    /// <summary>The playtest wrapper that only a developer's own game folder has.</summary>
    public const string PlaytestScript = "FFMQ Playtest.cmd";

    /// <summary>The game folder in the saved launcher settings (Apply has to happen before a new one is used).</summary>
    public string CurrentFolder(ProfileDescriptor profile)
    {
        try { return Text(base.ReadSettings(profile).Values, FolderId) ?? StartupFolder; }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or JsonException) { return StartupFolder; }
    }

    private static string? Text(IReadOnlyDictionary<string, JsonElement> values, string key) =>
        values.TryGetValue(key, out var value) && value.ValueKind == JsonValueKind.String ? value.GetString() : null;

    private static bool Same(JsonElement a, JsonElement b) => a.GetRawText() == b.GetRawText();

    public static bool SamePath(string? a, string? b)
    {
        if (string.IsNullOrEmpty(a) || string.IsNullOrEmpty(b)) return string.IsNullOrEmpty(a) && string.IsNullOrEmpty(b);
        try { return string.Equals(Path.GetFullPath(a).TrimEnd('\\', '/'), Path.GetFullPath(b).TrimEnd('\\', '/'), StringComparison.OrdinalIgnoreCase); }
        catch (Exception error) when (error is ArgumentException or NotSupportedException or PathTooLongException) { return false; }
    }

    // ---------------------------------------------------------------- RetroAchievements

    public string RaClientName => "FinalFantasyMysticQuestCompanion";

    /// <summary>retroachievements.token beside the game, where the game reads it.</summary>
    public IRaCredentialStore CredentialStore(ProfileDescriptor profile)
    {
        var folder = CurrentFolder(profile);
        return new TokenFileStore(Path.Combine(Usable(folder) ? folder : AppContext.BaseDirectory, TokenFile));
    }

    /// <summary>Game 909 is the Rev 1 set; any other ROM has none (and the game refuses it anyway).</summary>
    public RaGameReference? GameFor(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values)
    {
        var rom = RomCheck.Check(values.TryGetValue(RomId, out var r) ? r.GetString() ?? "" : "");
        return rom.Kind == RomCheck.Kind.Rev1 ? new("Final Fantasy Mystic Quest", RomCheck.RetroAchievementsGameId, rom.Identity!.Md5) : null;
    }

    public string? BlockedReason(ProfileDescriptor profile, IReadOnlyDictionary<string, JsonElement> values)
    {
        var enabled = Catalog.Fields.Where(field => field.Setting is null && values.TryGetValue(field.Option.Id, out var on) && on.ValueKind == JsonValueKind.True)
            .Select(field => (field.Package.Id, field.Feature.Id, field.Feature.Name));
        return AchievementRules.Reason(enabled) is { } reason ? reason + ", so the game turns RetroAchievements off for the session. Turn it off to earn achievements." : null;
    }

    /// <summary>Tests hand in a fake server here; the real launcher uses the SDK's client.</summary>
    public HttpMessageHandler? RaHttpHandler { get; init; }
    public Uri? RaEndpoint { get; init; }

    // ---------------------------------------------------------------- controllers

    private static readonly IReadOnlyList<InputActionDefinition> Actions = SnesRecompGamepadMap.SnesActions();
    public IReadOnlyList<InputActionDefinition> InputActions => Actions;
    public string ControllerConfigurationPath(ProfileDescriptor profile) => Path.Combine(DataRoot, GameId, "controllers.json");
    public IEnumerable<string> Sdl3SearchDirectories => Usable(StartupFolder) ? new[] { StartupFolder } : Array.Empty<string>();
    /// <summary>The game reads one pad map and one stick deadzone for player 1; nothing per controller, no rumble.</summary>
    public ControllerRuntimeFeatures RuntimeFeatures => new(Vibration: false, StickShaping: true, PerDeviceProfiles: false);

    /// <summary>Starts from the game's own [GamepadMap] Controls and deadzone, so the first look matches what the game does now.</summary>
    public ControllerConfiguration? ImportExisting(ProfileDescriptor profile)
    {
        var folder = CurrentFolder(profile);
        if (!Usable(folder)) return null;
        try
        {
            var (document, _) = new NativeFileStore(Path.Combine(folder, NativeConfig.ConfigFile)).ReadIni();
            if (document is null) return null;
            var configuration = ControllerConfiguration.CreateDefault(Actions);
            if (document.Get("GamepadMap", "Controls") is { Length: > 0 } controls)
                foreach (var (id, bindings) in SnesRecompGamepadMap.Read(StripComment(controls), SnesRecompGamepadMap.SnesActionIds()))
                    configuration.DefaultProfile.Bindings[id] = bindings;
            if (Deadzone(document) is { } deadzone)
            {
                var index = configuration.Profiles.IndexOf(configuration.DefaultProfile);
                configuration.Profiles[index] = configuration.DefaultProfile with { LeftStick = configuration.DefaultProfile.LeftStick with { InnerDeadzone = deadzone } };
            }
            return configuration;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or FormatException or DecoderFallbackException or InvalidDataException) { return null; }
    }

    /// <summary>The game's deadzone as a fraction: [Controller] DeadzoneP1 (a percent) wins over [GamepadMap] GamepadDeadzone (0–32767), as in config.c.</summary>
    private static double? Deadzone(IniDocument document)
    {
        if (document.Get("Controller", "DeadzoneP1") is { } percentText && int.TryParse(StripComment(percentText), NumberStyles.None, CultureInfo.InvariantCulture, out var percent) && percent <= 100)
            return Math.Min(percent / 100.0, 0.9);
        if (document.Get("GamepadMap", "GamepadDeadzone") is { } rawText && int.TryParse(StripComment(rawText), NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var raw))
        {
            if (raw == 10000) raw = 3277;   // the old generated default, which the game reads as 10%
            return Math.Clamp(raw / 32767.0, 0, 0.9);
        }
        return null;
    }

    /// <summary>Writes [GamepadMap] Controls and the deadzone into config.ini. Nothing else in the file changes.</summary>
    public void ExportToRuntime(ProfileDescriptor profile, ControllerConfiguration configuration)
    {
        var folder = CurrentFolder(profile);
        if (!HoldsGame(folder)) throw new InvalidOperationException($"There is no {GameProcess.ExeName} in {folder}. Set the Game folder first.");
        if (GameProcess.IsRunning(folder)) throw new InvalidOperationException("Close the game before changing controller buttons here. The game saves its own settings when it closes, which would undo these.");
        var store = new NativeFileStore(Path.Combine(folder, NativeConfig.ConfigFile));
        var (bytes, revision) = store.Read();
        if (bytes is null) throw new InvalidOperationException("Start the game once so it creates config.ini, then change controller buttons here.");
        var document = IniDocument.FromBytes(bytes);
        var existing = document.Get("GamepadMap", "Controls") ?? "";
        // Keep the shoulder spelling the file already uses (the game writes Lb and Rb).
        var shoulderAsLb = existing.Length == 0 || existing.Contains("Lb", StringComparison.OrdinalIgnoreCase) || existing.Contains("Rb", StringComparison.OrdinalIgnoreCase);
        var profileToWrite = configuration.DefaultProfile;
        document.Set("GamepadMap", "Controls", SnesRecompGamepadMap.Write(profileToWrite, SnesRecompGamepadMap.SnesActionIds(), shoulderAsLb));
        document.Set("GamepadMap", "GamepadDeadzone", SnesRecompGamepadMap.Deadzone(profileToWrite).ToString(CultureInfo.InvariantCulture));
        // DeadzoneP1 overrides GamepadDeadzone, so it must say the same thing.
        document.Set("Controller", "DeadzoneP1", ((int)Math.Round(Math.Clamp(profileToWrite.LeftStick.InnerDeadzone, 0, 0.9) * 100)).ToString(CultureInfo.InvariantCulture));
        store.Write(document.ToBytes(), revision);
    }

    private static string StripComment(string value)
    {
        var cut = value.IndexOfAny(new[] { '#', ';' });
        return (cut < 0 ? value : value[..cut]).Trim();
    }

    // ---------------------------------------------------------------- saves, logs, tools

    public IReadOnlyList<string> SaveSources(ProfileDescriptor profile) => new[] { Path.Combine(CurrentFolder(profile), "saves") };
    public string BackupDirectory(ProfileDescriptor profile) => Path.Combine(DataRoot, GameId, "save-backups");
    public string? LogDirectory(ProfileDescriptor profile) => Path.Combine(CurrentFolder(profile), "diagnostics");

    public IReadOnlyList<LauncherTool> Tools => new[] { RomTool() }.Concat(MusicPack.Tools(this)).ToArray();

    /// <summary>Tools: pick the ROM with a file dialog instead of typing its path on the Game page.</summary>
    private LauncherTool RomTool() => new("rom.choose", "Choose your ROM",
        "Browse to your Final Fantasy - Mystic Quest (USA) (Rev 1) ROM. It is checked and saved as the ROM on the Game page; it is never copied.",
        ChooseRomAsync);

    private Task ChooseRomAsync(LauncherToolContext context)
    {
        string path;
        var current = Text(context.Values, RomId) ?? "";
        string? start = null;
        try { start = Path.IsPathFullyQualified(current) ? Path.GetDirectoryName(current) : null; } catch (ArgumentException) { }
        using (var dialog = new System.Windows.Forms.OpenFileDialog
        {
            Title = "Choose your Final Fantasy - Mystic Quest (USA) (Rev 1) ROM",
            Filter = "SNES ROMs (*.sfc;*.smc)|*.sfc;*.smc|All files (*.*)|*.*",
            CheckFileExists = true,
            InitialDirectory = start is not null && Directory.Exists(start) ? start : "",
        })
        {
            if (dialog.ShowDialog(context.Owner as System.Windows.Forms.IWin32Window) != System.Windows.Forms.DialogResult.OK)
                throw new OperationCanceledException();
            path = dialog.FileName;
        }
        var check = RomCheck.Check(path);
        if (check.Kind != RomCheck.Kind.Rev1) throw new InvalidOperationException(check.Message);
        var snapshot = ReadSettings(context.Profile);
        var values = new Dictionary<string, JsonElement>(snapshot.Values, StringComparer.Ordinal) { [RomId] = OptionValue.From(path) };
        ApplySettings(context.Profile, values, snapshot.Revision);
        return Task.CompletedTask;
    }
}
