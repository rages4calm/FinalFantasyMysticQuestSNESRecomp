using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Companion.Launcher.Core;

/// <summary>
/// The game's mod packages, read from mods/preloaded/packages/&lt;id&gt;/&lt;version&gt;/manifest.toml exactly the way
/// snesrecomp's runner reads them (runner/src/mod_runtime.cpp), so whatever package the game ships shows up here
/// with no launcher change. Each feature becomes an on/off option and each of its settings an option beside it.
/// Packages whose id ends in ".cheats" go on the Cheats page; everything else goes on the Mods page.
/// </summary>
public sealed record ModChoice(string Value, string Label);
public sealed record ModSetting(string Id, string Label, string Description, string Type, string Default, long Minimum, long Maximum, long Step, IReadOnlyList<ModChoice> Choices);
public sealed record ModFeature(string Id, string Name, string Description, string Group, bool DefaultEnabled, bool Experimental,
    IReadOnlyList<string> Requires, IReadOnlyList<string> DistinctOptions, IReadOnlyList<string> Plugins, IReadOnlyList<ModSetting> Settings);
public sealed record ModPackage(string Id, string Version, string Name, string Description, IReadOnlyList<ModFeature> Features, string ManifestPath)
{
    public bool IsCheats => Id.EndsWith(".cheats", StringComparison.Ordinal);
    public string Page => IsCheats ? ModCatalog.CheatsSection : ModCatalog.ModsSection;
}

/// <summary>One launcher option and what it stands for in state.toml: a feature's on/off, or one of its settings.</summary>
public sealed record ModField(ModPackage Package, ModFeature Feature, ModSetting? Setting, OptionDefinition Option);

public sealed class ModCatalog
{
    public const string ModsSection = "Mods", CheatsSection = "Cheats";
    private const int MaximumManifestBytes = 1024 * 1024;

    public string Folder { get; }
    public IReadOnlyList<ModPackage> Packages { get; }
    public IReadOnlyList<ModField> Fields { get; }
    public IReadOnlyList<string> Warnings { get; }
    /// <summary>Digest of every manifest that was considered. A different value means the game's mods changed.</summary>
    public string Fingerprint { get; }

    private readonly Dictionary<string, ModField> byOption;

    private ModCatalog(string folder, IReadOnlyList<ModPackage> packages, IReadOnlyList<string> warnings, string fingerprint)
    {
        Folder = folder; Packages = packages; Warnings = warnings; Fingerprint = fingerprint;
        var fields = new List<ModField>();
        var used = new HashSet<string>(StringComparer.Ordinal);
        // Non-cheat packages first, then cheats; inside each, by package id, then manifest order.
        foreach (var package in packages.OrderBy(p => p.IsCheats).ThenBy(p => p.Id, StringComparer.Ordinal))
            foreach (var feature in package.Features)
            {
                fields.Add(new(package, feature, null, FeatureOption(package, feature, UniqueId(used, "mod." + package.Id + "." + feature.Id))));
                foreach (var setting in feature.Settings)
                    fields.Add(new(package, feature, setting, SettingOption(package, feature, setting, UniqueId(used, "mod." + package.Id + "." + feature.Id + ".set." + setting.Id))));
            }
        Fields = fields;
        byOption = fields.ToDictionary(field => field.Option.Id, StringComparer.Ordinal);
    }

    public static ModCatalog Empty(string folder) => new(folder, Array.Empty<ModPackage>(), Array.Empty<string>(), Digest(folder, Array.Empty<string>()));

    public bool TryGet(string optionId, out ModField field) => byOption.TryGetValue(optionId, out field!);
    public ModField? FeatureField(string packageId, string featureId) =>
        Fields.FirstOrDefault(field => field.Setting is null && field.Package.Id == packageId && field.Feature.Id == featureId);

    public static string PackagesRoot(string gameFolder) => Path.Combine(gameFolder, "mods", "preloaded", "packages");
    public static string StatePath(string gameFolder) => Path.Combine(gameFolder, "mods", "preloaded", "state.toml");

    // ---------------------------------------------------------------- loading

