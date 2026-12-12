using System.Drawing;
using System.Reflection;

/// <summary>
/// Every randomizer flag, grouped and named as on the website (RandoOptionInfo), with the website's help text as
/// tooltips. It edits a copy of the flags; the window that opened it reads <see cref="Flags"/> after OK.
/// </summary>
public sealed class RandoOptionsForm : Form
{
    public FFMQLib.Flags Flags { get; }
    private readonly Dictionary<string, Control> editors = new();
    private readonly Dictionary<string, Control> rows = new();
    private readonly ToolTip tips = new() { AutoPopDelay = 30000, InitialDelay = 300 };
    /// <summary>The table of flags (tests scroll it to the end).</summary>
    internal TableLayoutPanel Body { get; private set; } = null!;

    public RandoOptionsForm(FFMQLib.Flags flags, Form owner)
    {
        Flags = RandoGenerator.ReadFlags(RandoGenerator.WriteFlags(flags));
        Text = "Randomizer flags";
        StartPosition = FormStartPosition.CenterParent;
        // Sizes are written at 100% and scaled to the screen: the launcher is per-monitor DPI aware, so its text
        // grows at 125-150% and fixed pixel sizes would cut it off (a streamer's report: the last flags could not be
        // scrolled to). The list is one table in a scrolling panel, so the scroll range is exactly its height.
        ClientSize = new Size(LogicalToDeviceUnits(900), LogicalToDeviceUnits(700));
        MinimumSize = new Size(LogicalToDeviceUnits(700), LogicalToDeviceUnits(480));
        Font = owner.Font; BackColor = owner.BackColor; ForeColor = owner.ForeColor;
        var scroll = new Panel { Dock = DockStyle.Fill, AutoScroll = true, Padding = new Padding(LogicalToDeviceUnits(16), LogicalToDeviceUnits(6), LogicalToDeviceUnits(16), 0) };
        var body = new TableLayoutPanel { Dock = DockStyle.Top, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, ColumnCount = 2, Padding = new Padding(0, 0, 0, LogicalToDeviceUnits(16)) };
        body.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        body.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        scroll.Controls.Add(body);
        Body = body;
        foreach (var section in RandoOptionInfo.Flags.GroupBy(o => o.Section))
        {
            var heading = new Label { Text = section.Key, AutoSize = true, Font = new Font(Font.FontFamily, Font.Size * 1.25f, FontStyle.Bold), Margin = new Padding(0, LogicalToDeviceUnits(12), 0, LogicalToDeviceUnits(4)) };
            body.Controls.Add(heading, 0, body.RowCount++);
            body.SetColumnSpan(heading, 2);
            if (section.Key == RandoOptionInfo.Flags[0].Section)
            {
                var placement = new Label { Text = RandoOptionInfo.ItemsPlacementHeading + " (hover for help)", AutoSize = true, Margin = new Padding(LogicalToDeviceUnits(8), 0, 0, LogicalToDeviceUnits(4)) };
                tips.SetToolTip(placement, RandoOptionInfo.ItemsPlacementHelp);
                body.Controls.Add(placement, 0, body.RowCount++);
                body.SetColumnSpan(placement, 2);
            }
            foreach (var option in section) AddOption(body, option, typeof(FFMQLib.Flags), Flags);
        }
        var buttons = new FlowLayoutPanel { Dock = DockStyle.Bottom, FlowDirection = FlowDirection.RightToLeft, AutoSize = true, Padding = new Padding(LogicalToDeviceUnits(12), LogicalToDeviceUnits(8), LogicalToDeviceUnits(12), LogicalToDeviceUnits(10)) };
        var ok = new Button { Text = "OK", DialogResult = DialogResult.OK, AutoSize = true, FlatStyle = FlatStyle.Flat };
        var cancel = new Button { Text = "Cancel", DialogResult = DialogResult.Cancel, AutoSize = true, FlatStyle = FlatStyle.Flat };
        var reset = new Button { Text = "Website defaults (new Flags)", AutoSize = true, FlatStyle = FlatStyle.Flat };
        reset.Click += (_, _) => { foreach (var p in typeof(FFMQLib.Flags).GetProperties().Where(p => p.CanWrite && p.CanRead)) p.SetValue(Flags, p.GetValue(new FFMQLib.Flags())); Reload(); };
        buttons.Controls.AddRange(new Control[] { ok, cancel, reset });
        Controls.Add(buttons);
        Controls.Add(scroll);
        scroll.BringToFront();      // docked last, so it fills what the button bar leaves
        RandoLayout.FitToScreen(this, owner);
        AcceptButton = ok; CancelButton = cancel;
        foreach (var b in new[] { ok, cancel, reset }) { b.BackColor = BackColor; b.ForeColor = ForeColor; }
        UpdateVisibility();
    }

