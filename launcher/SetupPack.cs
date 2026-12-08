using System.Diagnostics;
using System.Text;
using Companion.Launcher.Core;

/// <summary>
/// A release is a setup pack: source, the setup program (setup\FinalFantasyMysticQuestSNESRecomp.exe; releases up to
/// 0.3.7 had it at the top) and SOURCE_REVISIONS, which only release zips ship. The launcher builds the playable game
/// into build\ through the setup program (Game setup, <see cref="BuildAsync"/>), and that game keeps its config.ini,
/// saves and mods beside itself there. Each successful build copies SOURCE_REVISIONS into build\ (CMakeLists.txt), so
/// a copy that does not match the pack's means the source changed (an update) and the game has to be built again
/// before it is played. A developer's own game folder has no SOURCE_REVISIONS and none of this applies to it.
///
/// The setup program has a window of its own (recomp-ui). Players never see it: until 0.3.8 Play opened it whenever
/// a build was due, players pressed its Play without rebuilding, and kept playing the game from before an update.
/// </summary>
public static class SetupPack
{
    public const string Marker = "SOURCE_REVISIONS", BuildFolder = "build", SetupFolder = "setup";
    /// <summary>The top-level forwarder (player/forwarder) is about 90 KB; a real setup program is tens of MB.</summary>
    public const long ForwarderMaxBytes = 1024 * 1024;

