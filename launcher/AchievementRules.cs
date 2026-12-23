/// <summary>
/// Which mod features keep RetroAchievements on. This is the launcher's only copy of the rule, and it mirrors the
/// game's own table, kFfmqRaRules in src/ffmq_ra.c: when that table changes, change this one (the tests compare them).
///
/// The game's rule, which the launcher follows: a listed feature blocks or not as listed; any feature that is not
/// listed blocks; and here, every feature of a package whose id ends in ".cheats" blocks.
/// </summary>
public static class AchievementRules
{
    public sealed record Rule(string Package, string Feature, bool Blocks, string? Reason);

    /// <summary>Same rows, same order, same reasons as kFfmqRaRules.</summary>
    public static readonly IReadOnlyList<Rule> Rules = new Rule[]
    {
        new("ffmq.gameplay", "rewards", true, "Battle rewards is on"),
        new("ffmq.gameplay", "difficulty", true, "Difficulty is on"),
        new("ffmq.gameplay", "enemy_hp", true, "Enemy HP is on"),
        new("ffmq.gameplay", "no_white_on_enemies", true, "No white magic on enemies is on"),
        new("ffmq.gameplay", "battle_speed", false, null),
        new("ffmq.gameplay", "weapon_switch_walking", false, null),
        new("ffmq.gameplay", "smart_allies", false, null),
        new("ffmq.gameplay", "smooth_songs", false, null),
        new("ffmq.fixes", "life_undead", true, "Life kills undead is on"),
        new("ffmq.fixes", "silence", true, "Silence works is on"),
        new("ffmq.fixes", "pazuzu_floor6", true, "Pazuzu stays on floor 6 is on"),
        new("ffmq.fixes", "companion_gear", false, null),
        new("ffmq.cheats", "hp", true, "A cheat is on"),
        new("ffmq.cheats", "charges", true, "A cheat is on"),
        new("ffmq.cheats", "gold", true, "A cheat is on"),
        new("ffmq.music", "tracks", false, null),
        new("ffmq", "widescreen", false, null),
        new("snesrecomp.diagnostics.coverage", "capture", false, null),
    };

    public static bool Blocks(string package, string feature)
    {
        if (package.EndsWith(".cheats", StringComparison.Ordinal)) return true;
        return Rules.FirstOrDefault(rule => rule.Package == package && rule.Feature == feature) is not { } rule || rule.Blocks;
    }

    /// <summary>
    /// Why RetroAchievements will be off with these features on, or null. Listed rules first in table order, then
    /// anything else, so the same selection always gives the same sentence (as the game does).
    /// </summary>
    public static string? Reason(IEnumerable<(string Package, string Feature, string Name)> enabled)
    {
        var on = enabled.ToList();
        foreach (var rule in Rules.Where(rule => rule.Blocks))
            if (on.Any(item => item.Package == rule.Package && item.Feature == rule.Feature)) return rule.Reason ?? "A mod that changes the game is on";
        var other = on.FirstOrDefault(item => Blocks(item.Package, item.Feature));
        return other.Package is null ? null : other.Name + " is on";
    }
}
