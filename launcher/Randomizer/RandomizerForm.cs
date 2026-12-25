using System.Diagnostics;
using System.Drawing;
using Companion.Launcher.Core;

/// <summary>
/// The Randomizer window: make a seed of the official FFMQ Randomizer (the same one as www.ffmqrando.net), build the
/// game for it, and keep a library of seeds, each with its own saves. Opened from the Randomizer button beside Play.
/// </summary>
public sealed class RandomizerForm : Form
{
    private readonly Func<(string Folder, string Rom)> current;
    private readonly string pack;
    private readonly string? problem;
    private readonly List<(string File, string Name)> presets;
    private const string CustomFlags = "(custom flags)";

    private readonly TextBox paste = new(), seedBox = new(), flagsBox = new();
    private readonly ComboBox presetBox = new() { DropDownStyle = ComboBoxStyle.DropDownList };
    private readonly Label hashLabel = new(), cosmeticsLabel = new(), effectsLabel = new(), pasteNote = new(), statusLabel = new();
    private readonly CheckBox raceBox = new() { Text = "Race seed: only mods that leave the game's rules alone", AutoSize = true };
    private readonly Button roll = new(), editFlags = new(), cosmeticsButton = new(), make = new();
    private readonly ProgressBar progressBar = new() { Style = ProgressBarStyle.Continuous, Maximum = 1000, Height = 14 };
    private readonly ListView list = new() { View = View.Details, FullRowSelect = true, MultiSelect = false, HideSelection = false, HeaderStyle = ColumnHeaderStyle.Nonclickable };
    private readonly Button play = new(), rebuild = new(), copyLink = new(), spoiler = new(), openFolder = new(), delete = new();
    private readonly ToolTip tips = new() { AutoPopDelay = 30000, InitialDelay = 300, ReshowDelay = 100 };
    private Dictionary<string, string> cosmetics = new();
    private CancellationTokenSource? busy;
    private bool updating;

