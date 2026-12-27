using System.Globalization;
using System.Text;
using System.Text.Json;
using Companion.Launcher.Core;

/// <summary>A planned write to one game file: its bytes as read, their revision, and the new bytes.</summary>
public sealed record FileEdit(string Path, byte[]? Original, string Revision, byte[] Updated);

/// <summary>
/// The game's own settings that the launcher shows: keys in config.ini beside the exe (read by snesrecomp's
/// runner/src/desktop/config.c) and widescreen.txt (read by src/ffmq_widescreen.c). Only keys the game reads are listed.
/// Only changed keys are written; comments, order, unknown keys, [KeyMap] and [GamepadMap] stay exactly as they were.
/// </summary>
public static class NativeConfig
{
    public const string ConfigFile = "config.ini", WidescreenFile = "widescreen.txt", RunButtonFile = "run_button.txt";
    public const string RetroAchievementsId = "retroachievements.enabled", WidescreenShapeId = "video.widescreen-shape", WorldZoomId = "video.world-zoom", RunButtonId = "input.run-button";

    private sealed record Field(string Section, string Key, OptionDefinition Option);

    private static Field Choice(string id, string page, string label, string section, string key, string fallback, string help, params (string Value, string Label)[] choices) =>
        new(section, key, new(id, page, label, OptionKind.Choice, OptionValue.From(fallback), help, Choices: choices.Select(c => new ChoiceItem(c.Value, c.Label)).ToArray()));
    private static Field Bool(string id, string page, string label, string section, string key, bool fallback, string help) =>
        new(section, key, new(id, page, label, OptionKind.Boolean, OptionValue.From(fallback), help));
    private static Field Int(string id, string page, string label, string section, string key, int fallback, int min, int max, string help) =>
        new(section, key, new(id, page, label, OptionKind.Integer, OptionValue.From(fallback), help, min, max));

    private static readonly Field[] Fields =
    {
        Choice("video.fullscreen", "Display", "Window or fullscreen", "Graphics", "Fullscreen", "0",
            "Takes effect the next time the game starts. Alt+Enter switches while you play.",
            ("0", "Window"), ("1", "Fullscreen"), ("2", "Fullscreen, changing the display mode")),
        Int("video.scale", "Display", "Window size", "Graphics", "WindowScale", 3, 1, 8,
            "How many times the SNES picture's size the window opens at. Ctrl+Up and Ctrl+Down change it while you play."),
        Bool("video.widescreen", "Display", "Widescreen", "Graphics", "Widescreen", false,
            "Shows more of each area to the sides in towns, dungeons, the world map and battles. Off is the original 4:3 picture. RetroAchievements stays on either way."),
        Choice("video.aspect", "Display", "Pixel shape", "Graphics", "DisplayAspect", "4:3",
            "4:3 stretches the picture the way a TV did. 8:7 keeps every pixel square.",
            ("4:3", "4:3 (as on a TV)"), ("8:7", "8:7 (square pixels)"), ("1:1", "1:1 (square frame)")),
        Choice("video.shader", "Display", "Shader", "Graphics", "Shader", "",
            "A picture filter from the game's assets\\shaders folder. The game starts with its OpenGL renderer when a shader is chosen; works with widescreen and blurred borders. The in-game settings menu (Esc) switches it while you play (a first pick there applies after a restart).",
            ("", "None"), ("assets/shaders/sharp.glslp", "Sharp pixels"), ("assets/shaders/crt-soft.glslp", "CRT (soft)"),
            ("assets/shaders/crt-easymode.glslp", "CRT Easymode (1080p and up)"),
            ("assets/shaders/lcd-grid.glslp", "LCD grid"), ("assets/shaders/warm-composite.glslp", "Warm composite"),
            ("assets/shaders/xBRZ.glslp", "xBRZ (smooth upscale)"), ("assets/shaders/HQ2x.glslp", "HQ2x"),
            ("assets/shaders/HQ3x.glslp", "HQ3x"), ("assets/shaders/HQ4x.glslp", "HQ4x")),
        Bool("video.smooth", "Display", "Smooth the picture", "Graphics", "LinearFiltering", false,
            "Blends pixel edges when the picture is enlarged. Off keeps every pixel sharp."),
        Bool("video.blur-borders", "Display", "Blurred borders", "Graphics", "BlurBorders", false,
            "Fills the black bars beside the picture with a soft, darkened blur of the game, so they take on the scene's colours. Works with every renderer (OpenGL, Direct3D, software). The in-game settings menu (Esc) switches it while you play."),
        Choice("video.vsync", "Display", "Vertical sync", "Graphics", "VSync", "1",
            "Stops tearing. Adaptive lets a late frame tear rather than stutter, where the graphics driver supports it.",
            ("1", "On"), ("0", "Off"), ("adaptive", "Adaptive")),
        Int("video.runahead", "Display", "Run-ahead frames", "General", "RunAhead", 0, 0, 4,
            "Cuts this many frames of input lag. 0 is off; 1 is enough for most screens. Each frame costs more processor time."),
        Bool("audio.enabled", "Audio", "Sound", "Sound", "EnableAudio", true,
            "Off plays the game silently."),
        Int("audio.volume", "Audio", "Volume (%)", "Sound", "Volume", 100, 0, 100,
            "The game's own volume. Keypad + and - change it in 5% steps while you play."),
        Bool(RetroAchievementsId, "RetroAchievements", "Use RetroAchievements", "General", "RetroAchievements", true,
            "The game signs in with the saved token and awards Casual (softcore) achievements while you play. On unless you turn it off; without a sign-in it does nothing. A mod that changes the game's rules turns it off for that session."),
    };