    /// <summary>Reads every package. A package that cannot be read is left out and named in <see cref="Warnings"/>.</summary>
    public static ModCatalog Load(string gameFolder)
    {
        var packages = new List<ModPackage>();
        var warnings = new List<string>();
        var considered = new List<string>();
        var root = PackagesRoot(gameFolder);
        if (!Directory.Exists(root)) return new(gameFolder, packages, warnings, Digest(gameFolder, considered));
        var selectedVersions = SelectedVersions(gameFolder);
        foreach (var packageDirectory in Directory.EnumerateDirectories(root).OrderBy(path => path, StringComparer.Ordinal))
        {
            var id = Path.GetFileName(packageDirectory);
            // Same rule as the runner: a version folder counts when it holds manifest.toml.
            var versions = Directory.EnumerateDirectories(packageDirectory)
                .Where(directory => File.Exists(Path.Combine(directory, "manifest.toml")))
                .Select(Path.GetFileName).OfType<string>().OrderBy(name => name, StringComparer.Ordinal).ToList();
            if (versions.Count == 0) continue;
            // The runner uses the version state.toml names when it is installed, otherwise the last one in ordinal order.
            var version = selectedVersions.TryGetValue(id, out var chosen) && versions.Contains(chosen) ? chosen : versions[^1];
            var manifest = Path.Combine(packageDirectory, version, "manifest.toml");
            try
            {
                var bytes = ReadBounded(manifest, MaximumManifestBytes) ?? throw new FileNotFoundException("manifest.toml is missing.");
                considered.Add(id + "/" + version + ":" + Hash(bytes));
                var package = ParseManifest(Decode(bytes), manifest);
                if (package.Id != id || package.Version != version) throw new InvalidDataException("its folder does not match the manifest's id and version");
                packages.Add(package);
            }
            catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or DecoderFallbackException)
            {
                considered.Add(id + "/" + version + ":unreadable");
                warnings.Add($"{id} {version} could not be read ({error.Message})");
            }
        }
        return new(gameFolder, packages, warnings, Digest(gameFolder, considered));
    }

    /// <summary>What <see cref="Load"/> would fingerprint now, without building options. Cheap enough for every settings read.</summary>
    public static string CurrentFingerprint(string gameFolder)
    {
        var considered = new List<string>();
        var root = PackagesRoot(gameFolder);
        if (!Directory.Exists(root)) return Digest(gameFolder, considered);
        var selectedVersions = SelectedVersions(gameFolder);
        foreach (var packageDirectory in Directory.EnumerateDirectories(root).OrderBy(path => path, StringComparer.Ordinal))
        {
            var id = Path.GetFileName(packageDirectory);
            var versions = Directory.EnumerateDirectories(packageDirectory)
                .Where(directory => File.Exists(Path.Combine(directory, "manifest.toml")))
                .Select(Path.GetFileName).OfType<string>().OrderBy(name => name, StringComparer.Ordinal).ToList();
            if (versions.Count == 0) continue;
            var version = selectedVersions.TryGetValue(id, out var chosen) && versions.Contains(chosen) ? chosen : versions[^1];
            try { considered.Add(id + "/" + version + ":" + Hash(ReadBounded(Path.Combine(packageDirectory, version, "manifest.toml"), MaximumManifestBytes) ?? Array.Empty<byte>())); }
            catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException) { considered.Add(id + "/" + version + ":unreadable"); }
        }
        return Digest(gameFolder, considered);
    }

    private static string Digest(string folder, IEnumerable<string> considered) =>
        Hash(Encoding.UTF8.GetBytes(Path.GetFullPath(string.IsNullOrEmpty(folder) ? "." : folder).ToLowerInvariant() + "\n" + string.Join("\n", considered)));

    private static Dictionary<string, string> SelectedVersions(string gameFolder)
    {
        var result = new Dictionary<string, string>(StringComparer.Ordinal);
        try
        {
            if (ReadBounded(StatePath(gameFolder), MaximumManifestBytes) is not { } bytes) return result;
            foreach (var block in StateDocument.Parse(Decode(bytes)).Blocks.Where(block => block.Kind == "package"))
                if (block.Get("id") is { } id && block.Get("version") is { Length: > 0 } version) result[id] = version;
        }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or DecoderFallbackException) { }
        return result;
    }

    /// <summary>The runner's manifest grammar: [[package-level keys]], [[target]], [[feature]], [[option]], [[option.choice]], [[plugin]], …</summary>
    internal static ModPackage ParseManifest(string text, string path)
    {
        string id = "", version = "", name = "", description = "";
        var features = new List<Draft>();
        var options = new List<(string Feature, DraftSetting Setting)>();
        var plugins = new List<(string Feature, string Id)>();
        string section = "";
        Draft? feature = null;
        DraftSetting? option = null;
        string optionFeature = "";
        string pluginFeature = "", pluginId = "";
        DraftChoice? choice = null;
        void FinishPlugin()
        {
            if (section == "plugin" && (pluginFeature.Length > 0 || pluginId.Length > 0)) plugins.Add((pluginFeature, pluginId));
            pluginFeature = pluginId = "";
        }
        var number = 0;
        foreach (var raw in text.Replace("\r\n", "\n").Split('\n'))
        {
            number++;
            var line = StripComment(raw).Trim();
            if (line.Length == 0) continue;
            if (line.StartsWith("[[", StringComparison.Ordinal) && line.EndsWith("]]", StringComparison.Ordinal) && line.Length >= 4)
            {
                FinishPlugin();
                section = line[2..^2].Trim();
                feature = null; choice = null;
                switch (section)
                {
                    case "feature": feature = new(); features.Add(feature); option = null; break;
                    case "option": option = new(); optionFeature = ""; options.Add(("", option)); break;
                    case "option.choice":
                        if (option is null) throw new InvalidDataException("option.choice appears before option");
                        choice = new(); option.Choices.Add(choice); break;
                    case "target" or "plugin" or "resource" or "external_rom" or "variant" or "patch": option = null; break;
                    default: throw new InvalidDataException($"unsupported manifest section [[{section}]]");
                }
                continue;
            }
            var equals = line.IndexOf('=');
            if (equals < 0) throw new InvalidDataException($"invalid manifest line {number}");
            var key = line[..equals].Trim();
            var value = line[(equals + 1)..].Trim();
            switch (section)
            {
                case "":
                    if (key == "id") id = String(value, key);
                    else if (key == "version") version = String(value, key);
                    else if (key == "name") name = String(value, key);
                    else if (key == "description") description = String(value, key);
                    else if (key == "format_version" && value != "1") throw new InvalidDataException("only manifest format_version 1 is supported");
                    break;
                case "feature":
                    if (key == "id") feature!.Id = String(value, key);
                    else if (key == "name") feature!.Name = String(value, key);
                    else if (key == "description") feature!.Description = String(value, key);
                    else if (key == "group") feature!.Group = String(value, key);
                    else if (key == "default_enabled") feature!.DefaultEnabled = Bool(value, key);
                    else if (key == "experimental") feature!.Experimental = Bool(value, key);
                    else if (key == "requires") feature!.Requires = List(String(value, key));
                    else if (key == "distinct_options") feature!.Distinct = List(String(value, key));
                    break;
                case "option":
                    if (key == "feature") { optionFeature = String(value, key); options[^1] = (optionFeature, option!); }
                    else if (key == "id") option!.Id = String(value, key);
                    else if (key == "label") option!.Label = String(value, key);
                    else if (key == "description") option!.Description = String(value, key);
                    else if (key == "type") option!.Type = String(value, key) is var type && type is "boolean" or "choice" or "integer" ? type : throw new InvalidDataException("unknown option type " + type);
                    else if (key == "default") option!.Default = TryString(value, out var quoted) ? quoted : value is "true" or "false" ? value : long.TryParse(value, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var n) ? n.ToString(CultureInfo.InvariantCulture) : throw new InvalidDataException("invalid option default");
                    else if (key == "min") option!.Minimum = Long(value, key);
                    else if (key == "max") option!.Maximum = Long(value, key);
                    else if (key == "step") option!.Step = Long(value, key);
                    break;
                case "option.choice":
                    if (key == "value") choice!.Value = String(value, key);
                    else if (key == "label") choice!.Label = String(value, key);
                    break;
                case "plugin":
                    if (key == "feature") pluginFeature = String(value, key);
                    else if (key == "id") pluginId = String(value, key);
                    break;
            }
        }
        FinishPlugin();
        if (!ValidId(id) || version.Length == 0) throw new InvalidDataException("the manifest has no valid id and version");
        var built = new List<ModFeature>();
        foreach (var draft in features)
        {
            if (!ValidId(draft.Id)) throw new InvalidDataException("a feature has no valid id");
            if (built.Any(existing => existing.Id == draft.Id)) throw new InvalidDataException("duplicate feature " + draft.Id);
            var settings = new List<ModSetting>();
            foreach (var (owner, setting) in options.Where(pair => pair.Feature == draft.Id))
            {
                if (!ValidId(setting.Id)) throw new InvalidDataException($"an option of {draft.Id} has no valid id");
                if (settings.Any(existing => existing.Id == setting.Id)) throw new InvalidDataException($"duplicate option {draft.Id}/{setting.Id}");
                var choices = setting.Choices.Select(c => new ModChoice(c.Value, c.Label.Length > 0 ? c.Label : c.Value)).ToList();
                if (setting.Type == "choice" && (choices.Count == 0 || choices.Select(c => c.Value).Distinct(StringComparer.Ordinal).Count() != choices.Count))
                    throw new InvalidDataException($"option {draft.Id}/{setting.Id} needs distinct choices");
                var fallback = setting.Default ?? setting.Type switch { "boolean" => "false", "choice" => choices[0].Value, _ => setting.Minimum.ToString(CultureInfo.InvariantCulture) };
                settings.Add(new(setting.Id, setting.Label.Length > 0 ? setting.Label : setting.Id, setting.Description, setting.Type, fallback,
                    setting.Minimum, setting.Maximum, setting.Step, choices));
            }
            built.Add(new(draft.Id, draft.Name.Length > 0 ? draft.Name : draft.Id, draft.Description, draft.Group, draft.DefaultEnabled, draft.Experimental,
                draft.Requires, draft.Distinct, plugins.Where(p => p.Feature == draft.Id && p.Id.Length > 0).Select(p => p.Id).ToArray(), settings));
        }
        if (options.Any(pair => built.All(f => f.Id != pair.Feature))) throw new InvalidDataException("an option names a feature the manifest does not declare");
        return new(id, version, name.Length > 0 ? name : id, description, built, path);
    }

    private sealed class Draft
    {
        public string Id = "", Name = "", Description = "", Group = "";
        public bool DefaultEnabled, Experimental;
        public IReadOnlyList<string> Requires = Array.Empty<string>(), Distinct = Array.Empty<string>();
    }
    private sealed class DraftSetting
    {
        public string Id = "", Label = "", Description = "", Type = "boolean";
        public string? Default;
        public long Minimum, Maximum, Step = 1;
        public List<DraftChoice> Choices = new();
    }
    private sealed class DraftChoice { public string Value = "", Label = ""; }

    // ---------------------------------------------------------------- options

    private static string UniqueId(HashSet<string> used, string candidate)
    {
        // Launcher option IDs allow 80 characters of [a-z0-9._-]; mod IDs allow 96 of the same. Long ones get a short digest.
        var id = candidate.Length <= 80 && IsLauncherId(candidate) ? candidate : "mod.x" + Hash(Encoding.UTF8.GetBytes(candidate))[..16];
        for (var n = 2; !used.Add(id); n++) id = "mod.x" + Hash(Encoding.UTF8.GetBytes(candidate + "#" + n))[..16];
        return id;
    }

    private static bool IsLauncherId(string id) { try { Identity.Validate(id); return true; } catch (ArgumentException) { return false; } }

    private static OptionDefinition FeatureOption(ModPackage package, ModFeature feature, string id)
    {
        var help = new StringBuilder();
        if (!package.IsCheats) help.Append(package.Name).Append(". ");
        help.Append(feature.Description.Trim());
        if (feature.Requires.Count > 0) help.Append(" Needs ").Append(string.Join(", ", feature.Requires)).Append(" on.");
        if (feature.Experimental) help.Append(" Experimental.");
        if (AchievementRules.Blocks(package.Id, feature.Id)) help.Append(" Turns RetroAchievements off while it is on.");
        return new(id, package.Page, feature.Name, OptionKind.Boolean, OptionValue.From(feature.DefaultEnabled), help.ToString().Trim());
    }

    private static OptionDefinition SettingOption(ModPackage package, ModFeature feature, ModSetting setting, string id)
    {
        var help = (setting.Description.Trim() + " Used while " + feature.Name + " is on.").Trim();
        switch (setting.Type)
        {
            case "boolean":
                return new(id, package.Page, setting.Label, OptionKind.Boolean, OptionValue.From(setting.Default == "true"), help);
            case "choice":
                var choices = setting.Choices.Select(c => new ChoiceItem(c.Value, c.Label)).ToArray();
                var fallback = choices.Any(c => c.Value == setting.Default) ? setting.Default : choices[0].Value;
                return new(id, package.Page, setting.Label, OptionKind.Choice, OptionValue.From(fallback), help, Choices: choices);
            default:
                int Clamp(long value) => (int)Math.Clamp(value, int.MinValue, int.MaxValue);
                if (setting.Step > 1) help += $" Steps of {setting.Step.ToString("N0", CultureInfo.InvariantCulture)} from {setting.Minimum.ToString("N0", CultureInfo.InvariantCulture)}.";
                var initial = long.TryParse(setting.Default, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var parsed) ? parsed : setting.Minimum;
                return new(id, package.Page, setting.Label, OptionKind.Integer, OptionValue.From(Clamp(Math.Clamp(initial, setting.Minimum, setting.Maximum))), help,
                    Clamp(setting.Minimum), Clamp(setting.Maximum)) { Step = Clamp(Math.Max(1, setting.Step)) };
        }
    }

    // ---------------------------------------------------------------- state.toml

    /// <summary>The value of every field: what state.toml says, else the manifest default (as the runner does).</summary>
    public Dictionary<string, JsonElement> ReadValues(string gameFolder, out string revision)
    {
        var bytes = ReadBounded(StatePath(gameFolder), 4 * 1024 * 1024);
        revision = bytes is null ? "missing" : Hash(bytes);
        var state = StateDocument.Parse(bytes is null ? "" : Decode(bytes));
        var values = new Dictionary<string, JsonElement>(StringComparer.Ordinal);
        foreach (var field in Fields)
        {
            var block = state.Feature(field.Package.Id, field.Feature.Id);
            if (field.Setting is null)
            {
                var enabled = block?.Get("enabled") is { } flag ? flag == "true" : field.Feature.DefaultEnabled;
                values[field.Option.Id] = OptionValue.From(enabled);
                continue;
            }
            var raw = block?.GetValue(field.Setting.Id);
            values[field.Option.Id] = raw is not null && Parse(field, raw) is { } parsed ? parsed : field.Option.DefaultValue.Clone();
        }
        return values;
    }

    private static JsonElement? Parse(ModField field, string raw)
    {
        JsonElement value = field.Option.Kind switch
        {
            OptionKind.Boolean when raw is "true" or "false" => OptionValue.From(raw == "true"),
            OptionKind.Integer when int.TryParse(raw, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var n) => OptionValue.From(n),
            OptionKind.Choice => OptionValue.From(raw),
            _ => default,
        };
        return value.ValueKind == JsonValueKind.Undefined || OptionValidation.ValidateValue(field.Option, value) is not null ? null : value;
    }

    /// <summary>The state.toml text after the changed fields are written, or null when nothing changes. Other lines are kept as they are.</summary>
    public byte[]? Edit(byte[]? original, IReadOnlyDictionary<string, JsonElement> before, IReadOnlyDictionary<string, JsonElement> after)
    {
        var changed = Fields.Where(field => after.TryGetValue(field.Option.Id, out var value) && before.TryGetValue(field.Option.Id, out var old) &&
            value.GetRawText() != old.GetRawText()).ToList();
        if (changed.Count == 0) return null;
        var bom = original is not null && original.AsSpan().StartsWith(new byte[] { 0xef, 0xbb, 0xbf });
        var text = original is null ? "format_version = 1\n" : Decode(original);
        var state = StateDocument.Parse(text);
        foreach (var field in changed)
        {
            var package = field.Package;
            if (state.Package(package.Id) is null) state.AddPackage(package.Id, package.Version);
            var block = state.Feature(package.Id, field.Feature.Id);
            if (block is null)
            {
                // A feature the file has never named: write its present on/off too, so the setting is not read on its own.
                var feature = FeatureField(package.Id, field.Feature.Id)!;
                block = state.AddFeature(package.Id, field.Feature.Id, after[feature.Option.Id].GetBoolean());
            }
            var value = after[field.Option.Id];
            if (field.Setting is null) block.Set("enabled", value.GetBoolean() ? "true" : "false");
            else block.SetValue(field.Setting.Id, field.Option.Kind switch
            {
                OptionKind.Boolean => value.GetBoolean() ? "true" : "false",
                OptionKind.Integer => value.GetInt32().ToString(CultureInfo.InvariantCulture),
                _ => value.GetString()!,
            });
        }
        var body = new UTF8Encoding(false).GetBytes(state.ToString());
        return bom ? new byte[] { 0xef, 0xbb, 0xbf }.Concat(body).ToArray() : body;
    }

    /// <summary>The runner's own checks, so Apply never writes a selection the game would refuse at start-up.</summary>
    public IReadOnlyList<string> Validate(IReadOnlyDictionary<string, JsonElement> values)
    {
        var errors = new List<string>();
        bool On(ModField? feature) => feature is not null && values.TryGetValue(feature.Option.Id, out var value) && value.ValueKind == JsonValueKind.True;
        var enabled = Fields.Where(field => field.Setting is null && On(field)).ToList();
        foreach (var field in enabled)
        {
            foreach (var requirement in field.Feature.Requires)
            {
                var parts = requirement.Split('/', 2);
                var needed = parts.Length == 2 ? FeatureField(parts[0], parts[1]) : null;
                if (needed is null) errors.Add($"{field.Feature.Name} needs {requirement}, which is not installed.");
                else if (!On(needed)) errors.Add($"{field.Feature.Name} needs {needed.Feature.Name} on.");
            }
            foreach (var setting in field.Feature.Settings.Where(s => s.Type == "integer" && s.Step > 1))
            {
                var option = Fields.First(f => f.Setting == setting && f.Feature == field.Feature && f.Package == field.Package);
                if (!values.TryGetValue(option.Option.Id, out var value) || value.ValueKind != JsonValueKind.Number) continue;
                var number = value.GetInt64();
                // The manifest's own default is left alone; a value the player typed must sit on the step grid.
                if (number.ToString(CultureInfo.InvariantCulture) != setting.Default && (number - setting.Minimum) % setting.Step != 0)
                    errors.Add($"{setting.Label} must be {setting.Minimum.ToString("N0", CultureInfo.InvariantCulture)} plus a multiple of {setting.Step.ToString("N0", CultureInfo.InvariantCulture)}.");
            }
            if (field.Feature.DistinctOptions.Count > 1)
            {
                var chosen = field.Feature.DistinctOptions.Select(id => Fields.FirstOrDefault(f => f.Package == field.Package && f.Feature == field.Feature && f.Setting?.Id == id))
                    .OfType<ModField>().Select(f => values.TryGetValue(f.Option.Id, out var v) ? v.GetRawText() : "").ToList();
                if (chosen.Distinct(StringComparer.Ordinal).Count() != chosen.Count) errors.Add($"{field.Feature.Name}: each of its choices must be different.");
            }
        }
        // Features that claim the same plugin are alternatives: only one may be on.
        foreach (var group in enabled.SelectMany(field => field.Feature.Plugins.Select(plugin => (plugin, field))).GroupBy(pair => pair.plugin, StringComparer.Ordinal))
        {
            var names = group.Select(pair => pair.field.Feature.Name).Distinct(StringComparer.Ordinal).ToList();
            if (names.Count > 1) errors.Add($"{string.Join(" and ", names)} cannot be on together; choose one.");
        }
        return errors;
    }

    // ---------------------------------------------------------------- text helpers

    internal static string StripComment(string line)
    {
        bool quoted = false, escape = false;
        for (var i = 0; i < line.Length; i++)
        {
            var c = line[i];
            if (escape) { escape = false; continue; }
            if (quoted && c == '\\') { escape = true; continue; }
            if (c == '"') quoted = !quoted;
            if (c == '#' && !quoted) return line[..i];
        }
        return line;
    }

    internal static bool TryString(string value, out string result)
    {
        result = "";
        value = value.Trim();
        if (value.Length < 2 || value[0] != '"' || value[^1] != '"') return false;
        var builder = new StringBuilder();
        for (var i = 1; i + 1 < value.Length; i++)
        {
            var c = value[i];
            if (c != '\\') { builder.Append(c); continue; }
            if (++i + 1 >= value.Length) return false;
            switch (value[i])
            {
                case '\\': builder.Append('\\'); break;
                case '"': builder.Append('"'); break;
                case 'n': builder.Append('\n'); break;
                case 'r': builder.Append('\r'); break;
                case 't': builder.Append('\t'); break;
                default: return false;
            }
        }
        result = builder.ToString();
        return true;
    }

    internal static string Quote(string value)
    {
        var builder = new StringBuilder("\"");
        foreach (var c in value)
            builder.Append(c switch { '\\' => "\\\\", '"' => "\\\"", '\n' => "\\n", '\r' => "\\r", '\t' => "\\t", _ => c.ToString() });
        return builder.Append('"').ToString();
    }

    private static string String(string value, string key) => TryString(value, out var text) ? text : throw new InvalidDataException($"{key} must be a quoted string");
    private static bool Bool(string value, string key) => value == "true" || (value == "false" ? false : throw new InvalidDataException($"{key} must be true or false"));
    private static long Long(string value, string key) => long.TryParse(value, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var n) ? n : throw new InvalidDataException($"{key} must be a whole number");
    private static IReadOnlyList<string> List(string value) => value.Split(',', StringSplitOptions.TrimEntries | StringSplitOptions.RemoveEmptyEntries);
    private static bool ValidId(string id) => id.Length is > 0 and <= 96 && id[0] != '.' && id[^1] != '.' && id.All(c => c is >= 'a' and <= 'z' or >= '0' and <= '9' or '.' or '-' or '_');

    internal static string Decode(byte[] bytes)
    {
        var bom = bytes.AsSpan().StartsWith(new byte[] { 0xef, 0xbb, 0xbf });
        var text = new UTF8Encoding(false, true).GetString(bytes, bom ? 3 : 0, bytes.Length - (bom ? 3 : 0));
        if (text.Contains('\0')) throw new InvalidDataException("the file contains binary data");
        return text;
    }

    internal static byte[]? ReadBounded(string path, int maximum)
    {
        if (!File.Exists(path)) return null;
        using var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
        if (file.Length > maximum) throw new InvalidDataException(Path.GetFileName(path) + " is too large.");
        var bytes = new byte[checked((int)file.Length)];
        file.ReadExactly(bytes);
        return bytes;
    }

    internal static string Hash(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes)).ToLowerInvariant();
}

