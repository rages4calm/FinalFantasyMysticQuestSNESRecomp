using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.IO.Compression;
using System.Net.Http.Headers;
using System.Text;
using System.Text.Json;
using System.Text.RegularExpressions;
using Companion.Launcher.Core;

/// <summary>
/// Builds the game from the player's ROM, on Windows and Linux alike, with nothing installed beforehand:
///
///   0 - 20 %    the build tools (cmake, clang, ninja, python, SDL3): found, or downloaded once per computer
///   20 - 40 %   python snesrecomp/snesrecomp_cli.py generate: checks the ROM and writes the game's C code
///   40 - 45 %   cmake configure, the first time (and every time for a randomizer seed)
///   45 - 100 %  cmake --build
///
/// Everything the tools print goes to build\snesrecomp_rebuild.log. This replaced a separate setup program (0.5.4 and
/// older), which needed curl and tar from the system and so could not finish under Proton.
/// </summary>
public static class SetupBuild
{
    public const string LogFile = "snesrecomp_rebuild.log";
    /// <summary>Marks a folder as holding the game's source.</summary>
    public const string SourceCli = "snesrecomp/snesrecomp_cli.py";

    /// <summary>A build other than the release's own: a randomizer seed (RandoBuilder).</summary>
    public sealed record Variant(string IdentityFile, string CfgDir, string GenDir, IReadOnlyList<string> CMakeArguments);

    public static async Task RunAsync(string pack, string rom, string buildFolder, Variant? variant, IProgress<OperationProgress>? progress, CancellationToken cancellationToken)
    {
        pack = Path.GetFullPath(pack);
        if (!File.Exists(Path.Combine(pack, SourceCli)) || !File.Exists(Path.Combine(pack, "CMakeLists.txt")))
            throw new InvalidOperationException("This folder is missing the game's source files. Extract the whole release zip again into the same folder; your saves stay.");
        if (!File.Exists(rom)) throw new InvalidOperationException("Your ROM was not found: " + rom);
        Directory.CreateDirectory(buildFolder);
        using var log = new BuildLog(Path.Combine(buildFolder, LogFile));

        progress?.Report(new("Checking the build tools…", 0));
        var tools = await Toolchain.EnsureAsync(pack, new Span(progress, 0, 0.20), log, cancellationToken).ConfigureAwait(false);
        log.Section("tools: " + tools.Description);

        await GenerateAsync(tools, pack, rom, variant, new Span(progress, 0.20, 0.20), log, cancellationToken).ConfigureAwait(false);

        // A seed configures every time: its values (which ROM, which generated code) change from one to the next in the
        // same build tree, and configuring a warm tree takes seconds.
        if (!ConfiguredHere(pack, buildFolder) || variant is not null)
            await ConfigureAsync(tools, pack, buildFolder, variant, new Span(progress, 0.40, 0.05), log, cancellationToken).ConfigureAwait(false);

        var build = new Span(progress, 0.45, 0.55);
        build.Report("Building the game (a few minutes)…", 0);
        log.Section("cmake --build");
        var step = new Regex(@"^\[(\d+)/(\d+)\]", RegexOptions.CultureInvariant);
        var exit = await RunToolAsync(tools, tools.CMake, new[] { "--build", buildFolder, "--parallel", "--target", GameProcess.BaseName }, pack, log, line =>
        {
            if (step.Match(line) is { Success: true } match && double.TryParse(match.Groups[2].Value, NumberStyles.None, CultureInfo.InvariantCulture, out var total) && total > 0)
                build.Report("Building the game (" + match.Groups[1].Value + " of " + match.Groups[2].Value + ")…", double.Parse(match.Groups[1].Value, CultureInfo.InvariantCulture) / total);
        }, cancellationToken).ConfigureAwait(false);
        if (exit != 0) throw log.Failure("The build", exit);
        if (!File.Exists(Path.Combine(buildFolder, GameProcess.ExeName)))
            throw new InvalidOperationException("The build finished but " + Path.Combine(buildFolder, GameProcess.ExeName) + " is missing.");
    }

