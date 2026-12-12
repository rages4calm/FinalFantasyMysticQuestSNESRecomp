using System.Globalization;
using System.Reflection;
using System.Security.Cryptography;
using System.Text;
using FFMQLib;
using RomUtilities;

/// <summary>
/// Makes seed ROMs with the official randomizer library, the way www.ffmqrando.net does (GenerateButton.razor):
/// Load, Validate, Randomize(seed, flags, preferences, no Archipelago), with beta off. Seeds come out byte-identical
/// to the website's for the same seed, flags and default cosmetics.
///
/// The library compares strings with the current culture: on a Turkish or Thai Windows it crashes or makes another
/// ROM. Every call runs on its own thread under the invariant culture, which reproduces the website exactly.
/// </summary>
public static class RandoGenerator
{
    public static string Version => Metadata.Version;
    public const string Commit = "94be51ff8f79ff42693611f3d6e026ed873b9a32";

    /// <summary>The website's default flags when it opens without a link: the SGL 2022 preset (Index.razor).</summary>
    public const string DefaultPreset = "sgl2022";

    public sealed record Result(byte[] Rom, string Flags, string Hash, string Spoiler, string GameInfo);

    /// <summary>
    /// The website's presets (third_party/FFMQRando/presets), embedded in the launcher as "randomizer-preset.NAME.yaml"
    /// so an update can never leave them behind: file names and their display names.
    /// </summary>
    public static IReadOnlyList<(string File, string Name)> Presets()
    {
        var list = new List<(string, string)>();
        foreach (var file in PresetFiles().OrderBy(f => f, StringComparer.OrdinalIgnoreCase))
        {
            var name = file;
            foreach (var line in PresetText(file).Split('\n').Take(20))
                if (line.TrimStart().StartsWith("name:", StringComparison.Ordinal)) { name = line.Split(':', 2)[1].Trim().Trim('"', '\''); break; }
            list.Add((file, Label(file, name)));
        }
        return list;
    }

    /// <summary>Readable names for the presets (their files only say "sgl2022"); the website's default is marked.</summary>
    private static string Label(string file, string name)
    {
        var known = file switch
        {
            "beginner" => "Beginner",
            "challenging" => "Challenging",
            "oops" => "Oops",
            "overworldshuffle" => "Overworld Shuffle",
            "quickplay" => "Quick Play",
            "solocompanion" => "Solo Companion",
            "zerodensity" => "Zero Density",
            _ when file.StartsWith("sgl", StringComparison.Ordinal) && file.Length == 7 => "SGL " + file[3..],
            _ when file.StartsWith("season", StringComparison.Ordinal) && file.Length == 10 => "Season " + file[6..],
            _ => name,
        };
        return file == DefaultPreset ? known + " (the website's default)" : known;
    }

    private const string PresetPrefix = "randomizer-preset.";

    private static IEnumerable<string> PresetFiles() =>
        typeof(RandoGenerator).Assembly.GetManifestResourceNames()
            .Where(n => n.StartsWith(PresetPrefix, StringComparison.Ordinal) && n.EndsWith(".yaml", StringComparison.Ordinal))
            .Select(n => n[PresetPrefix.Length..^".yaml".Length]);

    private static string PresetText(string file)
    {
        using var stream = typeof(RandoGenerator).Assembly.GetManifestResourceStream(PresetPrefix + file + ".yaml")
            ?? throw new InvalidOperationException("No randomizer preset named " + file + ".");
        using var reader = new StreamReader(stream, Encoding.UTF8);
        return reader.ReadToEnd();
    }

    /// <summary>The flag string a preset resolves to for this seed (weighted presets roll per seed, as on the site).</summary>
    public static string ResolvePreset(string presetFile, string seed) => Invariant(() =>
    {
        var flags = new Flags();
        flags.ReadYaml(PresetText(presetFile), Blob.FromHex(RandoLink.Normalize(seed)));
        return flags.GenerateFlagString();
    });

    /// <summary>Reads a flag string and writes it back: the canonical form, or an error for one the library cannot read.</summary>
    public static string Canonical(string flagString) => Invariant(() =>
    {
        var flags = new Flags();
        flags.ReadFlagString(flagString);
        var again = flags.GenerateFlagString();
        if (again != flagString)
            throw new InvalidDataException("These flags are not from randomizer " + Version + " (they read back as " + again + "). Check the version on the website.");
        return again;
    });

    public static Flags ReadFlags(string flagString) => Invariant(() => { var f = new Flags(); f.ReadFlagString(flagString); return f; });
    public static string WriteFlags(Flags flags) => Invariant(flags.GenerateFlagString);