    private void AddOption(TableLayoutPanel grid, RandoOption option, Type type, object target)
    {
        var property = type.GetProperty(option.Property, BindingFlags.Public | BindingFlags.Instance);
        if (property is null || !property.CanWrite) return;
        var row = grid.RowCount++;
        var label = new Label { Text = option.Label, AutoSize = true, MaximumSize = new Size(LogicalToDeviceUnits(320), 0), Margin = new Padding(LogicalToDeviceUnits(8), LogicalToDeviceUnits(3), LogicalToDeviceUnits(12), LogicalToDeviceUnits(3)), Anchor = AnchorStyles.Left };
        Control editor;
        if (property.PropertyType == typeof(bool))
        {
            var box = new CheckBox { AutoSize = true, Checked = (bool)property.GetValue(target)!, Margin = new Padding(0, LogicalToDeviceUnits(4), 0, LogicalToDeviceUnits(2)), Anchor = AnchorStyles.Left };
            box.CheckedChanged += (_, _) => { property.SetValue(target, box.Checked); UpdateVisibility(); };
            editor = box;
        }
        else
        {
            var combo = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Width = LogicalToDeviceUnits(400), BackColor = BackColor, ForeColor = ForeColor, Margin = new Padding(0, LogicalToDeviceUnits(2), 0, LogicalToDeviceUnits(2)), Anchor = AnchorStyles.Left };
            var choices = option.Choices ?? Enum.GetNames(property.PropertyType).Select(n => new RandoChoice(n, n)).ToList();
            foreach (var choice in choices) combo.Items.Add(choice);
            combo.DisplayMember = nameof(RandoChoice.Label);
            Select(combo, property.GetValue(target)!.ToString()!);
            combo.SelectedIndexChanged += (_, _) =>
            {
                if (combo.SelectedItem is not RandoChoice chosen) return;
                property.SetValue(target, Enum.Parse(property.PropertyType, chosen.Value));
                KeepRange(option.Property);
                UpdateVisibility();
            };
            editor = combo;
        }
        if (option.Help.Length > 0) { tips.SetToolTip(label, option.Help); tips.SetToolTip(editor, option.Help); }
        grid.Controls.Add(label, 0, row);
        grid.Controls.Add(editor, 1, row);
        editors[option.Property] = editor;
        rows[option.Property] = label;
    }

    private static void Select(ComboBox combo, string value)
    {
        for (var i = 0; i < combo.Items.Count; i++)
            if (combo.Items[i] is RandoChoice c && c.Value == value) { combo.SelectedIndex = i; return; }
    }

    /// <summary>The website never lets a scaling range's lower end pass its upper end.</summary>
    private void KeepRange(string changed)
    {
        foreach (var (lower, upper) in new[] { ("EnemiesScalingLower", "EnemiesScalingUpper"), ("BossesScalingLower", "BossesScalingUpper") })
        {
            if (changed != lower && changed != upper) continue;
            var lo = typeof(FFMQLib.Flags).GetProperty(lower)!; var hi = typeof(FFMQLib.Flags).GetProperty(upper)!;
            var l = Convert.ToInt32(lo.GetValue(Flags)); var h = Convert.ToInt32(hi.GetValue(Flags));
            if (l <= h) continue;
            if (changed == lower) hi.SetValue(Flags, lo.GetValue(Flags)); else lo.SetValue(Flags, hi.GetValue(Flags));
            Reload();
        }
    }

    private void Reload()
    {
        foreach (var (name, editor) in editors)
        {
            var value = typeof(FFMQLib.Flags).GetProperty(name)!.GetValue(Flags)!;
            if (editor is CheckBox box) box.Checked = (bool)value;
            else if (editor is ComboBox combo) Select(combo, value.ToString()!);
        }
        UpdateVisibility();
    }

    private void UpdateVisibility()
    {
        foreach (var option in RandoOptionInfo.Flags)
        {
            if (option.VisibleWhenProperty is null || !editors.ContainsKey(option.Property)) continue;
            var value = typeof(FFMQLib.Flags).GetProperty(option.VisibleWhenProperty)?.GetValue(Flags)?.ToString() ?? "";
            var show = (option.VisibleWhenValues is null || option.VisibleWhenValues.Contains(value))
                    && (option.HiddenWhenValues is null || !option.HiddenWhenValues.Contains(value));
            editors[option.Property].Visible = show;
            rows[option.Property].Visible = show;
        }
    }
}