    private static async Task GenerateAsync(Tools tools, string pack, string rom, Variant? variant, Span progress, BuildLog log, CancellationToken cancellationToken)
    {
        progress.Report("Checking your ROM and generating the game's code…", 0);
        log.Section("snesrecomp generate");
        var identity = ReadIdentity(variant?.IdentityFile ?? Path.Combine(pack, "rom_identity.txt"));
        var arguments = new List<string>
        {
            Path.Combine(pack, SourceCli.Replace('/', Path.DirectorySeparatorChar)), "generate", "--project-root", pack, "--rom", Path.GetFullPath(rom),
            "--cfg-dir", variant?.CfgDir ?? "recomp", "--out-dir", variant?.GenDir ?? "src/gen", "--funcs-h", "recomp/funcs.h",
        };
        foreach (var (key, flag) in new[] { ("expected_crc32", "--expected-crc32"), ("expected_sha256", "--expected-sha256") })
            if (identity.TryGetValue(key, out var digest) && digest.Length > 0) { arguments.Add(flag); arguments.Add(digest); }
        arguments.Add("--json-progress");
        // The generator prints one JSON object per line: {"event":"phase","message":...,"pct":0.15}.
        var exit = await RunToolAsync(tools, tools.Python, arguments, pack, log, line =>
        {
            if (!line.StartsWith('{')) return;
            try
            {
                using var json = JsonDocument.Parse(line);
                if (json.RootElement.TryGetProperty("event", out var kind) && kind.GetString() == "phase")
                    progress.Report("Generating the game's code…", json.RootElement.TryGetProperty("pct", out var pct) && pct.ValueKind == JsonValueKind.Number ? pct.GetDouble() : null);
            }
            catch (JsonException) { }
        }, cancellationToken).ConfigureAwait(false);
        if (exit == 3) throw new InvalidOperationException("That ROM is not the one this game is built from. Choose your Final Fantasy - Mystic Quest (USA) (Rev 1) ROM.");
        if (exit != 0) throw log.Failure("Generating the game's code", exit);
    }

    private static async Task ConfigureAsync(Tools tools, string pack, string buildFolder, Variant? variant, Span progress, BuildLog log, CancellationToken cancellationToken)
    {
        progress.Report("Preparing the build (first time)…", 0);
        PullFutureTimesBack(pack, buildFolder);
        log.Section("cmake configure");
        var arguments = new List<string> { "-S", pack, "-B", buildFolder, "-G", "Ninja", "-DCMAKE_MAKE_PROGRAM=" + tools.Ninja, "-DCMAKE_BUILD_TYPE=Release" };
        arguments.AddRange(tools.CMakeArguments);
        if (variant is not null) arguments.AddRange(variant.CMakeArguments);
        var exit = await RunToolAsync(tools, tools.CMake, arguments, pack, log, null, cancellationToken).ConfigureAwait(false);
        if (exit == 0) return;
        // A half-written cache would make the next try skip this step.
        try { File.Delete(Path.Combine(buildFolder, "CMakeCache.txt")); } catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        throw log.Failure("Preparing the build", exit);
    }

    /// <summary>
    /// A build tree holds full paths, so one from before the game folder was moved or copied still points at the old
    /// place and cannot be built. It is cleared here to be configured again; the game, saves and settings stay.
    /// </summary>
    private static bool ConfiguredHere(string pack, string buildFolder)
    {
        var cache = Path.Combine(buildFolder, "CMakeCache.txt");
        if (!File.Exists(cache)) return false;
        bool Names(string key, string folder) =>
            File.ReadLines(cache).FirstOrDefault(line => line.StartsWith(key + ":INTERNAL=", StringComparison.Ordinal)) is { } line
            && string.Equals(Path.GetFullPath(line[(line.IndexOf('=') + 1)..]), Path.TrimEndingDirectorySeparator(Path.GetFullPath(folder)), HostSystem.Paths);
        if (Names("CMAKE_HOME_DIRECTORY", pack) && Names("CMAKE_CACHEFILE_DIR", buildFolder)) return true;
        File.Delete(cache);
        var files = Path.Combine(buildFolder, "CMakeFiles");
        if (Directory.Exists(files)) Directory.Delete(files, true);
        return false;
    }