    public RandomizerForm(Func<(string Folder, string Rom)> current, Form? owner)
    {
        this.current = current;
        pack = RandoBuilder.Pack(current().Folder, out problem);
        presets = RandoGenerator.Presets().ToList();
        Text = "Randomizer - Final Fantasy Mystic Quest";
        StartPosition = owner is null ? FormStartPosition.CenterScreen : FormStartPosition.CenterParent;
        // Sizes are written at 100% and scaled to the screen (D): the launcher is per-monitor DPI aware, so text
        // grows at 125-150% while fixed pixel sizes would not.
        ClientSize = new Size(D(940), D(860));
        MinimumSize = new Size(D(820), D(560));
        Font = owner?.Font ?? new Font("Segoe UI", 9.5f);
        if (owner is not null) { BackColor = owner.BackColor; ForeColor = owner.ForeColor; Icon = owner.Icon; }
        Build();
        RandoLayout.FitToScreen(this, owner);
        Theme(this);
        LoadNew();
        RefreshList();
        if (problem is not null) Status(problem, error: true);
        FormClosing += (_, e) =>
        {
            if (busy is null) return;
            if (MessageBox.Show(this, "A seed is being built. Stop the build and close?", Text, MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes) e.Cancel = true;
            else busy.Cancel();
        };
    }

    // ---------------------------------------------------------------- layout

    private void Build()
    {
        // One column in a scrolling panel: the scroll range is exactly the column's height, so the bottom of the
        // window is always reachable on small or scaled screens.
        var scroller = new Panel { Dock = DockStyle.Fill, AutoScroll = true, Padding = new Padding(D(18), D(14), D(18), 0) };
        var root = new TableLayoutPanel { Dock = DockStyle.Top, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, ColumnCount = 1, Padding = new Padding(0, 0, 0, D(14)) };
        scroller.Controls.Add(root);
        Controls.Add(scroller);
        Body = root;

        root.Controls.Add(Heading("New seed"));
        root.Controls.Add(Note("The official randomizer from ffmqrando.net, version " + RandoGenerator.Version + ". A seed made here is the same as the website's: you can race it, share it and compare its hash with players on the website or on emulators."));

        pasteNote.Text = "Paste a link from www.ffmqrando.net, a flag string, or a seed's file name (FFMQR_" + RandoGenerator.Version + "_SEED_FLAGS.sfc):";
        pasteNote.AutoSize = true; pasteNote.Margin = new Padding(0, D(8), 0, D(2));
        root.Controls.Add(pasteNote);
        paste.Width = D(860); paste.PlaceholderText = "https://www.ffmqrando.net/?s=1A2B3C4D&f=…";
        paste.TextChanged += (_, _) => FromPaste();
        root.Controls.Add(paste);

        var grid = new TableLayoutPanel { ColumnCount = 2, AutoSize = true, Margin = new Padding(0, D(10), 0, 0) };
        grid.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        grid.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        seedBox.Width = D(120); seedBox.MaxLength = 8; seedBox.CharacterCasing = CharacterCasing.Upper;
        seedBox.TextChanged += (_, _) => { if (!updating) SeedChanged(); };
        Setup(roll, "Roll", (_, _) => { seedBox.Text = RandoLink.Roll(); });
        AddRow(grid, "Seed", Flow(seedBox, roll), null);
        presetBox.Width = D(300);
        presetBox.Items.AddRange(presets.Select(p => (object)p.Name).Append(CustomFlags).ToArray());
        presetBox.SelectedIndexChanged += (_, _) => { if (!updating) PresetChanged(); };
        AddRow(grid, "Flags from", presetBox, null);
        flagsBox.Width = D(420); flagsBox.Font = new Font(FontFamily.GenericMonospace, Font.Size);
        flagsBox.TextChanged += (_, _) => { if (!updating) FlagsTyped(); };
        Setup(editFlags, "Edit flags…", (_, _) => EditFlags());
        AddRow(grid, "Flags", Flow(flagsBox, editFlags), null);
        hashLabel.AutoSize = true; hashLabel.Font = new Font(Font.FontFamily, Font.Size + 3, FontStyle.Bold);
        AddRow(grid, "Title hash", hashLabel, null);
        Setup(cosmeticsButton, "Cosmetics…", (_, _) => EditCosmetics());
        cosmeticsLabel.AutoSize = true; cosmeticsLabel.Margin = new Padding(D(10), D(7), 0, 0);
        AddRow(grid, "Cosmetics", Flow(cosmeticsButton, cosmeticsLabel), null);
        root.Controls.Add(grid);
        tips.SetToolTip(hashLabel, "The 8 letters on the game's title screen, made from the seed and flags. Everyone in a race must see the same.");
        tips.SetToolTip(presetBox, "The website's presets. Weighted presets pick their flags from the seed, as on the website.");

        raceBox.Margin = new Padding(0, D(8), 0, 0);
        raceBox.CheckedChanged += (_, _) => ShowEffects();
        tips.SetToolTip(raceBox, "Turns off, for this seed, the mods that change the game's rules: cheats, rewards, difficulty, enemy HP, faster battles, smarter allies, Silence works, and the spell-targeting change. Widescreen, music packs and display settings stay.");
        root.Controls.Add(raceBox);
        effectsLabel.AutoSize = true; effectsLabel.MaximumSize = new Size(D(860), 0); effectsLabel.Margin = new Padding(0, D(4), 0, 0);
        root.Controls.Add(effectsLabel);

        Setup(make, "Make seed and build its game", (_, _) => _ = MakeAsync());
        make.Font = new Font(Font, FontStyle.Bold); make.Padding = new Padding(D(10), D(4), D(10), D(4)); make.Margin = new Padding(0, D(12), 0, D(6));
        root.Controls.Add(make);
        progressBar.Width = D(860); progressBar.Height = D(14); progressBar.Visible = false;
        root.Controls.Add(progressBar);
        statusLabel.AutoSize = true; statusLabel.MaximumSize = new Size(D(860), 0);
        root.Controls.Add(statusLabel);

        root.Controls.Add(Heading("Your seeds"));
        root.Controls.Add(Note("Each seed is its own game with its own saves. Your display, controls and widescreen settings come from the Companion; your mods do too, except those shown above as off for seeds."));
        list.Width = D(860); list.Height = D(170);
        list.Columns.Add("Hash", D(100)); list.Columns.Add("Seed", D(90)); list.Columns.Add("Flags from", D(190));
        list.Columns.Add("Made", D(130)); list.Columns.Add("Last played", D(130)); list.Columns.Add("Status", D(200));
        list.SelectedIndexChanged += (_, _) => UpdateButtons();
        list.DoubleClick += (_, _) => { if (play.Enabled) _ = PlayAsync(); };
        root.Controls.Add(list);
        Setup(play, "Play", (_, _) => _ = PlayAsync());
        play.Font = new Font(Font, FontStyle.Bold);
        Setup(rebuild, "Build again", (_, _) => _ = RebuildAsync());
        Setup(copyLink, "Copy share link", (_, _) => CopyLink());
        Setup(spoiler, "Spoiler log…", (_, _) => OpenSpoiler());
        Setup(openFolder, "Open folder", (_, _) => { if (Selected() is { } s) Process.Start(new ProcessStartInfo { FileName = s.Folder, UseShellExecute = true })?.Dispose(); });
        Setup(delete, "Delete…", (_, _) => DeleteSeed());
        root.Controls.Add(Flow(play, rebuild, copyLink, spoiler, openFolder, delete));

        var credit = new LinkLabel
        {
            Text = "Randomizer: Final Fantasy Mystic Quest Randomizer by wildham and contributors (MIT). www.ffmqrando.net · github.com/wildham0/FFMQRando",
            AutoSize = true, MaximumSize = new Size(D(860), 0), Margin = new Padding(0, D(14), 0, 0),
        };
        credit.Links.Add(credit.Text.IndexOf("www.ffmqrando.net", StringComparison.Ordinal), "www.ffmqrando.net".Length, "https://www.ffmqrando.net/");
        credit.Links.Add(credit.Text.IndexOf("github.com", StringComparison.Ordinal), "github.com/wildham0/FFMQRando".Length, "https://github.com/wildham0/FFMQRando");
        credit.LinkClicked += (_, e) => Process.Start(new ProcessStartInfo { FileName = (string)e.Link!.LinkData!, UseShellExecute = true })?.Dispose();
        root.Controls.Add(credit);
    }

    /// <summary>A size written at 100% scaling, in this screen's pixels.</summary>
    private int D(int pixels) => LogicalToDeviceUnits(pixels);
    /// <summary>The window's one column (tests scroll it to the end).</summary>
    internal TableLayoutPanel Body { get; private set; } = null!;

    private Label Heading(string text) => new() { Text = text, AutoSize = true, Font = new Font(Font.FontFamily, Font.Size * 1.35f, FontStyle.Bold), Margin = new Padding(0, D(10), 0, D(4)) };
    private Label Note(string text) => new() { Text = text, AutoSize = true, MaximumSize = new Size(D(860), 0), Margin = new Padding(0, 0, 0, D(2)) };

    private static FlowLayoutPanel Flow(params Control[] controls)
    {
        var flow = new FlowLayoutPanel { AutoSize = true, WrapContents = false, Margin = new Padding(0) };
        flow.Controls.AddRange(controls);
        return flow;
    }

    private void AddRow(TableLayoutPanel grid, string label, Control control, string? tip)
    {
        var row = grid.RowCount++;
        grid.Controls.Add(new Label { Text = label, AutoSize = true, MinimumSize = new Size(D(110), 0), Margin = new Padding(0, D(3), D(8), D(3)), Anchor = AnchorStyles.Left }, 0, row);
        control.Anchor = AnchorStyles.Left;
        grid.Controls.Add(control, 1, row);
    }

    private void Setup(Button button, string text, EventHandler click)
    {
        button.Text = text; button.AutoSize = true; button.FlatStyle = FlatStyle.Flat; button.Cursor = Cursors.Hand;
        button.Margin = new Padding(0, D(3), D(8), D(3));
        button.Click += click;
    }

    private void Theme(Control root)
    {
        foreach (Control child in root.Controls)
        {
            if (child is TextBox or ComboBox or ListView) { child.BackColor = Shade(BackColor, 14); child.ForeColor = ForeColor; }
            if (child is Button button) { button.BackColor = Shade(BackColor, 10); button.ForeColor = ForeColor; button.FlatAppearance.BorderColor = Shade(ForeColor, -60); }
            if (child is LinkLabel link) { link.LinkColor = Color.FromArgb(120, 180, 255); link.ActiveLinkColor = link.LinkColor; }
            Theme(child);
        }
    }

    private static Color Shade(Color c, int amount)
    {
        var dark = c.GetBrightness() < 0.5f;
        int f(int v) => Math.Clamp(v + (dark ? amount : -amount), 0, 255);
        return Color.FromArgb(f(c.R), f(c.G), f(c.B));
    }

    // ---------------------------------------------------------------- new seed

    private void LoadNew()
    {
        updating = true;
        seedBox.Text = RandoLink.Roll();
        var index = presets.FindIndex(p => p.File == RandoGenerator.DefaultPreset);
        presetBox.SelectedIndex = index >= 0 ? index : presetBox.Items.Count - 1;
        updating = false;
        PresetChanged();
        ShowCosmetics();
    }

    private string? PresetFile => presetBox.SelectedIndex >= 0 && presetBox.SelectedIndex < presets.Count ? presets[presetBox.SelectedIndex].File : null;

    private void SeedChanged()
    {
        if (PresetFile is not null) PresetChanged();
        else ShowHash();
    }

    private void PresetChanged()
    {
        if (PresetFile is not { } file || !RandoLink.IsSeed(seedBox.Text)) { ShowHash(); return; }
        try
        {
            var flags = RandoGenerator.ResolvePreset(file, seedBox.Text);
            updating = true; flagsBox.Text = flags; updating = false;
        }
        catch (Exception error) { Status("That preset could not be read: " + error.Message, error: true); }
        ShowHash();
    }

    private void FlagsTyped()
    {
        updating = true; presetBox.SelectedIndex = presetBox.Items.Count - 1; updating = false;
        ShowHash();
    }

    private void FromPaste()
    {
        var parsed = RandoLink.Parse(paste.Text);
        if (paste.Text.Trim().Length == 0) { pasteNote.ForeColor = ForeColor; return; }
        if (parsed is null) { Status("That is not a randomizer link, flag string or seed file name.", error: true); return; }
        if (parsed.Version is { } version && version != RandoGenerator.Version)
        {
            Status(version == "dev"
                ? "That link is from the beta site (dev.ffmqrando.net). This game makes seeds of the main site's version " + RandoGenerator.Version + ", which can differ."
                : "That seed was made with randomizer " + version + "; this game makes " + RandoGenerator.Version + " seeds, which can differ. Use a " + RandoGenerator.Version + " link to match.", error: true);
        }
        updating = true;
        if (parsed.Seed is { } seed) seedBox.Text = seed;
        if (parsed.Flags is { } flags) { flagsBox.Text = flags; presetBox.SelectedIndex = presetBox.Items.Count - 1; }
        updating = false;
        // A seed alone: a weighted preset picks its flags from it, as when it is typed.
        if (parsed.Flags is null) SeedChanged(); else ShowHash();
        if (parsed.Version is null || parsed.Version == RandoGenerator.Version)
            Status(parsed.Seed is not null && parsed.Flags is not null ? "Seed and flags filled in from what you pasted." : parsed.Flags is not null ? "Flags filled in; keep or roll the seed." : "Seed filled in.");
    }

    private bool ValidFlags(out string flags)
    {
        flags = flagsBox.Text.Trim();
        if (!RandoLink.IsFlags(flags)) return false;
        try { flags = RandoGenerator.Canonical(flags); return true; }
        catch (Exception) { return false; }
    }

    private void ShowHash()
    {
        if (!RandoLink.IsSeed(seedBox.Text.Trim())) { hashLabel.Text = "type a seed (up to 8 characters, 0-9 and A-F)"; hashLabel.ForeColor = Color.IndianRed; return; }
        if (!ValidFlags(out var flags)) { hashLabel.Text = "these flags are not valid for randomizer " + RandoGenerator.Version; hashLabel.ForeColor = Color.IndianRed; return; }
        hashLabel.Text = RandoGenerator.TitleHash(seedBox.Text.Trim(), flags);
        hashLabel.ForeColor = ForeColor;
    }

    private void EditFlags()
    {
        if (!ValidFlags(out var flags)) { Status("Fix the flags first, or pick a preset.", error: true); return; }
        using var editor = new RandoOptionsForm(RandoGenerator.ReadFlags(flags), this);
        if (editor.ShowDialog(this) != DialogResult.OK) return;
        var edited = RandoGenerator.WriteFlags(editor.Flags);
        if (edited == flags) return;
        updating = true; flagsBox.Text = edited; presetBox.SelectedIndex = presetBox.Items.Count - 1; updating = false;
        ShowHash();
    }

    private void EditCosmetics()
    {
        using var editor = new RandoCosmeticsForm(cosmetics, this);
        if (editor.ShowDialog(this) != DialogResult.OK) return;
        cosmetics = editor.Values;
        ShowCosmetics();
    }

    private void ShowCosmetics() =>
        cosmeticsLabel.Text = cosmetics.Count == 0
            ? "Website defaults (the ROM is byte for byte the website's)"
            : cosmetics.Count + " changed (same seed, flags and hash; a different file from the website's)";

    private void ShowEffects()
    {
        string? state = null;
        try { var path = ModCatalog.StatePath(current().Folder); if (File.Exists(path)) state = File.ReadAllText(path); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        var effects = SeedRules.Effects(state, raceBox.Checked);
        effectsLabel.Text = effects.Count == 0 ? "" : "For this seed: " + string.Join(" ", effects);
    }

    // ---------------------------------------------------------------- make / build / play

    private async Task MakeAsync()
    {
        if (problem is not null) { Status(problem, error: true); return; }
        var seedText = seedBox.Text.Trim();
        if (!RandoLink.IsSeed(seedText)) { Status("The seed must be up to 8 characters, 0-9 and A-F.", error: true); return; }
        if (!ValidFlags(out var flags)) { Status("These flags are not valid for randomizer " + RandoGenerator.Version + ".", error: true); return; }
        var (folder, rom) = current();
        var presetName = PresetFile is not null ? presets[presetBox.SelectedIndex].Name.Replace(" (the website's default)", "") : "";
        var race = raceBox.Checked;
        var chosen = new Dictionary<string, string>(cosmetics);
        RandoSeed? made = null;
        await Busy(async (progress, token) =>
        {
            progress.Report(new("Making the seed…", null));
            made = await Task.Run(() => RandoBuilder.Create(pack, rom, seedText, flags, presetName, chosen, race), token);
            RefreshList(made);
            if (!RandoBuilder.NeedsBuild(pack, made)) return;
            await RandoBuilder.BuildAsync(pack, made, progress, token);
        });
        if (made is not null)
        {
            RefreshList(made);
            if (made.IsBuilt && !RandoBuilder.NeedsBuild(pack, made)) Status("Seed " + made.Hash + " is ready. Press Play.");
        }
    }

    private async Task RebuildAsync()
    {
        if (Selected() is not { } seed) return;
        await Busy((progress, token) => RandoBuilder.BuildAsync(pack, seed, progress, token));
        RefreshList(seed);
        if (seed.IsBuilt) Status("Seed " + seed.Hash + " is built.");
    }

    private async Task PlayAsync()
    {
        if (Selected() is not { } seed || problem is not null) return;
        if (RandoBuilder.NeedsBuild(pack, seed))
        {
            await Busy((progress, token) => RandoBuilder.BuildAsync(pack, seed, progress, token));
            if (RandoBuilder.NeedsBuild(pack, seed)) { RefreshList(seed); return; }
        }
        try
        {
            using var process = RandoBuilder.Play(pack, seed, current().Folder);
            Status("Started seed " + seed.Hash + ". Check that the title screen shows " + seed.Hash + ".");
        }
        catch (Exception error) { Status(error.Message, error: true); }
        RefreshList(seed);
    }

    private async Task Busy(Func<IProgress<OperationProgress>, CancellationToken, Task> work)
    {
        if (busy is not null) return;
        busy = new CancellationTokenSource();
        Enable(false);
        progressBar.Visible = true; progressBar.Value = 0;
        var progress = new Progress<OperationProgress>(p =>
        {
            if (p.Fraction is { } f) progressBar.Value = (int)Math.Clamp(f * 1000, 0, 1000);
            if (!string.IsNullOrWhiteSpace(p.Detail)) Status(p.Detail);
        });
        try { await work(progress, busy.Token); }
        catch (OperationCanceledException) { Status("Stopped."); }
        catch (Exception error) { Status(error.Message, error: true); }
        finally
        {
            busy.Dispose(); busy = null;
            if (!IsDisposed)
            {
                progressBar.Visible = false;
                Enable(true);
            }
        }
    }

    private void Enable(bool on)
    {
        foreach (var control in new Control[] { make, paste, seedBox, roll, presetBox, flagsBox, editFlags, cosmeticsButton, raceBox, list })
            control.Enabled = on;
        if (on) UpdateButtons();
        else foreach (var b in new[] { play, rebuild, copyLink, spoiler, openFolder, delete }) b.Enabled = false;
    }

    private void Status(string text, bool error = false)
    {
        if (IsDisposed) return;
        statusLabel.Text = text;
        statusLabel.ForeColor = error ? Color.IndianRed : ForeColor;
    }

    // ---------------------------------------------------------------- seed list

    private void RefreshList(RandoSeed? select = null)
    {
        if (IsDisposed) return;
        var selectedId = select?.Id ?? Selected()?.Id;
        list.BeginUpdate();
        list.Items.Clear();
        if (pack.Length > 0)
            foreach (var seed in RandoSeed.All(RandoBuilder.SeedsRoot(pack)))
            {
                var status = !seed.IsBuilt ? "not built" : RandoBuilder.NeedsBuild(pack, seed) ? "build again (game updated)" : "ready";
                if (seed.Race) status += ", race";
                if (!seed.DefaultCosmetics) status += ", cosmetics";
                if (seed.RandomizerVersion != RandoGenerator.Version) status += ", v" + seed.RandomizerVersion;
                var item = new ListViewItem(new[]
                {
                    seed.Hash, seed.Seed, seed.Preset.Length > 0 ? seed.Preset : "custom flags",
                    seed.Created.ToString("yyyy-MM-dd HH:mm"), seed.LastPlayed?.ToString("yyyy-MM-dd HH:mm") ?? "", status,
                }) { Tag = seed, ToolTipText = seed.ShareLink };
                list.Items.Add(item);
                if (seed.Id == selectedId) item.Selected = true;
            }
        if (list.SelectedItems.Count == 0 && list.Items.Count > 0) list.Items[0].Selected = true;
        list.EndUpdate();
        UpdateButtons();
        ShowEffects();
    }

    private RandoSeed? Selected() => list.SelectedItems.Count == 1 ? list.SelectedItems[0].Tag as RandoSeed : null;

    private void UpdateButtons()
    {
        var seed = Selected();
        var idle = busy is null;
        play.Enabled = idle && seed is not null && problem is null;
        play.Text = seed is not null && RandoBuilder.NeedsBuild(pack, seed) ? "Build and play" : "Play";
        rebuild.Enabled = idle && seed is not null && problem is null;
        copyLink.Enabled = seed is not null;
        spoiler.Enabled = seed is not null && File.Exists(Path.Combine(seed.Folder, RandoSeed.SpoilerFile));
        openFolder.Enabled = seed is not null;
        delete.Enabled = idle && seed is not null;
    }

    private void CopyLink()
    {
        if (Selected() is not { } seed) return;
        Clipboard.SetText(seed.ShareLink);
        Status("Copied " + seed.ShareLink + (seed.DefaultCosmetics ? "" : " (cosmetics are not part of a link).") + " Hash " + seed.Hash + ".");
    }

    private void OpenSpoiler()
    {
        if (Selected() is not { } seed) return;
        if (MessageBox.Show(this, "The spoiler log shows where every item is in seed " + seed.Hash + ". Open it?", "Spoiler log", MessageBoxButtons.YesNo, MessageBoxIcon.Warning, MessageBoxDefaultButton.Button2) != DialogResult.Yes) return;
        Process.Start(new ProcessStartInfo { FileName = Path.Combine(seed.Folder, RandoSeed.SpoilerFile), UseShellExecute = true })?.Dispose();
    }

    private void DeleteSeed()
    {
        if (Selected() is not { } seed) return;
        var size = RandoBuilder.Size(seed) / (1024 * 1024);
        if (MessageBox.Show(this, "Delete seed " + seed.Hash + " (" + seed.Seed + ")? Its game, its saves and its spoiler log are removed for good (" + size + " MB).\n\nYou can make the same seed again from its link, but not its saves.",
                "Delete seed", MessageBoxButtons.YesNo, MessageBoxIcon.Warning, MessageBoxDefaultButton.Button2) != DialogResult.Yes) return;
        try { RandoBuilder.Delete(seed); Status("Seed " + seed.Hash + " deleted."); }
        catch (Exception error) { Status(error.Message, error: true); }
        RefreshList();
    }
}