    private static readonly OptionDefinition WidescreenShape = new(WidescreenShapeId, "Display", "Widescreen shape", OptionKind.Choice, OptionValue.From("fit"),
        "How wide the widescreen picture gets. Fit fills your window or screen. Used while Widescreen is on.",
        Choices: new[] { new ChoiceItem("fit", "Fit the window"), new ChoiceItem("16:9", "16:9"), new ChoiceItem("21:9", "21:9"), new ChoiceItem("32:9", "32:9") });

    private static readonly OptionDefinition WorldZoom = new(WorldZoomId, "Display", "World zoom out", OptionKind.Choice, OptionValue.From("100"),
        "Shows more of the map around you in towns, dungeons and on the world map. Used while Widescreen is on. Menus and battles stay their normal size. Also in the game's settings menu (VIEW).",
        Choices: new[] { new ChoiceItem("100", "Off"), new ChoiceItem("125", "1.25x"), new ChoiceItem("150", "1.5x") });

    // run_button.txt: one word, read by src/ffmq_run.c. No file means R2 (with Select / Right Shift).
    private static readonly OptionDefinition RunButton = new(RunButtonId, "Buttons", "Hold to run", OptionKind.Choice, OptionValue.From("R2"),
        "The button you hold to walk at double speed. R2 and L2 are the controller's lower triggers, which SNES games never use, so they clash with nothing; with either, Select (Right Shift on the keyboard) runs too. Y also switches your ally between Auto and Manual, and L/R also change your weapon. Takes effect the next time the game starts.",
        Choices: new[] { new ChoiceItem("R2", "R2 trigger (recommended)"), new ChoiceItem("L2", "L2 trigger"),
                         new ChoiceItem("SELECT", "Select only"), new ChoiceItem("Y", "Y (also toggles ally Auto/Manual)"),
                         new ChoiceItem("L", "L (also changes weapon)"), new ChoiceItem("R", "R (also changes weapon)"),
                         new ChoiceItem("A", "A (the game uses it too)"), new ChoiceItem("B", "B (the game uses it too)"),
                         new ChoiceItem("X", "X (the game uses it too)"), new ChoiceItem("OFF", "Off") });

