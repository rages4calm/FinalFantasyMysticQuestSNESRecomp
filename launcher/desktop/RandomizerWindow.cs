using Avalonia;
using Avalonia.Controls;
using Avalonia.Input.Platform;
using Avalonia.Layout;
using Avalonia.Media;
using Companion.Launcher.Core;

/// <summary>
/// The Randomizer window on Linux; RandomizerForm is the same window on Windows. Makes a seed of the official FFMQ
/// Randomizer, builds the game for it, and keeps a library of seeds, each with its own saves.
/// </summary>
internal sealed class RandomizerWindow : Window
{
    private const string CustomFlags = "(custom flags)";
    private readonly Func<(string Folder, string Rom)> current;
    private readonly string pack;
    private readonly string? problem;
    private readonly List<(string File, string Name)> presets = RandoGenerator.Presets().ToList();
    private readonly TextBox paste = new() { Name = "rando.paste", PlaceholderText = "https://www.ffmqrando.net/?s=1A2B3C4D&f=…" }, seedBox = new() { Name = "rando.seed", MaxLength = 8, Width = 140 }, flagsBox = new() { Name = "rando.flags", Width = 400, FontFamily = new FontFamily("monospace") };
    private readonly ComboBox presetBox = new() { Name = "rando.preset", MinWidth = 300 };
    private readonly TextBlock hash = Ui.Words("", 18, null, true), cosmeticsText = Ui.Words("", 13, Ui.Muted), effects = Ui.Words("", 13, Ui.Muted), status = Ui.Words("");
    private readonly CheckBox race = new() { Name = "rando.race", Content = "Race seed: only mods that leave the game's rules alone" };
    private readonly ProgressBar progress = new() { Minimum = 0, Maximum = 1, IsVisible = false, Height = 10 };
    private readonly ListBox list = new() { Name = "rando.seeds", MinHeight = 90, MaxHeight = 260, Background = Ui.Surface };
    private readonly Button play, rebuild, copy, spoiler, folderButton, delete, make, stop, roll, editFlags, editCosmetics;
    private Dictionary<string, string> cosmetics = new();
    private CancellationTokenSource? busy;
    private bool updating, closing;
    private string? filledIn;

    public RandomizerWindow(Func<(string Folder, string Rom)> current)
    {
        this.current = current;
        pack = RandoBuilder.Pack(current().Folder, out problem);
        Ui.Style(this, "Randomizer - Final Fantasy Mystic Quest", 940, 860);
        make = Ui.Button("Make seed and build its game", "rando.make", () => _ = MakeAsync(), true);
        stop = Ui.Button("Stop", "rando.stop", () => busy?.Cancel()); stop.IsVisible = false;
        roll = Ui.Button("Roll", "rando.roll", () => seedBox.Text = RandoLink.Roll());
        editFlags = Ui.Button("Edit flags…", "rando.edit-flags", () => _ = EditFlagsAsync());
        editCosmetics = Ui.Button("Cosmetics…", "rando.edit-cosmetics", () => _ = EditCosmeticsAsync());
        play = Ui.Button("Play", "rando.play", () => _ = PlayAsync(), true);
        rebuild = Ui.Button("Build again", "rando.rebuild", () => _ = RebuildAsync());
        copy = Ui.Button("Copy share link", "rando.copy", () => _ = CopyAsync());
        spoiler = Ui.Button("Spoiler log…", "rando.spoiler", () => _ = SpoilerAsync());
        folderButton = Ui.Button("Open folder", "rando.folder", () => { if (Selected is { } seed) Try(() => HostSystem.Open(seed.Folder)); });
        delete = Ui.Button("Delete…", "rando.delete", () => _ = DeleteAsync());
        Build();
        LoadNew();
        RefreshList();
        if (problem is not null) Say(problem, true);
        Closing += (_, args) =>
        {
            if (busy is null || closing) return;
            args.Cancel = true;
            _ = StopAndCloseAsync();
        };
    }