    /// <summary>
    /// A zip stores local time without a zone, so files unpacked west of where they were packed sit in the future, and
    /// ninja then configures forever. Those are set back to now.
    /// </summary>
    private static void PullFutureTimesBack(string pack, string buildFolder)
    {
        var now = DateTime.UtcNow;
        var skip = new[] { Path.GetFullPath(buildFolder), Path.Combine(pack, SetupPack.BuildFolder), Path.Combine(pack, RandoBuilder.SeedsFolder), Path.Combine(pack, "toolchain") };
        void Visit(DirectoryInfo folder)
        {
            foreach (var entry in folder.EnumerateFileSystemInfos())
            {
                if ((entry.Attributes & FileAttributes.ReparsePoint) != 0) continue;
                if (entry is DirectoryInfo sub) { if (!skip.Contains(sub.FullName, StringComparer.OrdinalIgnoreCase)) Visit(sub); }
                else if (entry.LastWriteTimeUtc > now)
                    try { entry.LastWriteTimeUtc = now; } catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
            }
        }
        Visit(new DirectoryInfo(pack));
    }

    /// <summary>rom_identity.txt: "key = value" lines; '#' starts a comment.</summary>
    public static IReadOnlyDictionary<string, string> ReadIdentity(string file)
    {
        var values = new Dictionary<string, string>(StringComparer.Ordinal);
        foreach (var raw in File.ReadAllLines(file))
        {
            var line = raw.Split('#')[0];
            var at = line.IndexOf('=');
            if (at > 0) values[line[..at].Trim()] = line[(at + 1)..].Trim().Trim('"');
        }
        return values;
    }

    // ---------------------------------------------------------------- running a tool

    /// <summary>Runs one tool with no window. Its output goes to the log and to <paramref name="line"/>; cancelling stops everything it started.</summary>
    private static async Task<int> RunToolAsync(Tools tools, string program, IEnumerable<string> arguments, string folder, BuildLog log, Action<string>? line, CancellationToken cancellationToken)
    {
        var info = new ProcessStartInfo(program)
        {
            WorkingDirectory = folder, UseShellExecute = false, CreateNoWindow = true,
            RedirectStandardOutput = true, RedirectStandardError = true, RedirectStandardInput = true,
            StandardOutputEncoding = Encoding.UTF8, StandardErrorEncoding = Encoding.UTF8,
        };
        foreach (var argument in arguments) info.ArgumentList.Add(argument);
        // Never a stale override from the player's own environment.
        foreach (var name in info.Environment.Keys.Where(name => name.StartsWith("SNESRECOMP_", StringComparison.OrdinalIgnoreCase)).ToList()) info.Environment.Remove(name);
        foreach (var name in new[] { "PYTHONHOME", "PYTHONPATH", "PSModulePath", "CFLAGS", "CXXFLAGS", "CPPFLAGS", "LDFLAGS" }) info.Environment.Remove(name);
        // A Windows that is not in English reads files in its own code page unless Python is told otherwise.
        info.Environment["PYTHONUTF8"] = "1";
        info.Environment["PYTHONIOENCODING"] = "utf-8";
        info.Environment["PYTHONNOUSERSITE"] = "1";
        foreach (var (name, value) in tools.Environment) info.Environment[name] = value;
        if (tools.Path.Count > 0)
            info.Environment["PATH"] = string.Join(Path.PathSeparator, tools.Path) + (info.Environment.TryGetValue("PATH", out var path) && !string.IsNullOrEmpty(path) ? Path.PathSeparator + path : "");

        using var process = new Process { StartInfo = info };
        void Received(object _, DataReceivedEventArgs e)
        {
            if (e.Data is not { } text) return;
            log.Line(text);
            line?.Invoke(text);
        }
        process.OutputDataReceived += Received;
        process.ErrorDataReceived += Received;
        try { process.Start(); }
        catch (Win32Exception error)
        {
            throw new InvalidOperationException("A build tool could not start (" + error.Message + "). If your antivirus quarantined it, restore " + program + " and run Game setup again.", error);
        }
        process.StandardInput.Close();
        process.BeginOutputReadLine();
        process.BeginErrorReadLine();
        try { await process.WaitForExitAsync(cancellationToken).ConfigureAwait(false); }
        catch (OperationCanceledException)
        {
            try { if (!process.HasExited) process.Kill(entireProcessTree: true); } catch (Exception error) when (error is InvalidOperationException or Win32Exception) { }
            await process.WaitForExitAsync(CancellationToken.None).ConfigureAwait(false);
            throw;
        }
        return process.ExitCode;
    }

