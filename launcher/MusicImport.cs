using System.Diagnostics;
using System.IO.Compression;
using System.Text;
using System.Text.RegularExpressions;

/// <summary>
/// Imports an FFMQ MSU-1 music pack into a game folder, with the same rules as player\import_music.ps1 (what
/// "Import Music Pack.cmd" runs on Windows): tracks are files named &lt;name&gt;-&lt;1 to 26&gt;.pcm; a source with several packs
/// gives the one with the most songs; each file must be MSU-1 audio; and the Replacement music mod is switched on.
/// The tracks are copied first and swapped in at the end, so a pack that cannot be read leaves the old music in place.
/// </summary>
public static class MusicImport
{
    public const int Songs = 26;
    private static readonly Regex TrackName = new(@"-(\d{1,4})\.pcm$", RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);

    private sealed record Track(int Number, string Name, string Prefix, Func<Stream> Open);

    /// <summary>Returns what happened, in one or two sentences for the player.</summary>
    public static string Import(string game, IReadOnlyList<string> sources, Action<string>? progress = null, CancellationToken cancellationToken = default)
    {
        var tracks = new List<Track>();
        var archives = new List<ZipArchive>();
        var temporary = new List<string>();
        void Add(string name, Func<Stream> open)
        {
            if (TrackName.Match(name) is { Success: true } match && int.Parse(match.Groups[1].Value) is >= 1 and <= Songs and var number)
                tracks.Add(new(number, name, name[..match.Index], open));
        }
        void AddFolder(string folder)
        {
            foreach (var file in Directory.EnumerateFiles(folder, "*", SearchOption.AllDirectories)) Add(Path.GetFileName(file), () => File.OpenRead(file));
        }
        var staging = Path.Combine(game, ".music-import-" + Guid.NewGuid().ToString("N")[..8]);
        try
        {
            foreach (var source in sources)
            {
                cancellationToken.ThrowIfCancellationRequested();
                if (Directory.Exists(source)) { AddFolder(source); continue; }
                if (!File.Exists(source)) throw new InvalidOperationException("Not found: " + source);
                switch (Path.GetExtension(source).ToLowerInvariant())
                {
                    case ".pcm": Add(Path.GetFileName(source), () => File.OpenRead(source)); break;
                    case ".zip":
                        ZipArchive zip;
                        try { zip = ZipFile.OpenRead(source); }
                        catch (InvalidDataException) { throw new InvalidOperationException(Path.GetFileName(source) + " could not be read as a .zip file. Download it again, or extract it and choose its .pcm files."); }
                        archives.Add(zip);
                        foreach (var entry in zip.Entries) Add(entry.Name, entry.Open);
                        break;
                    case ".7z" or ".rar":
                        progress?.Invoke("Unpacking " + Path.GetFileName(source) + " (this can take a minute)…");
                        var folder = Path.Combine(Path.GetTempPath(), "ffmq-music-" + Guid.NewGuid().ToString("N"));
                        temporary.Add(folder);
                        Unpack(source, folder, cancellationToken);
                        AddFolder(folder);
                        break;
                    default: throw new InvalidOperationException(Path.GetFileName(source) + " is not a .zip, .rar or .7z pack or a .pcm track.");
                }
            }
            if (tracks.Count == 0)
                throw new InvalidOperationException("No MSU-1 tracks found (files named like ffmq_msu1-1.pcm), so nothing was changed. The small ffmq_msu1.zip patch kit has no music in it: the .pcm files are a separate download (see the music guide).");
            var prefix = tracks.GroupBy(track => track.Prefix, StringComparer.OrdinalIgnoreCase).OrderByDescending(group => group.Select(track => track.Number).Distinct().Count()).First();

            Directory.CreateDirectory(staging);
            var bad = new List<string>();
            var copied = new List<string>();
            foreach (var track in prefix.GroupBy(track => track.Number).Select(group => group.Last()).OrderBy(track => track.Number))
            {
                cancellationToken.ThrowIfCancellationRequested();
                progress?.Invoke("Checking and copying " + track.Name + "…");
                var name = "ffmq_msu1-" + track.Number + ".pcm";
                using (var input = track.Open())
                using (var output = File.Create(Path.Combine(staging, name))) input.CopyTo(output);
                if (IsMsu1(Path.Combine(staging, name))) copied.Add(name);
                else { bad.Add(track.Name); File.Delete(Path.Combine(staging, name)); }
            }
            if (copied.Count == 0) throw new InvalidOperationException("None of these files is MSU-1 audio, so nothing was changed.");
            DeleteTracks(game);
            var music = Path.Combine(game, "music");
            Directory.CreateDirectory(music);
            foreach (var name in copied) File.Move(Path.Combine(staging, name), Path.Combine(music, name), true);
            Switch(game, true);
            return "Imported " + copied.Count + " of " + Songs + " songs from '" + prefix.Key + "'. Replacement music is on"
                + (copied.Count < Songs ? "; the other songs keep the original music." : ".")
                + (bad.Count > 0 ? " Skipped, not MSU-1 audio: " + string.Join(", ", bad) + "." : "");
        }
        finally
        {
            foreach (var zip in archives) zip.Dispose();
            foreach (var folder in temporary.Append(staging))
                try { if (Directory.Exists(folder)) Directory.Delete(folder, true); } catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        }
    }