/// <summary>
/// A line-preserving editor for state.toml. Blocks start at [[package]], [[feature]], [[resource]] or [[shared_resource]];
/// a [feature.values] header inside a feature block starts its settings. Everything not edited is written back as it was.
/// </summary>
internal sealed class StateDocument
{
    internal sealed class Block
    {
        public string Kind = "";
        public List<string> Lines = new();     // the header line first
        public int ValuesHeader = -1;           // index in Lines of [feature.values], or -1

        private IEnumerable<(int Index, string Key, string Value)> Pairs(int from, int to)
        {
            for (var i = from; i < to; i++)
            {
                var line = ModCatalog.StripComment(Lines[i]).Trim();
                var equals = line.IndexOf('=');
                if (equals <= 0) continue;
                yield return (i, line[..equals].Trim(), line[(equals + 1)..].Trim());
            }
        }
        private int RootEnd => ValuesHeader < 0 ? Lines.Count : ValuesHeader;

        private static string Unquote(string value) => ModCatalog.TryString(value, out var text) ? text : value;

        public string? Get(string key) => Pairs(1, RootEnd).LastOrDefault(pair => pair.Key == key) is { Key: not null } found ? Unquote(found.Value) : null;
        public string? GetValue(string key) => ValuesHeader < 0 ? null :
            Pairs(ValuesHeader + 1, Lines.Count).LastOrDefault(pair => pair.Key == key) is { Key: not null } found && ModCatalog.TryString(found.Value, out var text) ? text : null;

