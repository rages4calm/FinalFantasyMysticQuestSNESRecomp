using Companion.Launcher.Core;

/// <summary>
/// The ROM this port plays: Final Fantasy Mystic Quest (USA) Rev 1. The numbers mirror rom_identity.txt at the repo root
/// (the tests compare them). Only the player's own file is read; nothing is copied or stored.
/// </summary>
public static class RomCheck
{
    public const string FileName = "Final Fantasy - Mystic Quest (USA) (Rev 1).sfc";
    public const string Rev1Sha256 = "f71817f55febd32fd1dce617a326a77b6b062dd0d4058ecd289f64af1b7a1d05";
    public const string Rev1Crc32 = "2c52c792";
    public const string Rev1Md5 = "f7faeae5a847c098d677070920769ca2";
    public const long Rev1Size = 524288;
    /// <summary>The first 1992 printing (v1.0). The game ran on it before 2026-12-07; it now needs Rev 1.</summary>
    public const string V10Sha256 = "6151389f33ce2e53db3cd99592440c0020f5f4668f581ce3bd615bc92077f255";
    /// <summary>RetroAchievements game 909 is the Rev 1 set (rom_identity.txt).</summary>
    public const int RetroAchievementsGameId = 909;

    public enum Kind { Missing, Rev1, V10, Other, Unreadable }
    public sealed record Result(Kind Kind, string Message, RomIdentityResult? Identity);

    private static readonly object Gate = new();
    private static (string Key, Result Value)? cache;

    /// <summary>Checks a ROM file. The answer is remembered until the file's path, size or time changes.</summary>
    public static Result Check(string path)
    {
        if (string.IsNullOrWhiteSpace(path) || !Path.IsPathFullyQualified(path) || !File.Exists(path))
            return new(Kind.Missing, "Choose your Final Fantasy Mystic Quest (USA) Rev 1 ROM on the Game page, then Apply.", null);
        string key;
        try { var info = new FileInfo(path); key = info.FullName + "|" + info.Length + "|" + info.LastWriteTimeUtc.Ticks; }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return new(Kind.Unreadable, "Cannot read the ROM: " + error.Message, null); }
        lock (Gate) if (cache is { } hit && hit.Key == key) return hit.Value;
        Result result;
        try
        {
            var identity = RomIdentity.Compute(path, CopierHeaderRule.Snes512);
            result = identity.Sha256 switch
            {
                Rev1Sha256 => new(Kind.Rev1, "USA Rev 1 ROM verified.", identity),
                V10Sha256 => new(Kind.V10, "This ROM is the first 1992 printing (v1.0); this port needs Rev 1. Choose your (USA) (Rev 1) file on the Game page.", identity),
                _ => new(Kind.Other, $"This is not the Final Fantasy Mystic Quest (USA) Rev 1 ROM (its SHA-256 is {identity.Sha256}). Use a clean, unpatched dump.", identity),
            };
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            result = new(Kind.Unreadable, "Cannot use this ROM: " + error.Message, null);
        }
        lock (Gate) cache = (key, result);
        return result;
    }
}