    private void Build()
    {
        var fields = new Grid { ColumnDefinitions = new ColumnDefinitions("120,*") };
        void Field(string name, params Control[] controls)
        {
            var label = Ui.Words(name, 14, Ui.Muted);
            var row = Ui.Row(controls);
            row.Margin = new Thickness(0, 4);
            foreach (var control in controls) { control.VerticalAlignment = VerticalAlignment.Center; if (control is not Button) control.Margin = new Thickness(0, 0, 10, 6); }
            Grid.SetRow(label, fields.RowDefinitions.Count); Grid.SetRow(row, fields.RowDefinitions.Count); Grid.SetColumn(row, 1);
            fields.RowDefinitions.Add(new RowDefinition(GridLength.Auto));
            fields.Children.Add(label); fields.Children.Add(row);
        }
        Field("Seed", seedBox, roll);
        Field("Flags from", presetBox);
        Field("Flags", flagsBox, editFlags);
        Field("Title hash", hash);
        Field("Cosmetics", editCosmetics, cosmeticsText);
        ToolTip.SetTip(hash, "The 8 letters on the game's title screen, made from the seed and flags. Everyone in a race must see the same.");
        ToolTip.SetTip(presetBox, "The website's presets. Weighted presets pick their flags from the seed, as on the website.");
        ToolTip.SetTip(race, "Turns off, for this seed, the mods that change the game's rules: cheats, rewards, difficulty, enemy HP, faster battles, smarter allies, Silence works, and the spell-targeting change. Widescreen, music packs and display settings stay.");

        presetBox.ItemsSource = presets.Select(preset => preset.Name).Append(CustomFlags).ToList();
        paste.TextChanged += (_, _) => FromPaste();
        seedBox.TextChanged += (_, _) => { if (!updating) SeedChanged(); };
        presetBox.SelectionChanged += (_, _) => { if (!updating) PresetChanged(); };
        // Avalonia raises TextChanged after the fact, when "updating" is over: flags filled in here are told by their text.
        flagsBox.TextChanged += (_, _) => { if (!updating && flagsBox.Text != filledIn) { SetFlags(flagsBox.Text ?? ""); ShowHash(); } };
        race.IsCheckedChanged += (_, _) => ShowEffects();
        list.SelectionChanged += (_, _) => Buttons();
        list.DoubleTapped += (_, _) => { if (play.IsEnabled) _ = PlayAsync(); };

        Control Head(string text) { var head = Ui.Words(text, 22, Ui.Accent, true); head.Margin = new Thickness(0, 8, 0, 0); return head; }
        Content = new ScrollViewer
        {
            Padding = new Thickness(22, 14, 28, 22),
            Content = new StackPanel
            {
                Spacing = 8,
                Children =
                {
                    Head("New seed"),
                    Ui.Words("The official randomizer from ffmqrando.net, version " + RandoGenerator.Version + ". A seed made here is the same as the website's: you can race it, share it and compare its hash with players on the website or on emulators."),
                    Ui.Words("Paste a link from www.ffmqrando.net, a flag string, or a seed's file name (FFMQR_" + RandoGenerator.Version + "_SEED_FLAGS.sfc):", 13, Ui.Muted),
                    paste, fields, race, effects, Ui.Row(make, stop), progress, status,
                    Head("Your seeds"),
                    Ui.Words("Each seed is its own game with its own saves. Your display, controls and widescreen settings come from the Companion; your mods do too, except those shown above as off for seeds."),
                    list, Ui.Row(play, rebuild, copy, spoiler, folderButton, delete),
                    Ui.Words("Randomizer: Final Fantasy Mystic Quest Randomizer by wildham and contributors (MIT).", 13, Ui.Muted),
                    Ui.Row(Ui.Button("www.ffmqrando.net", "rando.site", () => Try(() => HostSystem.Open(RandoLink.Site))), Ui.Button("github.com/wildham0/FFMQRando", "rando.source", () => Try(() => HostSystem.Open("https://github.com/wildham0/FFMQRando")))),
                },
            },
        };
    }

    // ---------------------------------------------------------------- new seed