    /// <summary>One stage's part of the whole bar. The bar never moves back: a report without a number keeps the last one.</summary>
    internal sealed class Span
    {
        private readonly IProgress<OperationProgress>? target;
        private readonly double from, size;
        private double last;
        public Span(IProgress<OperationProgress>? target, double from, double size) { this.target = target; this.from = last = from; this.size = size; }
        public void Report(string text, double? fraction)
        {
            if (fraction is { } f && double.IsFinite(f)) last = Math.Max(last, from + Math.Clamp(f, 0, 1) * size);
            target?.Report(new(text, last));
        }
    }

    internal sealed class BuildLog : IDisposable
    {
        private readonly StreamWriter writer;
        private readonly Queue<string> tail = new();
        private readonly object gate = new();
        private bool closed;
        public string FilePath { get; }

        public BuildLog(string path)
        {
            FilePath = path;
            writer = new StreamWriter(path, false, new UTF8Encoding(false)) { AutoFlush = true };
            writer.WriteLine("Final Fantasy Mystic Quest - Game setup, " + DateTime.Now.ToString("yyyy-MM-dd HH:mm:ss", CultureInfo.InvariantCulture) + ", " + Environment.OSVersion);
        }
        public void Section(string name) { lock (gate) { if (!closed) writer.WriteLine("==== " + name); tail.Clear(); } }
        public void Line(string text)
        {
            lock (gate)
            {
                if (closed) return;
                writer.WriteLine(text);
                if (string.IsNullOrWhiteSpace(text)) return;
                tail.Enqueue(text.Trim());
                while (tail.Count > 400) tail.Dequeue();
            }
        }
        /// <summary>What went wrong, in the tool's own words: the lines from its first error on, else its last ones.</summary>
        public InvalidOperationException Failure(string step, int exit)
        {
            List<string> lines;
            lock (gate) lines = tail.Select(Readable).Where(line => line.Length > 0).ToList();
            var at = lines.FindIndex(line => line.Contains("error", StringComparison.OrdinalIgnoreCase) && !line.StartsWith('['));
            var shown = at >= 0 ? lines.Skip(at).Take(6) : lines.TakeLast(6);
            return new InvalidOperationException(step + " failed (exit " + exit + ")." + Environment.NewLine + string.Join(Environment.NewLine, shown));
        }
        private static string Readable(string line)
        {
            if (!line.StartsWith('{')) return line;
            try
            {
                using var json = JsonDocument.Parse(line);
                var kind = json.RootElement.TryGetProperty("event", out var e) ? e.GetString() : null;
                return kind is "log" or "error" && json.RootElement.TryGetProperty("message", out var m) ? (kind == "error" ? "error: " : "") + m.GetString() : "";
            }
            catch (JsonException) { return line; }
        }
        public void Dispose() { lock (gate) { closed = true; writer.Dispose(); } }
    }