    public static string Remove(string game)
    {
        DeleteTracks(game);
        Switch(game, false);
        return "Imported music removed; the original music plays again.";
    }

    private static void DeleteTracks(string game)
    {
        var music = Path.Combine(game, "music");
        if (Directory.Exists(music)) foreach (var file in Directory.EnumerateFiles(music, "*.pcm")) File.Delete(file);
    }

    private static bool IsMsu1(string file)
    {
        Span<byte> head = stackalloc byte[8];
        using var stream = File.OpenRead(file);
        return stream.ReadAtLeast(head, 8, throwOnEndOfStream: false) == 8 && head[..4].SequenceEqual("MSU1"u8);
    }

    /// <summary>Turns the ffmq.music "tracks" feature on or off in state.toml, the way the game writes it.</summary>
    private static void Switch(string game, bool on)
    {
        var state = ModCatalog.StatePath(game);
        Directory.CreateDirectory(Path.GetDirectoryName(state)!);
        var text = File.Exists(state) ? File.ReadAllText(state) : "format_version = 1\n";
        var feature = new Regex("(\\[\\[feature\\]\\]\\s*\\r?\\npackage_id = \"ffmq\\.music\"\\s*\\r?\\nid = \"tracks\"\\s*\\r?\\nenabled = )(true|false)");
        if (feature.IsMatch(text)) text = feature.Replace(text, "${1}" + (on ? "true" : "false"));
        else if (on)
        {
            if (!Regex.IsMatch(text, "^id = \"ffmq\\.music\"", RegexOptions.Multiline)) text = text.TrimEnd() + "\n\n[[package]]\nid = \"ffmq.music\"\nversion = \"1.0.0\"\n";
            text = text.TrimEnd() + "\n\n[[feature]]\npackage_id = \"ffmq.music\"\nid = \"tracks\"\nenabled = true\n";
        }
        File.WriteAllText(state, text, new UTF8Encoding(false));
    }

    /// <summary>.rar and .7z need a program that reads them: Windows' own tar, or bsdtar / 7-Zip where installed.</summary>
    private static void Unpack(string archive, string folder, CancellationToken cancellationToken)
    {
        IEnumerable<(string Program, string[] Arguments)> Ways()
        {
            string[] Tar() => new[] { "-xf", archive, "-C", folder, "*.pcm" };
            string[] SevenZip() => new[] { "x", "-y", "-o" + folder, archive, "*.pcm", "-r" };
            if (HostSystem.Windows)
            {
                yield return (Path.Combine(Environment.SystemDirectory, "tar.exe"), Tar());
                yield return (Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles), "7-Zip", "7z.exe"), SevenZip());
                yield break;
            }
            yield return ("bsdtar", Tar());
            foreach (var name in new[] { "7z", "7zz", "7za" }) yield return (name, SevenZip());
            yield return ("unrar", new[] { "x", "-y", archive, "*.pcm", folder + "/" });
        }
        foreach (var (program, arguments) in Ways())
        {
            if (Path.IsPathRooted(program) && !File.Exists(program)) continue;
            if (Directory.Exists(folder)) Directory.Delete(folder, true);
            Directory.CreateDirectory(folder);
            var info = new ProcessStartInfo(program) { UseShellExecute = false, CreateNoWindow = true, RedirectStandardOutput = true, RedirectStandardError = true, RedirectStandardInput = true };
            foreach (var argument in arguments) info.ArgumentList.Add(argument);
            using var process = new Process { StartInfo = info };
            try { process.Start(); } catch (System.ComponentModel.Win32Exception) { continue; }   // not installed
            process.StandardInput.Close();
            process.OutputDataReceived += (_, _) => { };
            process.ErrorDataReceived += (_, _) => { };
            process.BeginOutputReadLine();
            process.BeginErrorReadLine();
            try { process.WaitForExitAsync(cancellationToken).GetAwaiter().GetResult(); }
            catch (OperationCanceledException) { try { process.Kill(true); process.WaitForExit(); } catch (InvalidOperationException) { } throw; }
            if (process.ExitCode == 0) return;
        }
        throw new InvalidOperationException("Could not unpack " + Path.GetFileName(archive) + ". Extract it yourself (for example with "
            + (HostSystem.Windows ? "7-Zip" : "your file manager") + "), then import the .pcm files from it.");
    }
}