    private string SeedText => (seedBox.Text ?? "").Trim();
    private string? PresetFile => presetBox.SelectedIndex >= 0 && presetBox.SelectedIndex < presets.Count ? presets[presetBox.SelectedIndex].File : null;

    private void LoadNew()
    {
        var index = presets.FindIndex(preset => preset.File == RandoGenerator.DefaultPreset);
        Quietly(() => { seedBox.Text = RandoLink.Roll(); presetBox.SelectedIndex = index >= 0 ? index : presets.Count; });
        PresetChanged();
        ShowCosmetics();
    }

    private void Quietly(Action change) { updating = true; try { change(); } finally { updating = false; } }
    private void SetFlags(string flags) => Quietly(() => { filledIn = flags; if (flagsBox.Text != flags) flagsBox.Text = flags; presetBox.SelectedIndex = presets.Count; });

    private void SeedChanged() { if (PresetFile is not null) PresetChanged(); else ShowHash(); }

    private void PresetChanged()
    {
        if (PresetFile is { } file && RandoLink.IsSeed(SeedText))
            try { var flags = RandoGenerator.ResolvePreset(file, SeedText); Quietly(() => flagsBox.Text = filledIn = flags); }
            catch (Exception error) { Say("That preset could not be read: " + error.Message, true); }
        ShowHash();
    }

    private void FromPaste()
    {
        if (string.IsNullOrWhiteSpace(paste.Text)) return;
        if (RandoLink.Parse(paste.Text) is not { } parsed) { Say("That is not a randomizer link, flag string or seed file name.", true); return; }
        if (parsed.Seed is { } seed) Quietly(() => seedBox.Text = seed);
        if (parsed.Flags is { } flags) SetFlags(flags);
        // A seed alone: a weighted preset picks its flags from it, as when it is typed.
        if (parsed.Flags is null) SeedChanged(); else ShowHash();
        if (parsed.Version is { } version && version != RandoGenerator.Version)
            Say(version == "dev"
                ? "That link is from the beta site (dev.ffmqrando.net). This game makes seeds of the main site's version " + RandoGenerator.Version + ", which can differ."
                : "That seed was made with randomizer " + version + "; this game makes " + RandoGenerator.Version + " seeds, which can differ. Use a " + RandoGenerator.Version + " link to match.", true);
        else Say(parsed.Seed is not null && parsed.Flags is not null ? "Seed and flags filled in from what you pasted." : parsed.Flags is not null ? "Flags filled in; keep or roll the seed." : "Seed filled in.");
    }

    private bool ValidFlags(out string flags)
    {
        flags = (flagsBox.Text ?? "").Trim();
        if (!RandoLink.IsFlags(flags)) return false;
        try { flags = RandoGenerator.Canonical(flags); return true; }
        catch (Exception) { return false; }
    }

    private void ShowHash()
    {
        hash.Foreground = Ui.Bad;
        if (!RandoLink.IsSeed(SeedText)) { hash.Text = "type a seed (up to 8 characters, 0-9 and A-F)"; return; }
        if (!ValidFlags(out var flags)) { hash.Text = "these flags are not valid for randomizer " + RandoGenerator.Version; return; }
        hash.Text = RandoGenerator.TitleHash(SeedText, flags); hash.Foreground = Ui.Text;
    }

    private async Task EditFlagsAsync()
    {
        if (!ValidFlags(out var flags)) { Say("Fix the flags first, or pick a preset.", true); return; }
        var editor = new RandoFlagsWindow(RandoGenerator.ReadFlags(flags));
        if (!await editor.ShowDialog<bool>(this)) return;
        var edited = RandoGenerator.WriteFlags(editor.Flags);
        if (edited == flags) return;
        SetFlags(edited);
        ShowHash();
    }

    private async Task EditCosmeticsAsync()
    {
        var editor = new RandoCosmeticsWindow(cosmetics);
        if (!await editor.ShowDialog<bool>(this)) return;
        cosmetics = editor.Values;
        ShowCosmetics();
    }

    private void ShowCosmetics() => cosmeticsText.Text = cosmetics.Count == 0
        ? "Website defaults (the ROM is byte for byte the website's)"
        : cosmetics.Count + " changed (same seed, flags and hash; a different file from the website's)";

