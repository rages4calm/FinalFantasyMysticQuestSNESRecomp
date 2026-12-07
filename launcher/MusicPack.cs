using System.Diagnostics;
using Companion.Launcher.Core;

/// <summary>
/// The Tools page: the game's own music-pack importer (import_music.ps1 beside the game, the script behind
/// "Import Music Pack.cmd"), and its guide, music\README.txt. The script does the work and switches the
/// Replacement music mod; the launcher only picks the files and runs it without a console window.
/// </summary>
public static class MusicPack
{
    public const string Script = "import_music.ps1", Guide = "README.txt";

    public static IReadOnlyList<LauncherTool> Tools(GameAdapter adapter) => new[]
    {
        new LauncherTool("music.import", "Import a music pack",
            "Choose an FFMQ MSU-1 pack: its .zip, .rar or .7z, or its .pcm files. Every track is checked and copied into the game's music folder, and Replacement music is switched on. Songs the pack does not cover keep the original music.",
            context => ImportAsync(adapter, context)),
        new LauncherTool("music.remove", "Put the original music back",
            "Deletes the imported tracks from the game's music folder and switches Replacement music off.",
            context => RunAsync(adapter, context, new[] { "-Remove" })),
        new LauncherTool("music.guide", "Read the music guide",
            "Opens music\\README.txt from the game folder: where to find packs and how they work.",
            context => OpenGuideAsync(adapter, context), RequiresCleanDraft: false),
    };

    private static Task ImportAsync(GameAdapter adapter, LauncherToolContext context)
    {
        string[] files;
        using (var dialog = new OpenFileDialog
        {
            Title = "Choose a music pack",
            Filter = "Music packs (*.zip;*.rar;*.7z;*.pcm)|*.zip;*.rar;*.7z;*.pcm|All files (*.*)|*.*",
            Multiselect = true,
            CheckFileExists = true,
        })
        {
            if (dialog.ShowDialog(context.Owner as IWin32Window) != DialogResult.OK) throw new OperationCanceledException();
            files = dialog.FileNames;
        }
        return RunAsync(adapter, context, files);
    }

    /// <summary>The PowerShell command line that runs the game's script on these arguments.</summary>
    public static LaunchPlan Plan(string folder, IEnumerable<string> arguments) =>
        new(Path.Combine(Environment.SystemDirectory, "WindowsPowerShell", "v1.0", "powershell.exe"), folder,
            new[] { "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", Path.Combine(folder, Script) }.Concat(arguments).ToArray());

    private static async Task RunAsync(GameAdapter adapter, LauncherToolContext context, IReadOnlyList<string> arguments)
    {
        var folder = Folder(context);
        if (!File.Exists(Path.Combine(folder, Script))) throw new InvalidOperationException($"{Script} is not in the game folder. It ships with the game; reinstall it to import music.");
        if (GameProcess.IsRunning(folder)) throw new InvalidOperationException("Close the game before changing its music.");
        context.Progress?.Report(new(arguments.Contains("-Remove") ? "Putting the original music back…" : "Checking and copying the tracks…"));
        var result = await SetupProcessRunner.RunAsync(Plan(folder, arguments), context.CancellationToken).ConfigureAwait(false);
        var output = (result.StandardOutput + "\n" + result.StandardError).Split('\n').Select(line => line.Trim()).Where(line => line.Length > 0).ToList();
        if (result.ExitCode != 0)
            throw new InvalidOperationException(output.Count > 0 ? string.Join(" ", output.TakeLast(3)) : $"The music importer stopped (exit code {result.ExitCode}).");
        if (output.Count > 0) context.Progress?.Report(new(output[^1]));
    }

    private static Task OpenGuideAsync(GameAdapter adapter, LauncherToolContext context)
    {
        var guide = Path.Combine(Folder(context), "music", Guide);
        if (!File.Exists(guide)) throw new InvalidOperationException("music\\README.txt is not in the game folder.");
        Process.Start(new ProcessStartInfo { FileName = guide, UseShellExecute = true })?.Dispose();
        return Task.CompletedTask;
    }

    private static string Folder(LauncherToolContext context)
    {
        var folder = context.Values.TryGetValue(GameAdapter.FolderId, out var value) ? value.GetString() ?? "" : "";
        if (!GameAdapter.HoldsGame(folder)) throw new InvalidOperationException($"Set the Game folder on the Game page to the folder holding {GameProcess.ExeName}, then Apply.");
        return folder;
    }
}
