using Companion.Launcher.Core;

/// <summary>The music tools: import a pack (<see cref="MusicImport"/>), put the original music back, and the guide music\README.txt.</summary>
public static class MusicPack
{
    public const string Guide = "README.txt";

    public static IReadOnlyList<LauncherTool> Tools() => new[]
    {
        new LauncherTool("music.import", "Import a music pack",
            "Choose an FFMQ MSU-1 pack: its .zip, .rar or .7z, or its .pcm files. Every track is checked and copied into the game's music folder, and Replacement music is switched on. Songs the pack does not cover keep the original music.",
            ImportAsync),
        new LauncherTool("music.remove", "Put the original music back",
            "Deletes the imported tracks from the game's music folder and switches Replacement music off.",
            context => ChangeAsync(context, "Putting the original music back…", (game, _) => MusicImport.Remove(game))),
        new LauncherTool("music.guide", "Read the music guide",
            "Opens music" + Path.DirectorySeparatorChar + "README.txt from the game folder: where to find packs and how they work.",
            context =>
            {
                var guide = Path.Combine(Folder(context), "music", Guide);
                if (!File.Exists(guide)) throw new InvalidOperationException(guide + " is missing.");
                HostSystem.Open(guide);
                return Task.CompletedTask;
            }, RequiresCleanDraft: false),
    };

    private static async Task<LauncherToolResult> ImportAsync(LauncherToolContext context)
    {
        var pick = HostSystem.PickMusic ?? throw new InvalidOperationException("This window cannot choose files.");
        var files = await pick(context.Owner).ConfigureAwait(true);
        if (files is not { Count: > 0 }) throw new OperationCanceledException();
        return await ChangeAsync(context, "Checking and copying the tracks…",
            (game, report) => MusicImport.Import(game, files, report, context.CancellationToken)).ConfigureAwait(true);
    }

    private static async Task<LauncherToolResult> ChangeAsync(LauncherToolContext context, string start, Func<string, Action<string>, string> work)
    {
        var folder = Folder(context);
        if (GameProcess.IsRunning(folder)) throw new InvalidOperationException("Close the game before changing its music.");
        context.Progress?.Report(new(start));
        return LauncherToolResult.Success(await Task.Run(() => work(folder, text => context.Progress?.Report(new(text)))).ConfigureAwait(true));
    }

    private static string Folder(LauncherToolContext context)
    {
        var folder = context.Values.TryGetValue(GameAdapter.FolderId, out var value) ? value.GetString() ?? "" : "";
        if (!GameAdapter.HoldsGame(folder)) throw new InvalidOperationException("Choose the game folder on the Game page first.");
        // Before the first build there is no game to give music to.
        if (SetupPack.Find(folder) is { } pack && SetupPack.GameFolder(pack) == pack) throw new InvalidOperationException("The game is not built yet. Run Game setup first, then import the music.");
        return SetupPack.GameFolder(folder);
    }
}
