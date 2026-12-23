using System.Reflection;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;

/// <summary>A form of named options over an object's properties: a check box, a list or a colour for each.</summary>
internal sealed class OptionGrid : Grid
{
    private readonly object target;
    private readonly Action<string>? changed;
    private readonly Dictionary<string, (Control Label, Control Editor, PropertyInfo Property)> rows = new();
    private bool loading;

    public OptionGrid(object target, Action<string>? changed)
    {
        this.target = target; this.changed = changed;
        ColumnDefinitions = new ColumnDefinitions("2*,3*");
    }

    public void Wide(Control control) { SetRow(control, RowDefinitions.Count); SetColumnSpan(control, 2); RowDefinitions.Add(new RowDefinition(GridLength.Auto)); Children.Add(control); }

    public void Add(RandoOption option)
    {
        if (target.GetType().GetProperty(option.Property, BindingFlags.Public | BindingFlags.Instance) is not { CanWrite: true } property) return;
        var label = Ui.Words(option.Label);
        label.Margin = new Thickness(8, 6, 14, 6);
        Control editor;
        if (property.PropertyType == typeof(bool))
        {
            var box = new CheckBox();
            box.IsCheckedChanged += (_, _) => { if (!loading) { property.SetValue(target, box.IsChecked == true); changed?.Invoke(option.Property); } };
            editor = box;
        }
        else if (property.PropertyType == typeof(ushort))
        {
            // A SNES colour, 5 bits each for red, green and blue: one slider per colour, with the result beside them.
            var swatch = new Border { Width = 44, Height = 44, CornerRadius = new CornerRadius(4), Margin = new Thickness(0, 0, 12, 0), BorderBrush = Ui.Muted, BorderThickness = new Thickness(1) };
            var sliders = new[] { "Red", "Green", "Blue" }.Select(name => new Slider { Minimum = 0, Maximum = 31, Width = 90, TickFrequency = 1, IsSnapToTickEnabled = true, Margin = new Thickness(0, 0, 10, 0), Tag = name }).ToArray();
            foreach (var slider in sliders) { ToolTip.SetTip(slider, slider.Tag); Avalonia.Automation.AutomationProperties.SetName(slider, option.Label + ", " + slider.Tag); }
            void Paint() => swatch.Background = new SolidColorBrush(Color.FromRgb((byte)(sliders[0].Value * 255 / 31), (byte)(sliders[1].Value * 255 / 31), (byte)(sliders[2].Value * 255 / 31)));
            foreach (var slider in sliders)
                slider.ValueChanged += (_, _) =>
                {
                    Paint();
                    if (!loading) property.SetValue(target, (ushort)((int)sliders[0].Value | ((int)sliders[1].Value << 5) | ((int)sliders[2].Value << 10)));
                };
            editor = Ui.Row(new Control[] { swatch }.Concat(sliders).ToArray());
            editor.Tag = sliders; Paint();
        }
        else
        {
            var choices = option.Choices ?? Enum.GetNames(property.PropertyType).Select(name => new RandoChoice(name, name)).ToList();
            var combo = new ComboBox { ItemsSource = choices, HorizontalAlignment = HorizontalAlignment.Stretch, DisplayMemberBinding = null, ItemTemplate = new Avalonia.Controls.Templates.FuncDataTemplate<RandoChoice>((choice, _) => new TextBlock { Text = choice?.Label ?? "", TextTrimming = TextTrimming.CharacterEllipsis }) };
            combo.SelectionChanged += (_, _) =>
            {
                if (loading || combo.SelectedItem is not RandoChoice chosen) return;
                if (target is FFMQLib.Preferences preferences) RandoGenerator.SetPreference(preferences, option.Property, chosen.Value);
                else property.SetValue(target, Enum.Parse(property.PropertyType, chosen.Value));
                changed?.Invoke(option.Property);
            };
            editor = combo;
        }
        editor.Name = "rando:" + option.Property;
        editor.Margin = new Thickness(0, 3);
        Avalonia.Automation.AutomationProperties.SetName(editor, option.Label);
        if (option.Help.Length > 0) { ToolTip.SetTip(label, option.Help); ToolTip.SetTip(editor, option.Help); }
        var row = RowDefinitions.Count;
        RowDefinitions.Add(new RowDefinition(GridLength.Auto));
        SetRow(label, row); SetRow(editor, row); SetColumn(editor, 1);
        Children.Add(label); Children.Add(editor);
        rows[option.Property] = (label, editor, property);
    }

    /// <summary>Shows the object's values as they are now.</summary>
    public void Reload()
    {
        loading = true;
        try
        {
            foreach (var (_, editor, property) in rows.Values)
            {
                var value = property.GetValue(target);
                if (editor is CheckBox box) box.IsChecked = (bool)value!;
                else if (editor is ComboBox combo) combo.SelectedItem = ((IEnumerable<RandoChoice>)combo.ItemsSource!).FirstOrDefault(choice => choice.Value == value?.ToString());
                else if (editor.Tag is Slider[] sliders) for (var i = 0; i < 3; i++) sliders[i].Value = ((ushort)value! >> (5 * i)) & 31;
            }
        }
        finally { loading = false; }
    }

    public void Show(string property, bool visible) { if (rows.TryGetValue(property, out var row)) row.Label.IsVisible = row.Editor.IsVisible = visible; }
}

/// <summary>Every randomizer flag, grouped and named as on the website, with the website's help as tooltips. Edits a copy.</summary>
internal sealed class RandoFlagsWindow : Window
{
    public FFMQLib.Flags Flags { get; }
    private readonly OptionGrid grid;

