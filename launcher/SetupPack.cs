using Companion.Launcher.Core;

/// <summary>
/// A release is a setup pack: the game's source and SOURCE_REVISIONS, which only releases ship. The launcher builds the
/// playable game into build\ from the player's ROM (Game setup, <see cref="SetupBuild"/>), and that game keeps its
/// config.ini, saves and mods beside itself there. Each successful build copies SOURCE_REVISIONS into build\
/// (CMakeLists.txt), so a copy that does not match the pack's means the source changed (an update) and the game has to
/// be built again before it is played. A developer's own game folder has no SOURCE_REVISIONS and none of this applies.
/// </summary>
public static class SetupPack
{
    public const string Marker = "SOURCE_REVISIONS", BuildFolder = "build";
    /// <summary>Releases 0.3.8 to 0.5.4 kept a separate setup program here.</summary>
    public const string OldSetupFolder = "setup";

    private static bool IsAscii(string text) => text.All(c => c < 128);

    /// <summary>What about the folder itself can break a build, said up front so the player can move it.</summary>
    public static string FolderHint(string pack)
    {
        // Object files sit about 150 characters below build\; past Windows' 260-character limit some tools fail.
        if (HostSystem.Windows && Path.GetFullPath(pack).Length > 100)
            return Environment.NewLine + "This folder's path is long (" + Path.GetFullPath(pack).Length + " characters). Move the whole folder somewhere short, such as " + HostSystem.ShortFolder + ", and run Game setup again; your saves move with it.";
        if (HostSystem.Windows && !IsAscii(pack))
            return Environment.NewLine + "This folder's path has non-English characters. If the build keeps failing, move the whole folder somewhere such as " + HostSystem.ShortFolder + " and run Game setup again; your saves move with it.";
        return "";
    }

    /// <summary>
    /// Clears what players take for a second launcher: the program at the top of the pack (a small forwarder that only
    /// older launchers' updaters need; in releases up to 0.3.7, the setup program) and the setup program 0.3.8 to 0.5.4
    /// kept in setup\. Returns whether anything went (a file in use is tried again on the next start).
    /// </summary>
    public static bool RemoveOldPrograms(string? pack)
    {
        if (!IsPack(pack)) return false;
        var removed = false;
        foreach (var program in new[] { Path.Combine(pack!, GameProcess.ExeName), Path.Combine(pack!, OldSetupFolder, GameProcess.ExeName) })
        {
            if (!File.Exists(program)) continue;
            try { File.Delete(program); removed = true; }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException) { continue; }
            if (Path.GetFileName(Path.GetDirectoryName(program)) != OldSetupFolder) continue;
            // That program's own fonts and pictures. Anything a player put in the folder stays, and the folder with it.
            try
            {
                var folder = Path.GetDirectoryName(program)!;
                if (Directory.Exists(Path.Combine(folder, "assets"))) Directory.Delete(Path.Combine(folder, "assets"), true);
                if (!Directory.EnumerateFileSystemEntries(folder).Any()) Directory.Delete(folder);
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        }
        // Launchers up to 0.5.4 were this .dll plus an .exe, and refuse an update package without it, so releases still
        // carry an empty one. A one-file launcher has no use for it.
        var stub = Path.Combine(pack!, "final-fantasy-mystic-quest.Companion.dll");
        try { if (HostSystem.OneFile && File.Exists(stub)) { File.Delete(stub); removed = true; } }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        return removed;
    }

    public static bool IsPack(string? folder) =>
        folder is { Length: > 0 } && File.Exists(Path.Combine(folder, Marker)) && File.Exists(Path.Combine(folder, SetupBuild.SourceCli));

    /// <summary>The folder the game's settings and saves live in: a pack's build\ once it has been built.</summary>
    public static string GameFolder(string folder) =>
        IsPack(folder) && File.Exists(Path.Combine(folder, BuildFolder, GameProcess.ExeName)) ? Path.Combine(folder, BuildFolder) : folder;

