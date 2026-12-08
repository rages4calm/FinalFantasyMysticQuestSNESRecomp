/// <summary>
/// A release is a setup pack: source, the setup program (FinalFantasyMysticQuestSNESRecomp.exe at the top) and
/// SOURCE_REVISIONS, which only release zips ship. The player's machine builds the playable game into build\, and
/// that game keeps its config.ini, saves and mods beside itself there. Each successful build copies
/// SOURCE_REVISIONS into build\ (CMakeLists.txt), so a copy that does not match the pack's means the source changed
/// (an update) and the game has to be rebuilt before it is played. A developer's own game folder has no
/// SOURCE_REVISIONS and none of this applies to it.
/// </summary>
public static class SetupPack
{
    public const string Marker = "SOURCE_REVISIONS", BuildFolder = "build";

    public static bool IsPack(string? folder) =>
        folder is { Length: > 0 } && File.Exists(Path.Combine(folder, Marker)) && File.Exists(Path.Combine(folder, GameProcess.ExeName));

    /// <summary>The folder the game's settings and saves live in: a pack's build\ once it has been built.</summary>
    public static string GameFolder(string folder) =>
        IsPack(folder) && File.Exists(Path.Combine(folder, BuildFolder, GameProcess.ExeName)) ? Path.Combine(folder, BuildFolder) : folder;

    /// <summary>The pack a build\ folder belongs to, or null.</summary>
    public static string? PackOf(string? folder)
    {
        if (folder is not { Length: > 0 }) return null;
        var full = Path.GetFullPath(folder).TrimEnd(Path.DirectorySeparatorChar);
        var parent = Path.GetDirectoryName(full);
        return string.Equals(Path.GetFileName(full), BuildFolder, StringComparison.OrdinalIgnoreCase) && IsPack(parent) ? parent : null;
    }

    /// <summary>True when the pack's game is not built, or was built from different source than the pack holds now.</summary>
    public static bool NeedsRebuild(string pack)
    {
        var built = Path.Combine(pack, BuildFolder);
        if (!File.Exists(Path.Combine(built, GameProcess.ExeName)) || !File.Exists(Path.Combine(built, Marker))) return true;
        try { return !File.ReadAllBytes(Path.Combine(pack, Marker)).AsSpan().SequenceEqual(File.ReadAllBytes(Path.Combine(built, Marker))); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return true; }
    }
}
