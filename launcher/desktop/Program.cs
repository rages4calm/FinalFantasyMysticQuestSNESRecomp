using Avalonia;
using Avalonia.Controls.ApplicationLifetimes;
using Avalonia.Threading;
using Companion.Launcher.Avalonia;
using Companion.Launcher.Core;

/// <summary>
/// The Companion on Linux: the same adapter as Windows, on the kit's Avalonia window.
///   [--game FOLDER] [--rom FILE] [--check] [--play] [--recomplauncher-prepare --rom=FILE]
/// --check opens no window: it prints what the launcher found and exits 0 when Play would work.
/// </summary>
internal static class Program
{
    [STAThread]
    private static int Main(string[] args)
    {
        try
        {
            string? game = Environment.GetEnvironmentVariable("FFMQ_GAME_DIR");
            var rest = new List<string>();
            for (var i = 0; i < args.Length; i++)
                if (args[i] == "--game" && i + 1 < args.Length) game = args[++i];
                else rest.Add(args[i]);
            args = rest.ToArray();
            GameAdapter.OfferRom(args);
            var adapter = new GameAdapter(gameFolder: string.IsNullOrWhiteSpace(game) ? null : game);
            if (args.Contains("--check")) return adapter.Report();
            if (RecompLauncherPrepare.IsRequested(args)) return RecompLauncherPrepare.Run(adapter, args);
            if (DirectPlay.IsRequested(args) && DirectPlay.Run(new LauncherController(adapter), Console.Error) is { } exitCode) return exitCode;
            if (!UpdateService.ManagedByRecompLauncher) SetupPack.RemoveOldPrograms(SetupPack.Find(adapter.StartupFolder));
            Extras.Connect(adapter);
            CompanionApp.AdapterFactory = () => adapter;
            AppBuilder.Configure<CompanionApp>().UsePlatformDetect().WithInterFont()
                // The window exists once the application has finished starting: right after this runs.
                .AfterSetup(_ => Dispatcher.UIThread.Post(() =>
                {
                    if (Application.Current?.ApplicationLifetime is IClassicDesktopStyleApplicationLifetime { MainWindow: { Content: CompanionView view } window }) Extras.Attach(window, view, adapter);
                }))
                .StartWithClassicDesktopLifetime(args);
            return 0;
        }
        catch (Exception error)
        {
            Console.Error.WriteLine(error.Message);
            return 1;
        }
    }
}