    /// <summary>The setup program: setup\ in current packs, the top of the pack in releases up to 0.3.7.</summary>
    public static string? SetupExe(string? pack)
    {
        if (pack is not { Length: > 0 }) return null;
        var current = Path.Combine(pack, SetupFolder, GameProcess.ExeName);
        if (File.Exists(current)) return current;
        // A 0.3.7-or-older pack. Since 0.3.8 the top holds only a small forwarder under this name (it opens the
        // launcher), which must never be taken for the setup program.
        var old = Path.Combine(pack, GameProcess.ExeName);
        try { return File.Exists(old) && new FileInfo(old).Length > ForwarderMaxBytes ? old : null; }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return null; }
    }

    private static bool IsAscii(string text) => text.All(c => c < 128);
    private static void TryDelete(string? path) { try { if (path is not null && File.Exists(path)) File.Delete(path); } catch (Exception) { } }

    /// <summary>What about the folder itself can break a build, said up front so the player can move it.</summary>
    public static string FolderHint(string pack)
    {
        // Object files sit about 150 characters below build\; past Windows' 260-character limit some tools fail.
        if (Path.GetFullPath(pack).Length > 100)
            return Environment.NewLine + "This folder's path is long (" + Path.GetFullPath(pack).Length + " characters). Move the whole folder somewhere short, such as C:\\Games\\FFMQ, and run Game setup again; your saves move with it.";
        if (!IsAscii(pack))
            return Environment.NewLine + "This folder's path has non-English characters. If the build keeps failing, move the whole folder somewhere such as C:\\Games\\FFMQ and run Game setup again; your saves move with it.";
        return "";
    }

    /// <summary>
    /// Releases up to 0.3.7 kept the setup program at the top of the pack, beside the launcher, where players took it
    /// for a second launcher. Once a newer pack's setup\ copy is there, the old top-level one is removed. Returns
    /// whether it was (false when there was none, or it is in use; the next start tries again).
    /// </summary>
    public static bool RemoveOldSetupExe(string? pack)
    {
        if (pack is not { Length: > 0 } || !File.Exists(Path.Combine(pack, Marker))) return false;
        var old = Path.Combine(pack, GameProcess.ExeName);
        if (!File.Exists(old) || !File.Exists(Path.Combine(pack, SetupFolder, GameProcess.ExeName))) return false;
        try { File.Delete(old); return true; }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return false; }
    }

    public static bool IsPack(string? folder) =>
        folder is { Length: > 0 } && File.Exists(Path.Combine(folder, Marker)) && SetupExe(folder) is not null;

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

    /// <summary>
    /// Builds the game into build\ from the player's ROM: the setup program's --companion-build, with no window.
    /// It prints "progress &lt;0..1 or -&gt; &lt;text&gt;" lines; on failure the reason is the last lines it wrote to
    /// stderr, and the whole build is in build\snesrecomp_rebuild.log. Cancelling stops the whole process tree.
    /// </summary>
    public static async Task BuildAsync(string pack, string rom, IProgress<OperationProgress>? progress, CancellationToken cancellationToken)
    {
        var exe = SetupExe(pack) ?? throw new InvalidOperationException(
            "This folder is missing its setup program (setup\\" + GameProcess.ExeName + "). Extract the whole release zip again into the same folder; your saves stay.");
        var info = new ProcessStartInfo(exe)
        {
            WorkingDirectory = pack,
            UseShellExecute = false,
            CreateNoWindow = true,
            RedirectStandardOutput = true,
            RedirectStandardError = true,
            RedirectStandardInput = true,
            StandardOutputEncoding = Encoding.UTF8,
            StandardErrorEncoding = Encoding.UTF8,
        };
        // The setup program is a narrow-character (ANSI) program: a ROM path with characters outside the system code
        // page would reach it mangled. Such a ROM is read from a plain-named copy in build\ instead, removed after.
        var romCopy = IsAscii(rom) ? null : Path.Combine(pack, BuildFolder, "companion-rom-input.sfc");
        if (romCopy is not null) { Directory.CreateDirectory(Path.GetDirectoryName(romCopy)!); File.Copy(rom, romCopy, true); }
        info.ArgumentList.Add("--companion-build");
        info.ArgumentList.Add("--rom");
        info.ArgumentList.Add(romCopy ?? rom);
        // Fixes the EarthBound and Lagoon companions needed on players' machines:
        // - a non-English Windows locale (cp932) broke the Python step's file reads; force UTF-8 there;
        // - a launcher started from PowerShell 7 leaks its module path, and Windows PowerShell 5.1 (the build's
        //   timestamp fix-up) then cannot load its own Get-ChildItem.
        info.Environment["PYTHONUTF8"] = "1";
        info.Environment["PYTHONIOENCODING"] = "utf-8";
        info.Environment.Remove("PSModulePath");
        // The setup program finds the source tree from its own folder; never from a stale override.
        info.Environment.Remove("SNESRECOMP_PROJECT_ROOT");
        info.Environment.Remove("SNESRECOMP_BUILD_DIR");
        var errors = new Queue<string>();
        using var process = new Process { StartInfo = info, EnableRaisingEvents = true };
        process.OutputDataReceived += (_, e) =>
        {
            if (e.Data is not { } line || !line.StartsWith("progress ", StringComparison.Ordinal)) return;
            var rest = line["progress ".Length..];
            var space = rest.IndexOf(' ');
            var number = space < 0 ? rest : rest[..space];
            var text = space < 0 ? "" : rest[(space + 1)..];
            // A comma-decimal locale must not turn "0,5" into nothing.
            double? fraction = double.TryParse(number.Replace(',', '.'), System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out var f) ? f : null;
            if (text.Length > 0 || fraction is not null) progress?.Report(new(text.Length > 0 ? text : "Building the game…", fraction));
        };
        process.ErrorDataReceived += (_, e) =>
        {
            if (string.IsNullOrWhiteSpace(e.Data)) return;
            lock (errors) { errors.Enqueue(e.Data.Trim()); while (errors.Count > 12) errors.Dequeue(); }
        };
        try { process.Start(); }
        catch (System.ComponentModel.Win32Exception error)
        {
            throw new InvalidOperationException("The setup program could not start (" + error.Message + "). If your antivirus quarantined it, restore "
                + exe + " or extract the release again.", error);
        }
        process.StandardInput.Close();
        process.BeginOutputReadLine();
        process.BeginErrorReadLine();
        try { await process.WaitForExitAsync(cancellationToken).ConfigureAwait(false); }
        catch (OperationCanceledException)
        {
            try { if (!process.HasExited) process.Kill(entireProcessTree: true); } catch (InvalidOperationException) { }
            await process.WaitForExitAsync(CancellationToken.None).ConfigureAwait(false);
            TryDelete(romCopy);
            throw;
        }
        process.WaitForExit();   // drains the redirected streams
        TryDelete(romCopy);
        if (process.ExitCode != 0)
        {
            string tail;
            lock (errors) tail = string.Join(Environment.NewLine, errors.Where(l => !l.StartsWith("snesrecomp-codegen: ====", StringComparison.Ordinal)).TakeLast(6));
            var log = Path.Combine(pack, BuildFolder, "snesrecomp_rebuild.log");
            throw new InvalidOperationException("Building the game failed (exit " + process.ExitCode + ")."
                + (tail.Length > 0 ? Environment.NewLine + tail : "")
                + FolderHint(pack)
                + (File.Exists(log) ? Environment.NewLine + "Full log: " + log : ""));
        }
        if (NeedsRebuild(pack))
            throw new InvalidOperationException("The build finished but " + Path.Combine(pack, BuildFolder, Marker)
                + " does not match this release. Run Game setup again; if it repeats, extract the release again into the same folder.");
    }
}