    private void ShowEffects()
    {
        string? state = null;
        try { var path = ModCatalog.StatePath(current().Folder); if (File.Exists(path)) state = File.ReadAllText(path); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        var all = SeedRules.Effects(state, race.IsChecked == true);
        effects.Text = all.Count == 0 ? "" : "For this seed: " + string.Join(" ", all);
        effects.IsVisible = all.Count > 0;
    }

    // ---------------------------------------------------------------- make / build / play

    private async Task MakeAsync()
    {
        if (problem is not null) { Say(problem, true); return; }
        var seed = SeedText;
        if (!RandoLink.IsSeed(seed)) { Say("The seed must be up to 8 characters, 0-9 and A-F.", true); return; }
        if (!ValidFlags(out var flags)) { Say("These flags are not valid for randomizer " + RandoGenerator.Version + ".", true); return; }
        var rom = current().Rom;
        var preset = PresetFile is not null ? presets[presetBox.SelectedIndex].Name.Replace(" (the website's default)", "") : "";
        var isRace = race.IsChecked == true;
        var chosen = new Dictionary<string, string>(cosmetics);
        RandoSeed? made = null;
        await BusyAsync(async (report, token) =>
        {
            report.Report(new("Making the seed…"));
            made = await Task.Run(() => RandoBuilder.Create(pack, rom, seed, flags, preset, chosen, isRace), token);
            RefreshList(made);
            if (RandoBuilder.NeedsBuild(pack, made)) await RandoBuilder.BuildAsync(pack, made, report, token);
        });
        if (made is null) return;
        RefreshList(made);
        if (made.IsBuilt && !RandoBuilder.NeedsBuild(pack, made)) Say("Seed " + made.Hash + " is ready. Press Play.");
    }

    private async Task RebuildAsync()
    {
        if (Selected is not { } seed) return;
        var done = await BusyAsync((report, token) => RandoBuilder.BuildAsync(pack, seed, report, token));
        RefreshList(seed);
        if (done) Say("Seed " + seed.Hash + " is built.");
    }

    private async Task PlayAsync()
    {
        if (Selected is not { } seed || problem is not null) return;
        if (RandoBuilder.NeedsBuild(pack, seed) && !await BusyAsync((report, token) => RandoBuilder.BuildAsync(pack, seed, report, token))) { RefreshList(seed); return; }
        Try(() =>
        {
            using var process = RandoBuilder.Play(pack, seed, current().Folder);
            Say("Started seed " + seed.Hash + ". Check that the title screen shows " + seed.Hash + ".");
        });
        RefreshList(seed);
    }

    /// <summary>Returns whether the work finished.</summary>
    private async Task<bool> BusyAsync(Func<IProgress<OperationProgress>, CancellationToken, Task> work)
    {
        if (busy is not null) return false;
        var mine = busy = new CancellationTokenSource();
        Enable(false);
        progress.Value = 0;
        var report = new Progress<OperationProgress>(value =>
        {
            if (busy != mine) return;   // queued before the end: it must not replace the outcome
            if (value.Fraction is { } fraction) progress.Value = Math.Clamp(fraction, 0, 1);
            if (!string.IsNullOrWhiteSpace(value.Detail)) Say(value.Detail);
        });
        var finished = false;
        string? outcome = null;
        var bad = false;
        try { await work(report, mine.Token); finished = true; }
        catch (OperationCanceledException) { outcome = "Stopped."; }
        catch (Exception error) { outcome = error.Message; bad = true; }
        busy = null;
        mine.Dispose();
        Enable(true);
        if (outcome is not null) Say(outcome, bad);
        return finished;
    }

    private async Task StopAndCloseAsync()
    {
        if (!await Ui.AskAsync(this, "Randomizer", "A seed is being built. Stop the build and close?", "Stop and close", "Keep building")) return;
        closing = true;
        busy?.Cancel();
        Close();
    }

    private void Enable(bool on)
    {
        foreach (var control in new Control[] { make, paste, seedBox, roll, presetBox, flagsBox, editFlags, editCosmetics, race, list }) control.IsEnabled = on;
        progress.IsVisible = stop.IsVisible = !on;
        Buttons();
    }

    private void Say(string text, bool bad = false) { status.Text = text; status.Foreground = bad ? Ui.Bad : Ui.Text; }
    private void Try(Action action) { try { action(); } catch (Exception error) { Say(error.Message, true); } }

    // ---------------------------------------------------------------- seed list

    private RandoSeed? Selected => (list.SelectedItem as ListBoxItem)?.Tag as RandoSeed;

    private void RefreshList(RandoSeed? select = null)
    {
        var id = select?.Id ?? Selected?.Id;
        var items = new List<ListBoxItem>();
        if (pack.Length > 0)
            foreach (var seed in RandoSeed.All(RandoBuilder.SeedsRoot(pack)))
            {
                var state = !seed.IsBuilt ? "not built" : RandoBuilder.NeedsBuild(pack, seed) ? "build again (game updated)" : "ready";
                if (seed.Race) state += ", race";
                if (!seed.DefaultCosmetics) state += ", cosmetics";
                if (seed.RandomizerVersion != RandoGenerator.Version) state += ", v" + seed.RandomizerVersion;
                var item = new ListBoxItem
                {
                    Tag = seed,
                    Content = new StackPanel
                    {
                        Children =
                        {
                            Ui.Words(seed.Hash + "   " + state, 15, null, true),
                            Ui.Words("seed " + seed.Seed + " · " + (seed.Preset.Length > 0 ? seed.Preset : "custom flags") + " · made " + seed.Created.ToString("yyyy-MM-dd HH:mm") + (seed.LastPlayed is { } last ? " · last played " + last.ToString("yyyy-MM-dd HH:mm") : ""), 13, Ui.Muted),
                        },
                    },
                };
                ToolTip.SetTip(item, seed.ShareLink);
                items.Add(item);
            }
        list.ItemsSource = items;
        list.SelectedItem = items.FirstOrDefault(item => ((RandoSeed)item.Tag!).Id == id) ?? items.FirstOrDefault();
        Buttons();
        ShowEffects();
    }

    private void Buttons()
    {
        var seed = Selected;
        var idle = busy is null;
        play.IsEnabled = rebuild.IsEnabled = idle && seed is not null && problem is null;
        play.Content = seed is not null && RandoBuilder.NeedsBuild(pack, seed) ? "Build and play" : "Play";
        copy.IsEnabled = folderButton.IsEnabled = seed is not null;
        spoiler.IsEnabled = seed is not null && File.Exists(Path.Combine(seed.Folder, RandoSeed.SpoilerFile));
        delete.IsEnabled = idle && seed is not null;
    }

    private async Task CopyAsync()
    {
        if (Selected is not { } seed || Clipboard is not { } clipboard) return;
        try { await clipboard.SetTextAsync(seed.ShareLink); }
        catch (Exception error) { Say(error.Message, true); return; }
        Say("Copied " + seed.ShareLink + (seed.DefaultCosmetics ? "" : " (cosmetics are not part of a link).") + " Hash " + seed.Hash + ".");
    }

    private async Task SpoilerAsync()
    {
        if (Selected is not { } seed || !await Ui.AskAsync(this, "Spoiler log", "The spoiler log shows where every item is in seed " + seed.Hash + ". Open it?", "Open it")) return;
        Try(() => HostSystem.Open(Path.Combine(seed.Folder, RandoSeed.SpoilerFile)));
    }

    private async Task DeleteAsync()
    {
        if (Selected is not { } seed) return;
        if (!await Ui.AskAsync(this, "Delete seed", "Delete seed " + seed.Hash + " (" + seed.Seed + ")? Its game, its saves and its spoiler log are removed for good (" + RandoBuilder.Size(seed) / (1024 * 1024)
            + " MB).\n\nYou can make the same seed again from its link, but not its saves.", "Delete")) return;
        Try(() => { RandoBuilder.Delete(seed); Say("Seed " + seed.Hash + " deleted."); });
        RefreshList();
    }
}
