/// <summary>
/// Which of the game's mods a randomizer seed may use. The seed's game is built from the same mod packages as the
/// original game, and its mod settings are copied from the original game each time a seed starts; these rules are
/// applied on top, so a combination that would conflict with the randomizer can never be switched on for a seed.
///
/// Checked against seeds of every website preset (tools/rando_check.py, docs/RANDOMIZER.md):
/// * NotInSeeds: the randomizer does the same thing itself, or rewrites the code the mod changes. Always off.
/// * RaceOff: works with seeds, but changes the game's rules, so a race seed leaves it off.
/// Everything else (widescreen, smooth song changes, weapon switching while walking, music packs) is left as the
/// player set it.
/// </summary>
public static class SeedRules
{
    public sealed record Rule(string Package, string Feature, string Why);

    public static readonly IReadOnlyList<Rule> NotInSeeds = new Rule[]
    {
        new("ffmq.fixes", "life_undead", "Every randomizer seed already fixes Life against the undead."),
        new("ffmq.fixes", "pazuzu_floor6", "The randomizer sets Pazuzu's floors itself."),
        new("ffmq.fixes", "companion_gear", "Every randomizer seed already fixes companions keeping the previous partner's resistances."),
    };

    public static readonly IReadOnlyList<Rule> RaceOff = new Rule[]
    {
        new("ffmq.cheats", "hp", "Cheat."),
        new("ffmq.cheats", "charges", "Cheat."),
        new("ffmq.cheats", "gold", "Cheat."),
        new("ffmq.gameplay", "rewards", "Changes experience and gold."),
        new("ffmq.gameplay", "difficulty", "Changes monster strength (on top of the seed's own enemy settings)."),
        new("ffmq.gameplay", "enemy_hp", "Changes monster HP (on top of the seed's own enemy settings)."),
        new("ffmq.gameplay", "no_white_on_enemies", "Changes how spells target."),
        new("ffmq.gameplay", "battle_speed", "Makes battles faster than for other racers."),
        new("ffmq.gameplay", "smart_allies", "Companions fight better than the original game's."),
        new("ffmq.fixes", "silence", "Changes how Silence works."),
    };

    /// <summary>The seed's state.toml: the original game's (or none), with the rules applied.</summary>
    public static string SeedState(string? mainState, bool race)
    {
        var document = StateDocument.Parse(mainState ?? "format_version = 1\n");
        foreach (var rule in NotInSeeds.Concat(race ? RaceOff : Array.Empty<Rule>()))
        {
            if (document.Package(rule.Package) is null) document.AddPackage(rule.Package, "1.0.0");
            var block = document.Feature(rule.Package, rule.Feature) ?? document.AddFeature(rule.Package, rule.Feature, false);
            block.Set("enabled", "false");
        }
        return document.ToString();
    }

    /// <summary>Whether a feature is switched on in a state.toml text (false when the text does not name it).</summary>
    public static bool IsOn(string? state, string package, string feature)
    {
        if (state is null) return false;
        try { return StateDocument.Parse(state).Feature(package, feature)?.Get("enabled") == "true"; }
        catch (InvalidDataException) { return false; }
    }

    /// <summary>For the Randomizer window: what of the player's current mod settings a seed changes.</summary>
    public static IReadOnlyList<string> Effects(string? mainState, bool race)
    {
        var list = new List<string>();
        foreach (var rule in NotInSeeds)
            if (IsOn(mainState, rule.Package, rule.Feature)) list.Add(rule.Feature.Replace('_', ' ') + ": off in seeds. " + rule.Why);
        if (race)
            foreach (var rule in RaceOff)
                if (IsOn(mainState, rule.Package, rule.Feature) || (rule.Feature == "smart_allies" && !IsOff(mainState, rule.Package, rule.Feature)))
                    list.Add(rule.Feature.Replace('_', ' ') + ": off for races. " + rule.Why);
        return list;
    }

    private static bool IsOff(string? state, string package, string feature)
    {
        if (state is null) return false;
        try { return StateDocument.Parse(state).Feature(package, feature)?.Get("enabled") == "false"; }
        catch (InvalidDataException) { return false; }
    }
}
