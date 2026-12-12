using System.Drawing;

/// <summary>Shared sizing for the randomizer windows.</summary>
internal static class RandoLayout
{
    /// <summary>
    /// Keeps a window inside the screen it opens on. Sizes are scaled to the screen's DPI, so at 150% on a
    /// 1080p monitor the windows would otherwise be taller than the screen and their buttons out of reach.
    /// The content scrolls, so a smaller window loses nothing.
    /// </summary>
    public static void FitToScreen(Form form, Control? near)
    {
        var area = (near is not null ? Screen.FromControl(near) : Screen.PrimaryScreen ?? Screen.AllScreens[0]).WorkingArea;
        var frame = form.Size - form.ClientSize;
        var most = new Size(Math.Max(320, area.Width * 9 / 10 - frame.Width), Math.Max(240, area.Height * 9 / 10 - frame.Height));
        form.MinimumSize = new Size(Math.Min(form.MinimumSize.Width, most.Width + frame.Width), Math.Min(form.MinimumSize.Height, most.Height + frame.Height));
        form.ClientSize = new Size(Math.Min(form.ClientSize.Width, most.Width), Math.Min(form.ClientSize.Height, most.Height));
    }
}