    /// <summary>In the order the pages show them: Widescreen shape and World zoom out sit under Widescreen.</summary>
    public static IEnumerable<OptionDefinition> Options
    {
        get
        {
            foreach (var field in Fields)
            {
                yield return field.Option;
                if (field.Option.Id == "video.widescreen") { yield return WidescreenShape; yield return WorldZoom; }
            }
            yield return RunButton;
        }
    }

    public static bool Owns(string id) => id == WidescreenShapeId || id == WorldZoomId || id == RunButtonId || Fields.Any(field => field.Option.Id == id);

    public static (Dictionary<string, JsonElement> Values, string Revision) Read(string gameFolder)
    {
        var values = new Dictionary<string, JsonElement>(StringComparer.Ordinal);
        var (document, configRevision) = new NativeFileStore(Path.Combine(gameFolder, ConfigFile)).ReadIni();
        foreach (var field in Fields)
        {
            var text = document?.Get(field.Section, field.Key);
            values[field.Option.Id] = text is null ? field.Option.DefaultValue.Clone() : Parse(field.Option, StripInlineComment(text)) ?? field.Option.DefaultValue.Clone();
        }
        var (shape, zoom, shapeRevision) = ReadShape(gameFolder);
        values[WidescreenShapeId] = OptionValue.From(shape);
        values[WorldZoomId] = OptionValue.From(zoom);
        var (run, runRevision) = ReadRunButton(gameFolder);
        values[RunButtonId] = OptionValue.From(run);
        return (values, configRevision + "+" + shapeRevision + "+" + runRevision);
    }

    /// <summary>The file writes for the changed native values. Throws when config.ini does not exist yet.</summary>
    public static IReadOnlyList<FileEdit> Plan(string gameFolder, IReadOnlyDictionary<string, JsonElement> before, IReadOnlyDictionary<string, JsonElement> after)
    {
        bool Changed(string id) => after[id].GetRawText() != before[id].GetRawText();
        var edits = new List<FileEdit>();
        var changed = Fields.Where(field => Changed(field.Option.Id)).ToList();
        if (changed.Count > 0)
        {
            var store = new NativeFileStore(Path.Combine(gameFolder, ConfigFile));
            var (bytes, revision) = store.Read();
            // The game writes a complete config.ini the first time it runs. A partial file written first would
            // change which defaults it starts from, so wait for that.
            if (bytes is null) throw new InvalidOperationException("Start the game once so it creates config.ini, then change Display, Audio or RetroAchievements here.");
            var document = IniDocument.FromBytes(bytes);
            foreach (var field in changed)
            {
                var value = after[field.Option.Id];
                var raw = document.Get(field.Section, field.Key);
                var old = raw is null ? null : StripInlineComment(raw);
                // An inline comment on the line stays on it.
                var comment = raw is not null && raw.IndexOfAny(new[] { '#', ';' }) is var cut && cut >= 0 ? " " + raw[cut..] : "";
                document.Set(field.Section, field.Key, field.Option.Kind switch
                {
                    OptionKind.Boolean => BoolText(value.GetBoolean(), old),
                    OptionKind.Integer => value.GetInt32().ToString(CultureInfo.InvariantCulture),
                    _ => value.GetString()!,
                } + comment);
            }
            edits.Add(new(store.FilePath, bytes, revision, document.ToBytes()));
        }
        if (Changed(WidescreenShapeId) || Changed(WorldZoomId))
        {
            // widescreen.txt: the shape, then "zoom=125" or "zoom=150" when zoomed out (src/ffmq_widescreen.c).
            var store = new NativeFileStore(Path.Combine(gameFolder, WidescreenFile));
            var (bytes, revision) = store.Read();
            var zoom = after[WorldZoomId].GetString()!;
            var text = after[WidescreenShapeId].GetString()! + "\n" + (zoom == "100" ? "" : "zoom=" + zoom + "\n");
            edits.Add(new(store.FilePath, bytes, revision, Encoding.ASCII.GetBytes(text)));
        }
        if (Changed(RunButtonId))
        {
            var store = new NativeFileStore(Path.Combine(gameFolder, RunButtonFile));
            var (bytes, revision) = store.Read();
            edits.Add(new(store.FilePath, bytes, revision, Encoding.ASCII.GetBytes(after[RunButtonId].GetString()! + "\n")));
        }
        return edits;
    }