    /// <summary>The 8 letters on the title screen: SHA-256 of the seed bytes and the flag string (Randomize.cs).</summary>
    public static string TitleHash(string seed, string flags) => Invariant(() =>
    {
        var data = Convert.FromHexString(RandoLink.Normalize(seed)).Concat(Encoding.UTF8.GetBytes(flags)).ToArray();
        return TitleScreen.EncodeTo32(SHA256.HashData(data)).Substring(0, 8);
    });

    /// <summary>The player's ROM as the library takes it: USA Rev 1 or 1.0, copier header removed. Anything else is refused.</summary>
    public static byte[] ReadInputRom(string path)
    {
        var check = RomCheck.Check(path);
        if (check.Kind is not (RomCheck.Kind.Rev1 or RomCheck.Kind.V10))
            throw new InvalidOperationException(check.Kind == RomCheck.Kind.Missing
                ? "Choose your Final Fantasy Mystic Quest (USA) ROM on the Game page and Apply first."
                : check.Message.Replace("this port needs Rev 1", "randomizer seeds take it too", StringComparison.Ordinal));
        var bytes = File.ReadAllBytes(path);
        if (bytes.Length % 1024 == 512) bytes = bytes[512..];
        return bytes;
    }

    /// <summary>Makes one seed ROM. Cosmetics are Preferences property names and values; empty = the website's defaults.</summary>
    public static Result Generate(byte[] inputRom, string seed, string flagString, IReadOnlyDictionary<string, string> cosmetics) => Invariant(() =>
    {
        var rom = new FFMQRom();
        rom.Load(inputRom);
        if (!rom.Validate()) throw new InvalidDataException("The randomizer did not accept this ROM. Use a clean Final Fantasy Mystic Quest (USA) dump.");
        rom.BackupOriginalData();
        rom.RestoreOriginalData();
        var flags = new Flags();
        flags.ReadFlagString(flagString);
        var preferences = new Preferences();
        foreach (var (name, value) in cosmetics) SetPreference(preferences, name, value);
        rom.beta = false;
        // The library prints debugging lines (item placement traces) to the console.
        var console = Console.Out;
        Console.SetOut(TextWriter.Null);
        try { rom.Randomize(Blob.FromHex(RandoLink.Normalize(seed)), flags, preferences, new ApConfigs()); }
        finally { Console.SetOut(console); }
        var output = rom.DataReadOnly.ToArray();
        return new Result(output, flags.GenerateFlagString(), TitleHash(seed, flags.GenerateFlagString()), rom.SpoilersText ?? "", rom.GameinfoText ?? "");
    });

    public static void SetPreference(Preferences preferences, string name, string value)
    {
        var property = typeof(Preferences).GetProperty(name, BindingFlags.Public | BindingFlags.Instance)
            ?? throw new InvalidDataException("Unknown cosmetic option " + name + ".");
        object converted = property.PropertyType == typeof(bool) ? bool.Parse(value)
            : property.PropertyType.IsEnum ? Enum.Parse(property.PropertyType, value)
            : property.PropertyType == typeof(ushort) ? ushort.Parse(value, value.StartsWith("0x", StringComparison.OrdinalIgnoreCase) ? NumberStyles.HexNumber : NumberStyles.Integer, CultureInfo.InvariantCulture)
            : property.PropertyType == typeof(string) ? value
            : throw new InvalidDataException("Cosmetic option " + name + " cannot be set here.");
        if (converted is ushort && value.StartsWith("0x", StringComparison.OrdinalIgnoreCase))
            converted = ushort.Parse(value[2..], NumberStyles.HexNumber, CultureInfo.InvariantCulture);
        property.SetValue(preferences, converted);
    }

    /// <summary>The website's default for a cosmetic option, as text.</summary>
    public static string PreferenceDefault(string name) =>
        typeof(Preferences).GetProperty(name)?.GetValue(new Preferences())?.ToString() ?? "";

    /// <summary>Runs on a thread of its own under the invariant culture and returns its result (or its exception).</summary>
    public static T Invariant<T>(Func<T> work)
    {
        T? result = default;
        Exception? failure = null;
        var thread = new Thread(() =>
        {
            CultureInfo.CurrentCulture = CultureInfo.InvariantCulture;
            CultureInfo.CurrentUICulture = CultureInfo.InvariantCulture;
            try { result = work(); }
            catch (Exception error) { failure = error; }
        }, 64 * 1024 * 1024) { IsBackground = true, Name = "randomizer" };
        thread.Start();
        thread.Join();
        if (failure is not null) System.Runtime.ExceptionServices.ExceptionDispatchInfo.Capture(failure).Throw();
        return result!;
    }
}