    /// <summary>ShowDialog returns true for OK.</summary>
    public RandoFlagsWindow(FFMQLib.Flags flags)
    {
        Flags = RandoGenerator.ReadFlags(RandoGenerator.WriteFlags(flags));
        Ui.Style(this, "Randomizer flags", 860, 720);
        grid = new OptionGrid(Flags, Changed);
        foreach (var section in RandoOptionInfo.Flags.GroupBy(option => option.Section))
        {
            var heading = Ui.Words(section.Key, 19, Ui.Accent, true);
            heading.Margin = new Thickness(0, 16, 0, 6);
            grid.Wide(heading);
            if (section.Key == RandoOptionInfo.Flags[0].Section)
            {
                var placement = Ui.Words(RandoOptionInfo.ItemsPlacementHeading + " (hover for help)", 14, Ui.Muted);
                placement.Margin = new Thickness(8, 0, 0, 4);
                ToolTip.SetTip(placement, RandoOptionInfo.ItemsPlacementHelp);
                grid.Wide(placement);
            }
            foreach (var option in section) grid.Add(option);
        }
        var buttons = Ui.Row(Ui.Button("OK", "flags.ok", () => Close(true), true), Ui.Button("Cancel", "flags.cancel", () => Close(false)), Ui.Button("Website defaults (new Flags)", "flags.reset", () =>
        {
            var fresh = new FFMQLib.Flags();
            foreach (var property in typeof(FFMQLib.Flags).GetProperties().Where(property => property.CanWrite && property.CanRead)) property.SetValue(Flags, property.GetValue(fresh));
            Refresh();
        }));
        buttons.Margin = new Thickness(20, 12);
        DockPanel.SetDock(buttons, Dock.Bottom);
        Content = new DockPanel { Children = { buttons, new ScrollViewer { Content = grid, Padding = new Thickness(20, 0, 28, 20) } } };
        Refresh();
    }

    private void Changed(string property)
    {
        // The website never lets a scaling range's lower end pass its upper end.
        foreach (var (lower, upper) in new[] { ("EnemiesScalingLower", "EnemiesScalingUpper"), ("BossesScalingLower", "BossesScalingUpper") })
        {
            if (property != lower && property != upper) continue;
            var low = typeof(FFMQLib.Flags).GetProperty(lower)!; var high = typeof(FFMQLib.Flags).GetProperty(upper)!;
            if (Convert.ToInt32(low.GetValue(Flags)) <= Convert.ToInt32(high.GetValue(Flags))) continue;
            if (property == lower) high.SetValue(Flags, low.GetValue(Flags)); else low.SetValue(Flags, high.GetValue(Flags));
        }
        Refresh();
    }

    private void Refresh()
    {
        grid.Reload();
        foreach (var option in RandoOptionInfo.Flags)
        {
            if (option.VisibleWhenProperty is null) continue;
            var value = typeof(FFMQLib.Flags).GetProperty(option.VisibleWhenProperty)?.GetValue(Flags)?.ToString() ?? "";
            grid.Show(option.Property, (option.VisibleWhenValues is null || option.VisibleWhenValues.Contains(value)) && (option.HiddenWhenValues is null || !option.HiddenWhenValues.Contains(value)));
        }
    }
}

/// <summary>The website's Preferences: how the game looks and sounds, never the seed, the flags or the title hash.</summary>
internal sealed class RandoCosmeticsWindow : Window
{
    private static readonly HashSet<string> Skip = new() { "AutoDownloadRom" };   // a website download switch
    private readonly FFMQLib.Preferences preferences = new();
    public Dictionary<string, string> Values { get; private set; }

    /// <summary>ShowDialog returns true when <see cref="Values"/> is the new choice.</summary>
    public RandoCosmeticsWindow(Dictionary<string, string> current)
    {
        Values = new(current);
        foreach (var (name, value) in current) RandoGenerator.SetPreference(preferences, name, value);
        Ui.Style(this, "Randomizer cosmetics", 760, 520);
        var grid = new OptionGrid(preferences, null);
        var intro = Ui.Words(RandoOptionInfo.PreferencesIntro + " Leave them at the defaults to get the website's exact file.", 14, Ui.Muted);
        intro.Margin = new Thickness(0, 16, 0, 12);
        grid.Wide(intro);
        foreach (var option in RandoOptionInfo.Preferences) if (!Skip.Contains(option.Property)) grid.Add(option);
        grid.Reload();
        var buttons = Ui.Row(Ui.Button("OK", "cosmetics.ok", () => { Values = ChangedValues(); Close(true); }, true), Ui.Button("Cancel", "cosmetics.cancel", () => Close(false)),
            Ui.Button("Website defaults", "cosmetics.reset", () => { Values = new(); Close(true); }));
        buttons.Margin = new Thickness(20, 12);
        DockPanel.SetDock(buttons, Dock.Bottom);
        Content = new DockPanel { Children = { buttons, new ScrollViewer { Content = grid, Padding = new Thickness(20, 0, 28, 20) } } };
    }

    /// <summary>Only what differs from the website's defaults is kept.</summary>
    private Dictionary<string, string> ChangedValues()
    {
        var defaults = new FFMQLib.Preferences();
        var result = new Dictionary<string, string>();
        foreach (var option in RandoOptionInfo.Preferences)
        {
            if (Skip.Contains(option.Property) || typeof(FFMQLib.Preferences).GetProperty(option.Property) is not { } property) continue;
            var value = property.GetValue(preferences)?.ToString() ?? "";
            if (value != (property.GetValue(defaults)?.ToString() ?? "")) result[option.Property] = value;
        }
        return result;
    }
}