    /// <summary>The game reads the first word, any case; a name it does not know leaves the default R2, so that is what is shown.</summary>
    private static (string Button, string Revision) ReadRunButton(string gameFolder)
    {
        var (bytes, revision) = new NativeFileStore(Path.Combine(gameFolder, RunButtonFile)).Read();
        if (bytes is null) return ("R2", revision);
        var word = Encoding.UTF8.GetString(bytes).Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries).FirstOrDefault() ?? "";
        var known = RunButton.Choices!.FirstOrDefault(choice => string.Equals(choice.Value, word, StringComparison.OrdinalIgnoreCase));
        return (known?.Value ?? "R2", revision);
    }

    private static (string Shape, string Zoom, string Revision) ReadShape(string gameFolder)
    {
        var (bytes, revision) = new NativeFileStore(Path.Combine(gameFolder, WidescreenFile)).Read();
        if (bytes is null) return ("fit", "100", revision);
        // The game reads the first word; anything it does not know leaves Fit. Then an optional zoom=125/150.
        var words = Encoding.UTF8.GetString(bytes).Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
        var word = words.FirstOrDefault() ?? "";
        var known = WidescreenShape.Choices!.FirstOrDefault(choice => string.Equals(choice.Value, word, StringComparison.OrdinalIgnoreCase));
        var zoom = words.Length > 1 && words[1] is "zoom=125" or "zoom=150" ? words[1][5..] : "100";
        return (known?.Value ?? "fit", zoom, revision);
    }

    private static JsonElement? Parse(OptionDefinition option, string text)
    {
        switch (option.Kind)
        {
            case OptionKind.Boolean:
                return ParseBool(text) is { } flag ? OptionValue.From(flag) : null;
            case OptionKind.Integer:
                if (!int.TryParse(text, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out var number)) return null;
                // The game clamps the volume itself; show what it will actually use.
                if (option.Id == "audio.volume") number = Math.Clamp(number, 0, 100);
                var value = OptionValue.From(number);
                return OptionValidation.ValidateValue(option, value) is null ? value : null;
            default:
                var choice = option.Id switch
                {
                    "video.vsync" => text.Equals("adaptive", StringComparison.OrdinalIgnoreCase) || text == "2" ? "adaptive" : ParseBool(text) is { } on ? (on ? "1" : "0") : null,
                    "video.aspect" => text.ToLowerInvariant() switch { "4:3" or "crt" or "0" => "4:3", "8:7" or "squarepixels" or "1" => "8:7", "1:1" or "squareframe" or "2" => "1:1", _ => null },
                    _ => option.Choices!.FirstOrDefault(item => item.Value == text)?.Value,
                };
                return choice is null ? null : OptionValue.From(choice);
        }
    }

    /// <summary>The runner's ParseBool: 0/1, true/false, yes/no, on/off, any case.</summary>
    private static bool? ParseBool(string text) => text.ToLowerInvariant() switch
    {
        "1" or "true" or "yes" or "on" => true,
        "0" or "false" or "no" or "off" => false,
        _ => null,
    };

    /// <summary>Writes a Boolean the way the file already spells it (true/false or 1/0).</summary>
    private static string BoolText(bool value, string? old) =>
        old is not null && (old.Equals("true", StringComparison.OrdinalIgnoreCase) || old.Equals("false", StringComparison.OrdinalIgnoreCase))
            ? (value ? "true" : "false") : (value ? "1" : "0");

    private static string StripInlineComment(string value)
    {
        var cut = value.IndexOfAny(new[] { '#', ';' });
        return (cut < 0 ? value : value[..cut]).Trim();
    }
}
