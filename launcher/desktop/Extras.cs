using System.Diagnostics;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Interactivity;
using Avalonia.Platform.Storage;
using Avalonia.Threading;
using Avalonia.VisualTree;
using Companion.Launcher.Avalonia;

/// <summary>What this game adds to the kit's Avalonia window: the same things Program.cs adds to the Windows one.</summary>
internal static class Extras
{
    private static RandomizerWindow? randomizer;
    private static bool restarting;

    /// <summary>Before the window exists: the pickers and windows the shared tools ask for.</summary>
    public static void Connect(GameAdapter adapter)
    {
        HostSystem.PickMusic = async owner =>
        {
            var top = Top(owner) ?? throw new InvalidOperationException("The launcher window is not open.");
            var files = await top.StorageProvider.OpenFilePickerAsync(new FilePickerOpenOptions
            {
                Title = "Choose your FFMQ music pack (the .zip, .rar or .7z, or all of its .pcm files)", AllowMultiple = true,
                FileTypeFilter = new[] { new FilePickerFileType("Music packs") { Patterns = new[] { "*.zip", "*.rar", "*.7z", "*.pcm", "*.ZIP", "*.RAR", "*.7Z", "*.PCM" } }, FilePickerFileTypes.All },
            });
            return files.Select(file => file.TryGetLocalPath()).OfType<string>().ToList();
        };
        HostSystem.OpenRandomizer = (owner, current) =>
        {
            if (randomizer is not null) { randomizer.Activate(); return; }
            randomizer = new RandomizerWindow(current);
            randomizer.Closed += (_, _) => randomizer = null;
            if (Top(owner) is Window window) randomizer.Show(window); else randomizer.Show();
        };
        HostSystem.OpenUpdate = async owner =>
        {
            var install = UpdateService.InstallDirectory;
            if (UpdateService.ManagedByRecompLauncher) throw new InvalidOperationException(UpdateService.ManagedMessage);
            if (!UpdateService.IsInstalledRelease(install)) throw new InvalidOperationException("This launcher is not running from an installed release folder, so it cannot update itself.");
            if (Top(owner) is not Window window) return;
            var dialog = new UpdateWindow(install);
            await dialog.ShowDialog(window);
            if (dialog.Installed is { } launcher) Restart(launcher);
        };
    }

    public static void Attach(Window window, CompanionView view, GameAdapter adapter)
    {
        // The Play page is built again on every visit, so the two extra buttons are added whenever Play is there without them.
        window.LayoutUpdated += (_, _) => AddButtons(view, adapter);
        AddButtons(view, adapter);
        // Game setup just built the game: open again on build/ so its settings, mods and saves are the ones shown.
        adapter.SetupFinished += () => Dispatcher.UIThread.Post(() => Restart(Environment.ProcessPath));
        if (UpdateService.HasPendingFinish(UpdateService.InstallDirectory)) _ = Task.Run(() => UpdateService.FinishPending(UpdateService.InstallDirectory));
        if (UpdateService.IsInstalledRelease(UpdateService.InstallDirectory) && !UpdateService.ManagedByRecompLauncher && UpdateService.ReadCheckOnStart(UpdateService.InstallDirectory)) _ = NoticeAsync(window);
    }

    /// <summary>A quiet look for a newer release: it only changes the window's title. Offline just means no notice.</summary>
    private static async Task NoticeAsync(Window window)
    {
        try
        {
            var found = await UpdateService.CheckAsync(UpdateService.InstallDirectory);
            if (found.IsNewer) window.Title += "  ·  update available: " + found.Latest!.Version + " (Tools page)";
        }
        catch (Exception) { }
    }

    internal static void AddButtons(CompanionView view, GameAdapter adapter)
    {
        if (view.CurrentPage != "play") return;
        if (view.GetVisualDescendants().OfType<Button>().FirstOrDefault(button => button.Name == "play") is not { Parent: Panel actions } play) return;
        if (actions.Children.Any(child => child.Name == "randomizer.beside-play")) return;
        Button Like(string text, string name, Action click)
        {
            var button = new Button { Name = name, Content = text, Padding = play.Padding, Margin = play.Margin, MinHeight = play.MinHeight, FontSize = play.FontSize, FontFamily = play.FontFamily, FontWeight = play.FontWeight,
                HorizontalContentAlignment = play.HorizontalContentAlignment, VerticalContentAlignment = Avalonia.Layout.VerticalAlignment.Center };
            button.Click += (_, _) => click();
            return button;
        }
        var (folder, rom) = adapter.CurrentGame();
        if (SetupPack.Find(folder) is { } pack && SetupPack.NeedsRebuild(pack) && RomCheck.Check(rom).Kind == RomCheck.Kind.Rev1)
        {
            // The obvious next step: opens Game setup and starts it.
            var setup = Like("Run setup", "setup.beside-play", () =>
            {
                view.Navigate("setup");
                Dispatcher.UIThread.Post(() => view.GetVisualDescendants().OfType<Button>().FirstOrDefault(button => button.Name == "setup-start" && button.IsEnabled)?.RaiseEvent(new RoutedEventArgs(Button.ClickEvent)), DispatcherPriority.Background);
            });
            setup.Background = play.Background; setup.Foreground = play.Foreground;
            actions.Children.Insert(0, setup);
        }
        actions.Children.Add(Like("Randomizer", "randomizer.beside-play", () => HostSystem.OpenRandomizer?.Invoke(view, adapter.CurrentGame)));
    }

    private static TopLevel? Top(object? owner) => owner as TopLevel ?? (owner is Visual visual ? TopLevel.GetTopLevel(visual) : null)
        ?? (Application.Current?.ApplicationLifetime as IClassicDesktopStyleApplicationLifetime)?.MainWindow;

    private static void Restart(string? launcher)
    {
        if (restarting || launcher is null) return;
        restarting = true;
        var start = new ProcessStartInfo(launcher) { UseShellExecute = false, WorkingDirectory = Path.GetDirectoryName(launcher)! };
        foreach (var argument in Environment.GetCommandLineArgs().Skip(1)) start.ArgumentList.Add(argument);
        Process.Start(start)?.Dispose();
        if (Application.Current?.ApplicationLifetime is IClassicDesktopStyleApplicationLifetime desktop) desktop.Shutdown();
    }
}