/// <summary>
/// The website's Preferences (cosmetics): they change how the game looks and sounds, never the seed, the flags or the
/// title hash. With all of them at the website's defaults the ROM is byte for byte the website's.
/// </summary>
public sealed class RandoCosmeticsForm : Form
{
    public Dictionary<string, string> Values { get; private set; }
    private readonly FFMQLib.Preferences preferences = new();
    private static readonly HashSet<string> Skip = new() { "AutoDownloadRom" };   // a website download switch
    internal TableLayoutPanel Body { get; private set; } = null!;

    public RandoCosmeticsForm(Dictionary<string, string> current, Form owner)
    {
        Values = new(current);
        foreach (var (name, value) in current) RandoGenerator.SetPreference(preferences, name, value);
        Text = "Randomizer cosmetics";
        StartPosition = FormStartPosition.CenterParent;
        ClientSize = new Size(LogicalToDeviceUnits(760), LogicalToDeviceUnits(460));
        MinimumSize = new Size(LogicalToDeviceUnits(640), LogicalToDeviceUnits(360));
        Font = owner.Font; BackColor = owner.BackColor; ForeColor = owner.ForeColor;
        var tips = new ToolTip { AutoPopDelay = 30000 };
        var scroll = new Panel { Dock = DockStyle.Fill, AutoScroll = true, Padding = new Padding(LogicalToDeviceUnits(16), LogicalToDeviceUnits(12), LogicalToDeviceUnits(16), 0) };
        var grid = new TableLayoutPanel { Dock = DockStyle.Top, AutoSize = true, AutoSizeMode = AutoSizeMode.GrowAndShrink, ColumnCount = 2, Padding = new Padding(0, 0, 0, LogicalToDeviceUnits(16)) };
        scroll.Controls.Add(grid);
        Body = grid;
        grid.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        grid.ColumnStyles.Add(new ColumnStyle(SizeType.AutoSize));
        grid.Controls.Add(new Label { Text = RandoOptionInfo.PreferencesIntro + " Leave them at the defaults to get the website's exact file.", AutoSize = true, MaximumSize = new Size(LogicalToDeviceUnits(700), 0), Margin = new Padding(0, 0, 0, LogicalToDeviceUnits(10)) }, 0, grid.RowCount++);
        grid.SetColumnSpan(grid.GetControlFromPosition(0, 0)!, 2);
        foreach (var option in RandoOptionInfo.Preferences)
        {
            if (Skip.Contains(option.Property)) continue;
            var property = typeof(FFMQLib.Preferences).GetProperty(option.Property);
            if (property is null) continue;
            var row = grid.RowCount++;
            var label = new Label { Text = option.Label, AutoSize = true, MaximumSize = new Size(LogicalToDeviceUnits(250), 0), Margin = new Padding(0, LogicalToDeviceUnits(3), LogicalToDeviceUnits(12), LogicalToDeviceUnits(3)), Anchor = AnchorStyles.Left };
            Control editor;
            if (property.PropertyType == typeof(bool))
            {
                var box = new CheckBox { AutoSize = true, Checked = (bool)property.GetValue(preferences)!, Margin = new Padding(0, LogicalToDeviceUnits(4), 0, LogicalToDeviceUnits(2)), Anchor = AnchorStyles.Left };
                box.CheckedChanged += (_, _) => { property.SetValue(preferences, box.Checked); };
                editor = box;
            }
            else if (property.PropertyType == typeof(ushort))
            {
                // A SNES colour (BGR555); the website shows a colour picker.
                var swatch = new Button { Width = LogicalToDeviceUnits(120), AutoSize = true, FlatStyle = FlatStyle.Flat, Text = "Choose…", Anchor = AnchorStyles.Left };
                void Paint() { var v = (ushort)property.GetValue(preferences)!; swatch.BackColor = Color.FromArgb((v & 31) * 255 / 31, ((v >> 5) & 31) * 255 / 31, ((v >> 10) & 31) * 255 / 31); swatch.ForeColor = swatch.BackColor.GetBrightness() > 0.5f ? Color.Black : Color.White; }
                Paint();
                swatch.Click += (_, _) =>
                {
                    using var dialog = new ColorDialog { Color = swatch.BackColor, FullOpen = true };
                    if (dialog.ShowDialog(this) != DialogResult.OK) return;
                    var c = dialog.Color;
                    property.SetValue(preferences, (ushort)((c.R * 31 / 255) | ((c.G * 31 / 255) << 5) | ((c.B * 31 / 255) << 10)));
                    Paint();
                };
                editor = swatch;
            }
            else
            {
                var combo = new ComboBox { DropDownStyle = ComboBoxStyle.DropDownList, Width = LogicalToDeviceUnits(420), BackColor = BackColor, ForeColor = ForeColor, DisplayMember = nameof(RandoChoice.Label), Margin = new Padding(0, LogicalToDeviceUnits(2), 0, LogicalToDeviceUnits(2)), Anchor = AnchorStyles.Left };
                var choices = option.Choices ?? Enum.GetNames(property.PropertyType).Select(n => new RandoChoice(n, n)).ToList();
                foreach (var choice in choices) combo.Items.Add(choice);
                var now = property.GetValue(preferences)?.ToString() ?? "";
                for (var i = 0; i < combo.Items.Count; i++) if (((RandoChoice)combo.Items[i]!).Value == now) combo.SelectedIndex = i;
                combo.SelectedIndexChanged += (_, _) =>
                {
                    if (combo.SelectedItem is RandoChoice c) RandoGenerator.SetPreference(preferences, option.Property, c.Value);
                };
                editor = combo;
            }
            if (option.Help.Length > 0) { tips.SetToolTip(label, option.Help); tips.SetToolTip(editor, option.Help); }
            grid.Controls.Add(label, 0, row);
            grid.Controls.Add(editor, 1, row);
        }
        var buttons = new FlowLayoutPanel { Dock = DockStyle.Bottom, FlowDirection = FlowDirection.RightToLeft, AutoSize = true, Padding = new Padding(LogicalToDeviceUnits(12), LogicalToDeviceUnits(8), LogicalToDeviceUnits(12), LogicalToDeviceUnits(10)) };
        var ok = new Button { Text = "OK", AutoSize = true, FlatStyle = FlatStyle.Flat, BackColor = BackColor, ForeColor = ForeColor };
        var cancel = new Button { Text = "Cancel", DialogResult = DialogResult.Cancel, AutoSize = true, FlatStyle = FlatStyle.Flat, BackColor = BackColor, ForeColor = ForeColor };
        var defaults = new Button { Text = "Website defaults", AutoSize = true, FlatStyle = FlatStyle.Flat, BackColor = BackColor, ForeColor = ForeColor };
        ok.Click += (_, _) => { Values = Changed(); DialogResult = DialogResult.OK; };
        defaults.Click += (_, _) => { Values = new(); DialogResult = DialogResult.OK; };
        buttons.Controls.AddRange(new Control[] { ok, cancel, defaults });
        Controls.Add(buttons);
        Controls.Add(scroll);
        scroll.BringToFront();
        RandoLayout.FitToScreen(this, owner);
        CancelButton = cancel;
    }

    /// <summary>Only what differs from the website's defaults is kept.</summary>
    private Dictionary<string, string> Changed()
    {
        var defaults = new FFMQLib.Preferences();
        var result = new Dictionary<string, string>();
        foreach (var option in RandoOptionInfo.Preferences)
        {
            if (Skip.Contains(option.Property)) continue;
            var property = typeof(FFMQLib.Preferences).GetProperty(option.Property);
            if (property is null) continue;
            var value = property.GetValue(preferences)?.ToString() ?? "";
            if (value != (property.GetValue(defaults)?.ToString() ?? "")) result[option.Property] = value;
        }
        return result;
    }
}