    // ---------------------------------------------------------------- the build tools

    /// <summary>The programs a build uses, and what they need around them.</summary>
    internal sealed record Tools(string Description, string CMake, string Ninja, string Python, IReadOnlyList<string> Path,
        IReadOnlyDictionary<string, string> Environment, IReadOnlyList<string> CMakeArguments);

    /// <summary>
    /// The portable build tools (cmake-clang-v1 of github.com/TechnicallyComputers/retcomm-toolchains), one copy per
    /// computer, shared with the other recompiled games that use them.
    /// </summary>
    internal static class Toolchain
    {
        public const string PackName = "cmake-clang-v1";
        private const string Releases = "https://github.com/TechnicallyComputers/retcomm-toolchains/releases/latest/download/";

        public static async Task<Tools> EnsureAsync(string pack, Span progress, BuildLog log, CancellationToken cancellationToken)
        {
            if (Find(pack) is { } found) return found;
            if (System.Runtime.InteropServices.RuntimeInformation.OSArchitecture != System.Runtime.InteropServices.Architecture.X64)
                throw new InvalidOperationException("The build tools are only made for 64-bit Intel and AMD computers, so the game cannot be built on this one.");
            try { await DownloadAsync(CacheFolders().First(), progress, log, cancellationToken).ConfigureAwait(false); }
            catch (Exception error) when (error is HttpRequestException or IOException or InvalidDataException or UnauthorizedAccessException || (error is OperationCanceledException && !cancellationToken.IsCancellationRequested))
            {
                log.Line("download failed: " + error);
                throw new InvalidOperationException("The build tools could not be downloaded (" + error.Message.TrimEnd('.') + "). They need an internet connection once and about "
                    + (HostSystem.Windows ? "3" : "4") + " GB of free space in " + CacheFolders().First() + ". Then run Game setup again.", error);
            }
            return Find(pack) ?? throw new InvalidOperationException("The build tools were downloaded to " + CacheFolders().First() + " but do not work there. Delete that folder and run Game setup again.");
        }

        /// <summary>Tests of the download: only the tools in RETCOMM_TOOLCHAIN_CACHE count, not this computer's others.</summary>
        internal static bool OnlyNamedCache { get; set; }

        private static Tools? Find(string pack)
        {
            string? Variable(string name) => Environment.GetEnvironmentVariable(name) is { Length: > 0 } value ? value : null;
            if (Variable("RETCOMM_TOOLCHAIN_DIR") is { } named && Open(named) is { } tools) return tools;
            if (Open(Path.Combine(pack, "toolchain")) is { } shipped) return shipped;
            foreach (var cache in CacheFolders())
            {
                foreach (var folder in new[] { cache, Path.Combine(cache, "latest"), Path.Combine(cache, "offline") })
                    if (Open(folder) is { } known) return known;
                if (!Directory.Exists(cache)) continue;
                foreach (var folder in Directory.EnumerateDirectories(cache).Where(folder => !Path.GetFileName(folder).StartsWith('.')).OrderByDescending(folder => folder, StringComparer.Ordinal))
                    if (Open(folder) is { } other) return other;
            }
            return null;
        }