        public void Set(string key, string encoded)
        {
            var found = Pairs(1, RootEnd).LastOrDefault(pair => pair.Key == key);
            if (found.Key is not null) { Lines[found.Index] = Rewrite(Lines[found.Index], encoded); return; }
            Lines.Insert(LastContent(1, RootEnd) + 1, key + " = " + encoded);
            if (ValuesHeader >= 0) ValuesHeader++;
        }

        public void SetValue(string key, string text)
        {
            var encoded = ModCatalog.Quote(text);
            if (ValuesHeader < 0)
            {
                var at = LastContent(1, Lines.Count) + 1;
                Lines.Insert(at, "");
                Lines.Insert(at + 1, "[feature.values]");
                ValuesHeader = at + 1;
            }
            var found = Pairs(ValuesHeader + 1, Lines.Count).LastOrDefault(pair => pair.Key == key);
            if (found.Key is not null) { Lines[found.Index] = Rewrite(Lines[found.Index], encoded); return; }
            Lines.Insert(LastContent(ValuesHeader, Lines.Count) + 1, key + " = " + encoded);
        }

        private int LastContent(int from, int to)
        {
            var last = from - 1;
            for (var i = Math.Max(from, 0); i < to; i++) if (Lines[i].Trim().Length > 0) last = i;
            return Math.Max(last, 0);
        }

