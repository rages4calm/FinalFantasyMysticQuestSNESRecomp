using System.Drawing;
using Companion.Launcher.Core;
using Companion.Launcher.Windows;

internal static class Program
{
    /// <summary>
    /// final-fantasy-mystic-quest.Companion.exe [--game FOLDER] [--check]
    /// FOLDER is the one holding FinalFantasyMysticQuestSNESRecomp.exe (also FFMQ_GAME_DIR). Without it the launcher
    /// uses the saved folder, or the folder it sits in. --check opens no window: it prints what the launcher found
    /// (game, ROM, settings, mods) and exits 0 when Play would work.
    /// </summary>
    [STAThread]
    private static int Main(string[] args)
    {
        var check = args.Contains("--check");
        try
        {
            var game = Array.IndexOf(args, "--game") is var at && at >= 0 && at + 1 < args.Length ? args[at + 1]
                : Environment.GetEnvironmentVariable("FFMQ_GAME_DIR");
            var adapter = new GameAdapter(gameFolder: string.IsNullOrWhiteSpace(game) ? null : game);
            if (check) return Report(adapter);
            // RecompLauncher builds and starts the game through that top-level program, so it stays in its installs.
            if (!UpdateService.ManagedByRecompLauncher) SetupPack.RemoveOldSetupExe(SetupPack.Find(adapter.StartupFolder));
            Application.SetHighDpiMode(HighDpiMode.PerMonitorV2);
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            var controller = new LauncherController(adapter);
            using var form = new LauncherForm(controller);
            try { form.Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch (Exception) { }
            // Update button and start-up check. Only a release folder (SOURCE_REVISIONS) can update itself.
            UpdateFeature.Attach(form, controller);
            // Browse… under the ROM box on the Game page.
            RomBrowse.Attach(form);
            // Run setup beside Play while the game still has to be built.
            SetupButton.Attach(form, () =>
            {
                var folder = controller.Snapshot.Values.TryGetValue(GameAdapter.FolderId, out var f) ? f.GetString() : null;
                return SetupPack.Find(folder) is { } pack && SetupPack.NeedsRebuild(pack);
            });
            // The Randomizer window, beside Play.
            RandomizerButton.Attach(form, () => CurrentGame(controller));
            // A release pack's first Play builds the game into build\, where its settings and saves then live. When
            // the player comes back to the launcher after that, it starts again on build\ (nothing unapplied is lost:
            // with changes pending it waits).
            var restarted = false;
            // Game setup just built the game: reopen on build\ so its settings, mods and saves are the ones shown.
            adapter.SetupFinished += () => form.BeginInvoke(() =>
            {
                if (restarted) return;
                restarted = true;
                Application.Restart();
            });
            form.Activated += (_, _) =>
            {
                // Never restart twice in a row: a launcher that restarted onto build\ and still sees the pack stays put.
                if (restarted || controller.HasChanges || Environment.GetEnvironmentVariable("FFMQ_COMPANION_RESTARTED") == "1") return;
                var folder = controller.Snapshot.Values.TryGetValue(GameAdapter.FolderId, out var v) ? v.GetString() ?? "" : "";
                if (SetupPack.IsPack(folder) && SetupPack.GameFolder(folder) != folder && !GameProcess.IsRunning(SetupPack.GameFolder(folder)))
                {
                    restarted = true;
                    Environment.SetEnvironmentVariable("FFMQ_COMPANION_RESTARTED", "1");
                    Application.Restart();
                }
            };
            Application.Run(form);
            return 0;
        }
        catch (Exception error)
        {
            Console.Error.WriteLine(error.Message);
            if (!check) MessageBox.Show(error.Message, "The launcher could not start", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }

    /// <summary>The game folder and ROM the launcher has now (what the Randomizer builds seeds from).</summary>
    internal static (string Folder, string Rom) CurrentGame(LauncherController controller)
    {
        var values = controller.Snapshot.Values;
        string Get(string id) => values.TryGetValue(id, out var v) ? v.GetString() ?? "" : "";
        return (Get(GameAdapter.FolderId), Get(GameAdapter.RomId));
    }

    /// <summary>The --check report. Reads only; writes nothing.</summary>
    private static int Report(GameAdapter adapter)
    {
        var settings = adapter.ReadSettings(GameAdapter.Original);
        var folder = settings.Values[GameAdapter.FolderId].GetString() ?? "";
        var rom = settings.Values[GameAdapter.RomId].GetString() ?? "";
        Console.WriteLine("Launcher data: " + adapter.DataRoot);
        Console.WriteLine("Game folder:   " + (folder.Length == 0 ? "(not found)" : folder) + (GameAdapter.HoldsGame(folder) ? "" : "  -- no " + GameProcess.ExeName + " there"));
        Console.WriteLine("ROM:           " + (rom.Length == 0 ? "(none)" : rom));
        Console.WriteLine("               " + RomCheck.Check(rom).Message);
        Console.WriteLine("Game files:    " + (adapter.ReadProblem ?? "config.ini, widescreen.txt and state.toml read"));
        foreach (var option in NativeConfig.Options)
            Console.WriteLine($"  {option.Section,-17} {option.Label,-26} {settings.Values[option.Id].GetRawText()}");
        Console.WriteLine("Mod packages:  " + adapter.Catalog.Packages.Count + (adapter.Catalog.Warnings.Count > 0 ? " (not shown: " + string.Join("; ", adapter.Catalog.Warnings) + ")" : ""));
        foreach (var field in adapter.Catalog.Fields)
            Console.WriteLine($"  {field.Option.Section,-7} {field.Package.Id + "/" + field.Feature.Id + (field.Setting is null ? "" : "/" + field.Setting.Id),-46} {settings.Values[field.Option.Id].GetRawText()}");
        var ready = adapter.CheckReady(GameAdapter.Original, settings.Values);
        Console.WriteLine("Play:          " + (ready.Ready ? "ready. " : "not ready. ") + ready.Summary);
        return ready.Ready ? 0 : 2;
    }
}
