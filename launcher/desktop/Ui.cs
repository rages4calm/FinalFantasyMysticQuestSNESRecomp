using Avalonia;
using Avalonia.Controls;
using Avalonia.Layout;
using Avalonia.Media;

/// <summary>The look the extra windows share with the kit's: the game's own theme colours.</summary>
internal static class Ui
{
    public static readonly IBrush Background = Of("#0D1530"), Surface = Of("#1A2650"), Accent = Of("#F2C75C"), Text = Of("#F4F1E8"), Muted = Of("#AAB3CC"), Bad = Of("#FFA6A2"), Good = Of("#9EDBB3");
    private static IBrush Of(string hex) => new SolidColorBrush(Color.Parse(hex));

    public static TextBlock Words(string text, double size = 14, IBrush? color = null, bool bold = false) => new()
    {
        Text = text, FontSize = size, Foreground = color ?? Text, TextWrapping = TextWrapping.Wrap, FontWeight = bold ? FontWeight.Bold : FontWeight.Normal, VerticalAlignment = VerticalAlignment.Center,
    };

    public static Button Button(string text, string name, Action click, bool primary = false)
    {
        var button = new Button { Name = name, Content = text, Padding = new Thickness(14, 8), Margin = new Thickness(0, 0, 8, 6), MinHeight = 38, HorizontalContentAlignment = HorizontalAlignment.Center, VerticalContentAlignment = VerticalAlignment.Center };
        if (primary) { button.Background = Accent; button.Foreground = Background; button.FontWeight = FontWeight.Bold; }
        button.Click += (_, _) => click();
        return button;
    }

    public static WrapPanel Row(params Control[] controls)
    {
        var row = new WrapPanel { Orientation = Orientation.Horizontal };
        row.Children.AddRange(controls);
        return row;
    }

    public static void Style(Window window, string title, double width, double height)
    {
        window.Title = title; window.Width = width; window.Height = height; window.MinWidth = 360; window.MinHeight = 320;
        window.Background = Background; window.Foreground = Text; window.WindowStartupLocation = WindowStartupLocation.CenterOwner;
    }

    /// <summary>A question with two answers; closing the window is a no.</summary>
    public static async Task<bool> AskAsync(Window owner, string title, string question, string yes, string no = "Cancel")
    {
        var window = new Window { SizeToContent = SizeToContent.Height, CanResize = false };
        Style(window, title, 520, 220);
        window.MinHeight = 0; window.Height = double.NaN;
        var answer = false;
        var stop = Button(no, "ask.no", window.Close, primary: true);
        window.Content = new StackPanel { Margin = new Thickness(22), Spacing = 18, Children = { Words(question), Row(Button(yes, "ask.yes", () => { answer = true; window.Close(); }), stop) } };
        window.Opened += (_, _) => stop.Focus();
        await window.ShowDialog(owner);
        return answer;
    }
}