        private static string Rewrite(string line, string encoded)
        {
            var equals = line.IndexOf('=');
            var comment = ModCatalog.StripComment(line).Length;
            var tail = comment < line.Length ? " " + line[comment..].TrimStart() : "";
            return line[..equals].TrimEnd() + " = " + encoded + tail;
        }
    }

    private readonly List<string> preamble = new();
    public readonly List<Block> Blocks = new();
    private string newline = "\n";

    public static StateDocument Parse(string text)
    {
        var document = new StateDocument { newline = text.Contains("\r\n", StringComparison.Ordinal) ? "\r\n" : "\n" };
        var lines = text.Replace("\r\n", "\n").Split('\n').ToList();
        if (lines.Count > 0 && lines[^1].Length == 0) lines.RemoveAt(lines.Count - 1);
        Block? current = null;
        foreach (var line in lines)
        {
            var trimmed = ModCatalog.StripComment(line).Trim();
            if (trimmed.StartsWith("[[", StringComparison.Ordinal) && trimmed.EndsWith("]]", StringComparison.Ordinal) && trimmed.Length >= 4)
            {
                current = new Block { Kind = trimmed[2..^2].Trim() };
                current.Lines.Add(line);
                document.Blocks.Add(current);
                continue;
            }
            if (current is null) { document.preamble.Add(line); continue; }
            if (trimmed == "[feature.values]" && current.Kind == "feature" && current.ValuesHeader < 0) current.ValuesHeader = current.Lines.Count;
            current.Lines.Add(line);
        }
        return document;
    }