        /// <summary>Where the tools are looked for; a download goes to the first.</summary>
        private static IEnumerable<string> CacheFolders()
        {
            string? Folder(string name) => Environment.GetEnvironmentVariable(name) is { Length: > 0 } value && Path.IsPathFullyQualified(value) ? value : null;
            if (Folder("RETCOMM_TOOLCHAIN_CACHE") is { } cache) yield return cache;
            if (OnlyNamedCache) yield break;
            if (Folder("RETCOMM_DATA_HOME") is { } home) yield return Path.Combine(home, "toolchains", PackName);
            if (HostSystem.Windows && Folder("LOCALAPPDATA") is { } local) yield return Path.Combine(local, "retcomm", "toolchains", PackName);
            if (Folder("XDG_DATA_HOME") is { } data) yield return Path.Combine(data, "retcomm", "toolchains", PackName);
            yield return Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.UserProfile), ".local", "share", "retcomm", "toolchains", PackName);
        }

        /// <summary>The tools in this folder, or null when any of them is missing.</summary>
        private static Tools? Open(string folder)
        {
            string? First(params string[] names) => names.Select(name => Path.Combine(folder, name)).FirstOrDefault(File.Exists);
            var bin = Path.Combine(folder, "bin");
            var cmake = First(Path.Combine("bin", HostSystem.Program("cmake")));
            var ninja = First(Path.Combine("bin", HostSystem.Program("ninja")));
            var clang = First(Path.Combine("bin", HostSystem.Program("clang")));
            var clangxx = First(Path.Combine("bin", HostSystem.Program("clang++")));
            var python = HostSystem.Windows ? First(@"python\python.exe", @"python\bin\python.exe") : First("python/bin/python3");
            if (cmake is null || ninja is null || clang is null || clangxx is null || python is null) return null;
            var deps = Path.Combine(folder, "deps");
            var environment = new Dictionary<string, string>
            {
                ["CC"] = clang, ["CXX"] = clangxx, ["RETCOMM_TOOLCHAIN_DIR"] = folder,
                ["SDL3_DIR"] = Path.Combine(deps, "lib", "cmake", "SDL3"), ["ZLIB_ROOT"] = deps,
            };
            var arguments = new List<string>();
            if (!HostSystem.Windows)
            {
                // The Linux tools carry their own copy of the system's headers and libraries (Ubuntu 22.04's), so the
                // game builds the same on every distribution. CMake has to look there and never in the player's /usr,
                // whose newer libraries would not link.
                var sysroot = Path.Combine(folder, "sysroot");
                var lib = Path.Combine(folder, "lib");
                environment["AR"] = Path.Combine(bin, "llvm-ar");
                environment["RANLIB"] = Path.Combine(bin, "llvm-ranlib");
                environment["LDFLAGS"] = "-fuse-ld=lld --rtlib=compiler-rt";
                environment["LD_LIBRARY_PATH"] = lib + (Environment.GetEnvironmentVariable("LD_LIBRARY_PATH") is { Length: > 0 } old ? ":" + old : "");
                arguments.Add("-DCMAKE_SYSROOT=" + sysroot);
                arguments.Add("-DCMAKE_FIND_ROOT_PATH=" + sysroot + ";" + deps);
                foreach (var kind in new[] { "LIBRARY", "INCLUDE", "PACKAGE" }) arguments.Add("-DCMAKE_FIND_ROOT_PATH_MODE_" + kind + "=ONLY");
                arguments.Add("-DCMAKE_FIND_ROOT_PATH_MODE_PROGRAM=NEVER");
                arguments.Add("-DZLIB_LIBRARY=" + Path.Combine(deps, "lib", "libz.a"));
                arguments.Add("-DZLIB_INCLUDE_DIR=" + Path.Combine(deps, "include"));
            }
            return new Tools(folder, cmake, ninja, python, new[] { bin, Path.GetDirectoryName(python)! }, environment, arguments);
        }

        private static async Task DownloadAsync(string cache, Span progress, BuildLog log, CancellationToken cancellationToken)
        {
            var name = PackName + "-" + HostSystem.Package + ".zip";
            log.Section("downloading " + Releases + name + " to " + cache);
            progress.Report("Downloading the build tools (one time)…", 0);
            Directory.CreateDirectory(Path.Combine(cache, "dl"));
            var id = Guid.NewGuid().ToString("N")[..8];
            var zip = Path.Combine(cache, "dl", id + "-" + name);
            var staging = Path.Combine(cache, ".new-" + id);
            try
            {
                using (var client = new HttpClient { Timeout = Timeout.InfiniteTimeSpan })
                {
                    client.DefaultRequestHeaders.UserAgent.Add(new ProductInfoHeaderValue("FFMQCompanion", "1"));
                    using var response = await client.GetAsync(Releases + name, HttpCompletionOption.ResponseHeadersRead, cancellationToken).ConfigureAwait(false);
                    response.EnsureSuccessStatusCode();
                    var total = response.Content.Headers.ContentLength ?? 0;
                    await using var input = await response.Content.ReadAsStreamAsync(cancellationToken).ConfigureAwait(false);
                    await using var output = new FileStream(zip, FileMode.CreateNew, FileAccess.Write, FileShare.None, 1 << 20, true);
                    var buffer = new byte[1 << 20];
                    long done = 0, shown = -1;
                    while (true)
                    {
                        // A connection that goes quiet is a failure, not an endless wait.
                        using var stall = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
                        stall.CancelAfter(TimeSpan.FromSeconds(60));
                        int read;
                        try { read = await input.ReadAsync(buffer, stall.Token).ConfigureAwait(false); }
                        catch (OperationCanceledException) when (!cancellationToken.IsCancellationRequested) { throw new IOException("the download stopped"); }
                        if (read == 0) break;
                        await output.WriteAsync(buffer.AsMemory(0, read), cancellationToken).ConfigureAwait(false);
                        done += read;
                        if (done >> 22 == shown) continue;
                        shown = done >> 22;
                        progress.Report("Downloading the build tools (one time): " + (done >> 20) + (total > 0 ? " of " + (total >> 20) : "") + " MB…", total > 0 ? 0.75 * done / total : null);
                    }
                    if (total > 0 && done != total) throw new IOException("the download was cut short");
                }
                progress.Report("Unpacking the build tools…", 0.75);
                await Task.Run(() => Unpack(zip, staging, progress, cancellationToken), cancellationToken).ConfigureAwait(false);
                // Some packs hold one top folder.
                var root = staging;
                if (!Directory.Exists(Path.Combine(root, "bin")) && Directory.GetDirectories(root) is { Length: 1 } only) root = only[0];
                var latest = Path.Combine(cache, "latest");
                if (Directory.Exists(latest))
                {
                    if (Open(latest) is not null) return;   // another game's setup finished first
                    Directory.Delete(latest, true);         // incomplete: that is why this download ran
                }
                Directory.Move(root, latest);
            }
            finally
            {
                try { if (File.Exists(zip)) File.Delete(zip); } catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
                try { if (Directory.Exists(staging)) Directory.Delete(staging, true); } catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
            }
        }

        private static void Unpack(string zipPath, string target, Span progress, CancellationToken cancellationToken)
        {
            var root = Path.GetFullPath(target) + Path.DirectorySeparatorChar;
            using var zip = ZipFile.OpenRead(zipPath);
            long total = Math.Max(1, zip.Entries.Sum(entry => entry.Length)), done = 0;
            foreach (var entry in zip.Entries)
            {
                cancellationToken.ThrowIfCancellationRequested();
                var path = Path.GetFullPath(Path.Combine(root, entry.FullName.Replace('\\', '/')));
                if (!path.StartsWith(root, StringComparison.Ordinal)) throw new InvalidDataException("the archive holds an unsafe path");
                if (entry.FullName.EndsWith('/') || entry.FullName.EndsWith('\\')) { Directory.CreateDirectory(path); continue; }
                Directory.CreateDirectory(Path.GetDirectoryName(path)!);
                entry.ExtractToFile(path, true);   // keeps the archive's executable bits on Linux
                done += entry.Length;
                progress.Report("Unpacking the build tools…", 0.75 + 0.25 * done / total);
            }
        }
    }
}
