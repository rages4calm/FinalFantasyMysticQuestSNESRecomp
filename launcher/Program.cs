using System.Drawing;
using Companion.Launcher.Core;
using Companion.Launcher.Windows;

internal static class Program
{
    /// <summary>
    /// final-fantasy-mystic-quest.Companion.exe [--game FOLDER] [--rom FILE] [--check]
    /// FOLDER is the one holding FinalFantasyMysticQuestSNESRecomp.exe (also FFMQ_GAME_DIR). Without it the launcher
    /// uses the saved folder, or the folder it sits in. FILE is the ROM to use until one is chosen here (RecompLauncher
    /// passes the player's). --check opens no window: it prints what the launcher found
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
            GameAdapter.OfferRom(args);
            var adapter = new GameAdapter(gameFolder: string.IsNullOrWhiteSpace(game) ? null : game);
            if (check) return adapter.Report();
            // RecompLauncher's windowless setup step: build the game from the ROM, printing progress.
            if (RecompLauncherPrepare.IsRequested(args)) return RecompLauncherPrepare.Run(adapter, args);
            HostSystem.PickMusic = owner =>
            {
                using var dialog = new OpenFileDialog
                {
                    Title = "Choose your FFMQ music pack (the .zip, .rar or .7z, or all of its .pcm files)", Multiselect = true, CheckFileExists = true,
                    Filter = "Music packs|*.zip;*.rar;*.7z;*.pcm|All files|*.*",
                };
                return Task.FromResult<IReadOnlyList<string>?>(dialog.ShowDialog(owner as Form) == DialogResult.OK ? dialog.FileNames : null);
            };
            HostSystem.OpenRandomizer = (owner, current) => RandomizerButton.Open(owner as Form, current);
            // RecompLauncher builds the game through that top-level program, so it stays in its installs.
            if (!UpdateService.ManagedByRecompLauncher) SetupPack.RemoveOldPrograms(SetupPack.Find(adapter.StartupFolder));
            Application.SetHighDpiMode(HighDpiMode.PerMonitorV2);
            Application.EnableVisualStyles();
            Application.SetCompatibleTextRenderingDefault(false);
            var controller = new LauncherController(adapter);
            // --play (a Steam shortcut, RecompLauncher's Big Picture mode): straight into the game when it is ready.
            if (DirectPlay.IsRequested(args) && DirectPlay.Run(controller, Console.Error) is { } exitCode) return exitCode;
            using var form = new LauncherForm(controller);
            try { form.Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath); } catch (Exception) { }
            // Update button and start-up check. Only a release folder (SOURCE_REVISIONS) can update itself.
            UpdateFeature.Attach(form, controller);
            // Run setup beside Play while the game still has to be built.
            SetupButton.Attach(form, () =>
            {
                var folder = controller.Snapshot.Values.TryGetValue(GameAdapter.FolderId, out var f) ? f.GetString() : null;
                return SetupPack.Find(folder) is { } pack && SetupPack.NeedsRebuild(pack);
            });
            // The Randomizer window, beside Play.
            RandomizerButton.Attach(form, adapter.CurrentGame);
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
}
