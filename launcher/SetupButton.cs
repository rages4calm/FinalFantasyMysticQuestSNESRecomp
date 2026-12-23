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