    /// <summary>The pack a build\ folder belongs to, or null.</summary>
    public static string? PackOf(string? folder)
    {
        if (folder is not { Length: > 0 }) return null;
        var full = Path.GetFullPath(folder).TrimEnd(Path.DirectorySeparatorChar);
        var parent = Path.GetDirectoryName(full);
        return string.Equals(Path.GetFileName(full), BuildFolder, HostSystem.Paths) && IsPack(parent) ? parent : null;
    }

    /// <summary>The pack a game folder setting points into: the pack itself, or the pack its build\ belongs to.</summary>
    public static string? Find(string? folder) => PackOf(folder) ?? (IsPack(folder) ? Path.GetFullPath(folder!) : null);

    /// <summary>True when the pack's game is not built, or was built from different source than the pack holds now.</summary>
    public static bool NeedsRebuild(string pack)
    {
        var built = Path.Combine(pack, BuildFolder);
        if (!File.Exists(Path.Combine(built, GameProcess.ExeName)) || !File.Exists(Path.Combine(built, Marker))) return true;
        try { return !File.ReadAllBytes(Path.Combine(pack, Marker)).AsSpan().SequenceEqual(File.ReadAllBytes(Path.Combine(built, Marker))); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return true; }
    }

    /// <summary>Builds the game into build\ from the player's ROM. Cancelling stops every tool it started.</summary>
    public static Task BuildAsync(string pack, string rom, IProgress<OperationProgress>? progress, CancellationToken cancellationToken) =>
        BuildAsync(pack, rom, progress, cancellationToken, null, null);

    /// <summary>
    /// The same build for a randomizer seed (RandoBuilder): <paramref name="variant"/> says what differs, and
    /// <paramref name="buildFolder"/> is its own build tree. The pack's own build\ is not touched.
    /// </summary>
    public static async Task BuildAsync(string pack, string rom, IProgress<OperationProgress>? progress, CancellationToken cancellationToken,
        SetupBuild.Variant? variant, string? buildFolder)
    {
        // One build per game folder at a time: Game setup and every randomizer seed generate through the same
        // recomp\funcs.h, so two at once (two windows, or setup during a seed) could mix their code.
        using var buildLock = TakeBuildLock(pack);
        var output = buildFolder ?? Path.Combine(pack, BuildFolder);
        try { await SetupBuild.RunAsync(pack, rom, output, variant, progress, cancellationToken).ConfigureAwait(false); }
        catch (Exception error) when (error is InvalidOperationException or IOException or UnauthorizedAccessException)
        {
            var log = Path.Combine(output, SetupBuild.LogFile);
            throw new InvalidOperationException(error.Message + FolderHint(pack) + (File.Exists(log) ? Environment.NewLine + "Full log: " + log : ""), error);
        }
        if (variant is null && NeedsRebuild(pack))
            throw new InvalidOperationException("The build finished but " + Path.Combine(pack, BuildFolder, Marker)
                + " does not match this release. Run Game setup again; if it repeats, extract the release again into the same folder.");
    }

    /// <summary>The file a running build holds open in the game folder.</summary>
    public const string BuildLockFile = ".companion-build.lock";

    /// <summary>True while a build of this game folder is running (in this or another Companion).</summary>
    public static bool IsBuilding(string pack)
    {
        try { using var probe = TakeBuildLock(pack); return false; }
        catch (InvalidOperationException) { return true; }
    }

    private static FileStream TakeBuildLock(string pack)
    {
        try
        {
            return new FileStream(Path.Combine(pack, BuildLockFile), FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None, 1, FileOptions.DeleteOnClose);
        }
        catch (IOException)
        {
            throw new InvalidOperationException("The game is already being built (Game setup or a randomizer seed). Wait until that build has finished, then try again.");
        }
        catch (UnauthorizedAccessException)
        {
            throw new InvalidOperationException("The launcher cannot write to " + pack + ". Move the game folder somewhere you own, such as " + HostSystem.ShortFolder + ".");
        }
    }
}
