using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Serialization;

/// <summary>
/// One randomizer seed on disk: seeds\&lt;id&gt;\seed.json beside rom.sfc (the seed ROM, made on this PC from the player's
/// own ROM), spoiler.txt, gameinfo.txt and the game built for it (FinalFantasyMysticQuestSNESRecomp.exe with its own
/// saves\, config.ini and mods\). A seed is never made again with another randomizer version: its ROM is kept, which
/// is what keeps old seeds and their saves playable after an update.
/// </summary>
public sealed class RandoSeed
{
    public const string FileName = "seed.json", RomFile = "rom.sfc", SpoilerFile = "spoiler.txt", GameInfoFile = "gameinfo.txt";

    public int Format { get; set; } = 1;
    /// <summary>Randomizer version and commit the seed was made with (third_party/FFMQRando/PIN.txt).</summary>
    public string RandomizerVersion { get; set; } = "";
    public string RandomizerCommit { get; set; } = "";
    /// <summary>8 hex digits, upper case, as the website shows it.</summary>
    public string Seed { get; set; } = "";
    /// <summary>The resolved flag string: what the website's link carries and what the title hash is made from.</summary>
    public string Flags { get; set; } = "";
    /// <summary>The preset the flags came from, or empty for flags set by hand or pasted.</summary>
    public string Preset { get; set; } = "";
    /// <summary>Cosmetics (the website's Preferences) that were not the website's defaults, as Name=Value.</summary>
    public Dictionary<string, string> Cosmetics { get; set; } = new();
    /// <summary>The 8 letters on the title screen; everyone in a race must see the same.</summary>
    public string Hash { get; set; } = "";
    public string RomSha256 { get; set; } = "";
    public string RomCrc32 { get; set; } = "";
    public string RomMd5 { get; set; } = "";
    public string RomSha1 { get; set; } = "";
    /// <summary>Race settings: only mods that leave the game's rules alone (SeedRules.RaceOff are off).</summary>
    public bool Race { get; set; }
    /// <summary>The port version (VERSION) the seed's game was last built with.</summary>
    public string BuiltWith { get; set; } = "";
    public DateTime Created { get; set; }
    public DateTime? LastPlayed { get; set; }

    [JsonIgnore] public string Folder { get; set; } = "";
    [JsonIgnore] public string Id => Path.GetFileName(Folder);
    [JsonIgnore] public string RomPath => Path.Combine(Folder, RomFile);
    [JsonIgnore] public string ExePath => Path.Combine(Folder, GameProcess.ExeName);
    [JsonIgnore] public bool IsBuilt => File.Exists(ExePath);
    [JsonIgnore] public bool DefaultCosmetics => Cosmetics.Count == 0;

    /// <summary>The website link for this seed and flags (cosmetics are never part of a link).</summary>
    public string ShareLink => RandoLink.Format(Seed, Flags);

    /// <summary>The website's own file name for this ROM (GenerateButton.razor).</summary>
    public string SiteFileName => "FFMQR_" + RandomizerVersion + "_" + Seed + "_" + Flags + ".sfc";

    private static readonly JsonSerializerOptions Json = new() { WriteIndented = true };

    /// <summary>seeds\&lt;version&gt;-&lt;SEED&gt;-&lt;flags digest&gt;[-c&lt;cosmetics digest&gt;]: stable, file-name safe, one folder per distinct ROM.</summary>
    public static string MakeId(string version, string seed, string flags, IReadOnlyDictionary<string, string> cosmetics, bool race = false)
    {
        var id = version + "-" + seed + "-" + Digest(flags);
        if (cosmetics.Count > 0)
            id += "-c" + Digest(string.Join(";", cosmetics.OrderBy(p => p.Key, StringComparer.Ordinal).Select(p => p.Key + "=" + p.Value)));
        // A race game of a seed is its own game (other mods, own saves), never a switch on an existing one.
        if (race) id += "-race";
        return id;
    }

    private static string Digest(string text) =>
        Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(text)))[..10].ToLowerInvariant();

    public static RandoSeed? Load(string folder)
    {
        try
        {
            var path = Path.Combine(folder, FileName);
            if (!File.Exists(path) || new FileInfo(path).Length > 1024 * 1024) return null;
            var seed = JsonSerializer.Deserialize<RandoSeed>(File.ReadAllText(path, Encoding.UTF8), Json);
            if (seed is null || seed.Seed.Length == 0) return null;
            seed.Folder = folder;
            return seed;
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or JsonException) { return null; }
    }

    public void Save()
    {
        Directory.CreateDirectory(Folder);
        var path = Path.Combine(Folder, FileName);
        var temp = path + ".tmp";
        File.WriteAllText(temp, JsonSerializer.Serialize(this, Json), new UTF8Encoding(false));
        File.Move(temp, path, true);
    }

    /// <summary>Every seed in a seeds\ folder, most recently played or made first.</summary>
    public static List<RandoSeed> All(string seedsFolder)
    {
        var list = new List<RandoSeed>();
        if (!Directory.Exists(seedsFolder)) return list;
        foreach (var folder in Directory.EnumerateDirectories(seedsFolder))
            if (Load(folder) is { } seed) list.Add(seed);
        return list.OrderByDescending(s => s.LastPlayed ?? s.Created).ToList();
    }

    public string Describe()
    {
        var text = new StringBuilder();
        text.Append(Hash.Length > 0 ? Hash : "(no hash)").Append("  seed ").Append(Seed);
        text.Append("  ").Append(Preset.Length > 0 ? Preset : "custom flags");
        if (!DefaultCosmetics) text.Append("  custom cosmetics");
        if (Race) text.Append("  race");
        return text.ToString();
    }
}

