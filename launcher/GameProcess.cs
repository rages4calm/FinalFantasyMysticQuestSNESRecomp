/// <summary>
/// The game's program. It rewrites config.ini and state.toml itself, so the launcher does not write them while it plays.
/// </summary>
public static class GameProcess
{
    public const string BaseName = "FinalFantasyMysticQuestSNESRecomp";
    public static readonly string ExeName = HostSystem.Program(BaseName);

    public static bool IsRunning(string gameFolder) =>
        !string.IsNullOrEmpty(gameFolder) && HostSystem.IsRunning(Path.Combine(gameFolder, ExeName));
}
