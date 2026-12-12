using Companion.Launcher.Core;

/// <summary>
/// A Randomizer button beside Play, and the same window on the Tools page. The shared Companion form has no page for
/// a randomizer, so this adds the button the way SetupButton adds Run setup.
/// </summary>
public static class RandomizerButton
{
    private const string ButtonName = "randomizer.beside-play";
    private static readonly System.Reflection.FieldInfo? PlayField =
        typeof(Companion.Launcher.Windows.LauncherForm).GetField("playButton", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic);

    public static void Attach(Companion.Launcher.Windows.LauncherForm form, Func<(string Folder, string Rom)> current) => Watch(form, form, current);

    /// <summary>Opens the Randomizer window (one at a time).</summary>
    public static void Open(Form? owner, Func<(string Folder, string Rom)> current)
    {
        foreach (Form open in Application.OpenForms)
            if (open is RandomizerForm existing) { existing.Activate(); return; }
        var window = new RandomizerForm(current, owner);
        window.Show(owner);
    }

    public static LauncherTool Tool(Func<(string Folder, string Rom)> current) =>
        new("randomizer.open", "Randomizer",
            "Make a seed of the official FFMQ Randomizer (ffmqrando.net, version " + RandoGenerator.Version + "), build the game for it and play it. Each seed keeps its own saves.",
            context => { Open(context.Owner as Form, current); return Task.CompletedTask; }, RequiresCleanDraft: false);

    private static void Watch(Control control, Companion.Launcher.Windows.LauncherForm form, Func<(string, string)> current)
    {
        control.ControlAdded += (_, e) => Found(e.Control, form, current);
        foreach (Control child in control.Controls) Found(child, form, current);
    }

    private static void Found(Control? control, Companion.Launcher.Windows.LauncherForm form, Func<(string, string)> current)
    {
        if (control is null) return;
        Watch(control, form, current);
        if (control is not Button { Text: "Play" } play || play.Parent is not FlowLayoutPanel actions) return;
        void Add()
        {
            if (play.IsDisposed || PlayField?.GetValue(form) != play || actions.Controls.ContainsKey(ButtonName)) return;
            var button = new Button
            {
                Name = ButtonName,
                Text = "Randomizer",
                Size = play.Size,
                FlatStyle = play.FlatStyle,
                BackColor = play.BackColor,
                ForeColor = play.ForeColor,
                Font = play.Font,
                Margin = play.Margin,
                Cursor = Cursors.Hand,
            };
            button.FlatAppearance.BorderColor = play.FlatAppearance.BorderColor;
            button.Click += (_, _) => Open(form, current);
            actions.Controls.Add(button);
        }
        if (form.IsHandleCreated) form.BeginInvoke(Add);
        else form.HandleCreated += (_, _) => form.BeginInvoke(Add);
    }
}