/// <summary>
/// Website links and file names. The site reads ?s=SEED&amp;f=FLAGS from its URL (Index.razor, MakeParsableUriString),
/// also when they come after a #section, and names its files FFMQR_&lt;version&gt;_&lt;SEED&gt;_&lt;flags&gt;.sfc.
/// </summary>
public static class RandoLink
{
    public const string Site = "https://www.ffmqrando.net/";

    public sealed record Parsed(string? Seed, string? Flags, string? Version);

    public static string Format(string seed, string flags) => Site + "?s=" + seed + "&f=" + flags;

    /// <summary>A link, a bare flag string, a seed file name, or "SEED FLAGS". Null when it is none of these.</summary>
    public static Parsed? Parse(string? text)
    {
        if (string.IsNullOrWhiteSpace(text)) return null;
        text = text.Trim().Trim('"', '\'', '<', '>');
        // A file name: FFMQR_1.7.3_1A2B3C4D_OIwwGolut0gJ.sfc (also the spoiler log's name).
        var name = text[(text.LastIndexOfAny(new[] { '/', '\\' }) + 1)..];
        if (name.StartsWith("FFMQR_", StringComparison.OrdinalIgnoreCase))
        {
            // Windows hides ".sfc", so the name may come without it; the last dot is then the version's.
            var extension = Path.GetExtension(name);
            var stem = extension.Length > 1 && char.IsAsciiLetter(extension[1]) ? name[..^extension.Length] : name;
            var parts = stem.Split('_');
            // FFMQR, [Spoilers|GameInfo,] version, seed, flags (flags may contain '_').
            var at = 1;
            if (parts.Length > at && (parts[at].Equals("Spoilers", StringComparison.OrdinalIgnoreCase) || parts[at].Equals("GameInfo", StringComparison.OrdinalIgnoreCase))) at++;
            if (parts.Length >= at + 3 && IsSeed(parts[at + 1]))
            {
                var flags = string.Join("_", parts.Skip(at + 2));
                if (IsFlags(flags)) return new(Normalize(parts[at + 1]), flags, parts[at]);
            }
        }
        var q = text.IndexOf('?');
        if (q >= 0 && (text.Contains("s=", StringComparison.Ordinal) || text.Contains("f=", StringComparison.Ordinal)))
        {
            string? seed = null, flags = null;
            foreach (var pair in text[(q + 1)..].Split('&', '#'))
            {
                var eq = pair.IndexOf('=');
                if (eq <= 0) continue;
                var key = pair[..eq];
                var value = Uri.UnescapeDataString(pair[(eq + 1)..].Replace('+', ' ')).Trim();
                if (key == "s" && IsSeed(value)) seed = Normalize(value);
                else if (key == "f" && IsFlags(value)) flags = value;
            }
            if (seed is null && flags is null) return null;
            return new(seed, flags, text.Contains("dev.ffmqrando", StringComparison.OrdinalIgnoreCase) ? "dev" : null);
        }
        var words = text.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
        if (words.Length == 2 && IsSeed(words[0]) && IsFlags(words[1])) return new(Normalize(words[0]), words[1], null);
        if (words.Length == 1 && IsFlags(words[0]) && !IsSeed(words[0])) return new(null, words[0], null);
        if (words.Length == 1 && IsSeed(words[0])) return new(Normalize(words[0]), null, null);
        return null;
    }

    public static bool IsSeed(string value) =>
        value.Length is > 0 and <= 8 && value.All(Uri.IsHexDigit);

    /// <summary>The site's flag strings: URL-safe base64 with '~' for '=' (Flags.GenerateFlagString).</summary>
    public static bool IsFlags(string value) =>
        value.Length is >= 4 and <= 200 && value.All(c => char.IsAsciiLetterOrDigit(c) || c is '-' or '_' or '~');

    /// <summary>Left-padded to 8 digits and upper case, as the site does (Blob.FromHex(seed.PadLeft(8, '0'))).</summary>
    public static string Normalize(string seed) => seed.Trim().PadLeft(8, '0').ToUpperInvariant();

    public static string Roll()
    {
        Span<byte> bytes = stackalloc byte[4];
        RandomNumberGenerator.Fill(bytes);
        return Convert.ToHexString(bytes);
    }

    public static string Hex(uint value) => value.ToString("X8", CultureInfo.InvariantCulture);
}