    public Block? Package(string id) => Blocks.LastOrDefault(block => block.Kind == "package" && block.Get("id") == id);

    public Block? Feature(string package, string feature)
    {
        var matches = Blocks.Where(block => block.Kind == "feature" && block.Get("package_id") == package && block.Get("id") == feature).ToList();
        if (matches.Count > 1) throw new InvalidDataException($"state.toml lists {package}/{feature} more than once. Start the game once so it rewrites the file, then try again.");
        return matches.SingleOrDefault();
    }

    public void AddPackage(string id, string version)
    {
        // Beside the other package entries, as the runner writes them.
        var block = new Block { Kind = "package", Lines = { "[[package]]", "id = " + ModCatalog.Quote(id), "version = " + ModCatalog.Quote(version), "" } };
        var last = Blocks.FindLastIndex(b => b.Kind == "package");
        if (last >= 0) { EnsureGap(Blocks[last]); Blocks.Insert(last + 1, block); }
        else { EnsurePreambleGap(); Blocks.Insert(0, block); }
    }

    public Block AddFeature(string package, string feature, bool enabled)
    {
        var block = new Block { Kind = "feature", Lines = { "[[feature]]", "package_id = " + ModCatalog.Quote(package), "id = " + ModCatalog.Quote(feature), "enabled = " + (enabled ? "true" : "false") } };
        if (Blocks.Count > 0) EnsureGap(Blocks[^1]); else EnsurePreambleGap();
        Blocks.Add(block);
        return block;
    }

    private static void EnsureGap(Block block) { if (block.Lines.Count == 0 || block.Lines[^1].Trim().Length > 0) block.Lines.Add(""); }
    private void EnsurePreambleGap() { if (preamble.Count > 0 && preamble[^1].Trim().Length > 0) preamble.Add(""); }

    public override string ToString()
    {
        var all = preamble.Concat(Blocks.SelectMany(block => block.Lines)).ToList();
        while (all.Count > 0 && all[^1].Trim().Length == 0) all.RemoveAt(all.Count - 1);
        return string.Join(newline, all) + newline;
    }
}
