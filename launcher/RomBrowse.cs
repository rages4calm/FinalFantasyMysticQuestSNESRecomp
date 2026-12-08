using System.Windows.Forms;

/// <summary>
/// A Browse… button under the ROM box on the Game page. The shared Companion form only has plain text boxes, so this
/// finds the ROM box by its name ("option:rom.path") whenever the page is built and adds the button below it. Picking a
/// file fills the box and applies it, so the player never has to type or paste a path.
/// </summary>
public static class RomBrowse
{
    private const string BoxName = "option:" + GameAdapter.RomId, ButtonName = "rom.browse";

    public static void Attach(Form form) => Watch(form, form);

    private static void Watch(Control control, Form form)
    {
        control.ControlAdded += (_, e) => Found(e.Control, form);
        foreach (Control child in control.Controls) Found(child, form);
    }

    private static void Found(Control? control, Form form)
    {
        if (control is null) return;
        Watch(control, form);
        if (control is TextBox box && box.Name == BoxName && box.Parent is TableLayoutPanel row)
            // The form sets the box's row span right after adding it; add the button once that is done.
        {
            if (form.IsHandleCreated) form.BeginInvoke(() => AddButton(box, row, form));
            else form.HandleCreated += (_, _) => form.BeginInvoke(() => AddButton(box, row, form));
        }
    }

    private static void AddButton(TextBox box, TableLayoutPanel row, Form form)
    {
        if (box.IsDisposed || row.Controls.ContainsKey(ButtonName)) return;
        var button = new Button
        {
            Name = ButtonName,
            Text = "Browse…",
            AutoSize = true,
            FlatStyle = FlatStyle.Flat,
            BackColor = box.BackColor,
            ForeColor = box.ForeColor,
            Margin = new Padding(18, 6, 0, 0),
            Anchor = AnchorStyles.Top | AnchorStyles.Left,
            Cursor = Cursors.Hand,
        };
        button.FlatAppearance.BorderColor = box.ForeColor;
        button.Click += (_, _) => Browse(box, form);
        row.SetRowSpan(box, 1);
        row.Controls.Add(button, 1, 1);
    }

    private static void Browse(TextBox box, Form form)
    {
        string? start = null;
        try { start = Path.IsPathFullyQualified(box.Text) ? Path.GetDirectoryName(box.Text) : null; } catch (ArgumentException) { }
        using var dialog = new OpenFileDialog
        {
            Title = "Choose your Final Fantasy - Mystic Quest (USA) (Rev 1) ROM",
            Filter = "SNES ROMs (*.sfc;*.smc)|*.sfc;*.smc|All files (*.*)|*.*",
            CheckFileExists = true,
            InitialDirectory = start is not null && Directory.Exists(start) ? start : "",
        };
        if (dialog.ShowDialog(form) != DialogResult.OK) return;
        box.Text = dialog.FileName;
        // Apply straight away so Run setup and Play are usable without another click.
        if (FindApply(form) is { Enabled: true } apply) apply.PerformClick();
    }

    private static Button? FindApply(Control root)
    {
        foreach (Control child in root.Controls)
        {
            if (child is Button { Text: "Apply settings" } button) return button;
            if (FindApply(child) is { } found) return found;
        }
        return null;
    }
}

/// <summary>
/// A Run setup button beside Play while the game still has to be built (a fresh unzip, or after an update). Players
/// expect the launcher to build the game for them; the Game setup page is at the bottom of the list and easy to miss.
/// The button opens Game setup and starts it.
/// </summary>
public static class SetupButton
{
    private const string ButtonName = "setup.beside-play";
    private static readonly System.Reflection.FieldInfo? PlayField =
        typeof(Companion.Launcher.Windows.LauncherForm).GetField("playButton", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic);

    public static void Attach(Companion.Launcher.Windows.LauncherForm form, Func<bool> needsSetup) => Watch(form, form, needsSetup);

    private static void Watch(Control control, Companion.Launcher.Windows.LauncherForm form, Func<bool> needsSetup)
    {
        control.ControlAdded += (_, e) => Found(e.Control, form, needsSetup);
        foreach (Control child in control.Controls) Found(child, form, needsSetup);
    }

    private static void Found(Control? control, Companion.Launcher.Windows.LauncherForm form, Func<bool> needsSetup)
    {
        if (control is null) return;
        Watch(control, form, needsSetup);
        if (control is not Button { Text: "Play" } play || play.Parent is not FlowLayoutPanel actions) return;
        void Add()
        {
            if (play.IsDisposed || PlayField?.GetValue(form) != play || actions.Controls.ContainsKey(ButtonName)) return;
            bool show;
            try { show = needsSetup(); } catch (Exception) { show = false; }
            if (!show) return;
            var button = new Button
            {
                Name = ButtonName,
                Text = "Run setup",
                Size = play.Size,
                FlatStyle = play.FlatStyle,
                BackColor = play.BackColor,
                ForeColor = play.ForeColor,
                Font = play.Font,
                Margin = play.Margin,
                Cursor = Cursors.Hand,
            };
            button.FlatAppearance.BorderColor = play.FlatAppearance.BorderColor;
            button.Click += (_, _) =>
            {
                form.Navigate("setup");
                if (Find(form, "Run setup") is { Enabled: true } run) run.PerformClick();
            };
            actions.Controls.Add(button);
            actions.Controls.SetChildIndex(button, 0);   // first, so it is the obvious next step
        }
        if (form.IsHandleCreated) form.BeginInvoke(Add);
        else form.HandleCreated += (_, _) => form.BeginInvoke(Add);
    }

    private static Button? Find(Control root, string text)
    {
        foreach (Control child in root.Controls)
        {
            if (child is Button button && button.Text == text) return button;
            if (Find(child, text) is { } found) return found;
        }
        return null;
    }
}
