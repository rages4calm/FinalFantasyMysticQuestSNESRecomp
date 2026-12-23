using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;

/// <summary>
/// What differs between the two systems the launcher runs on: Windows (WinForms window, this folder's project) and Linux
/// (Avalonia window, desktop\). Everything else is shared.
/// </summary>
public static class HostSystem
{
    public static bool Windows { get; } = OperatingSystem.IsWindows();

    /// <summary>True in a release: the launcher is one program file with everything inside.</summary>
    public static bool OneFile { get; } = !File.Exists(Path.Combine(AppContext.BaseDirectory, typeof(HostSystem).Assembly.GetName().Name + ".deps.json"));

    /// <summary>A program's file name on this system.</summary>
    public static string Program(string name) => Windows ? name + ".exe" : name;

    /// <summary>How paths compare: Windows ignores case, Linux does not.</summary>
    public static StringComparison Paths => Windows ? StringComparison.OrdinalIgnoreCase : StringComparison.Ordinal;

    /// <summary>What release packages for this system are called: finalfantasymysticquest-&lt;version&gt;-&lt;this&gt;.zip.</summary>
    public static string Package => Windows ? "windows-x64" : "linux-x64";

    /// <summary>A short folder to suggest when this one's path is a problem.</summary>
    public static string ShortFolder => Windows ? "C:\\Games\\FFMQ" : "~/Games/FFMQ";

    /// <summary>
    /// Whether any process runs exactly this program, so another copy of the game is not mistaken for this one. On
    /// Windows the image path is read with the least access it offers; a process that cannot be opened at all (another
    /// account's, protected) counts as running, to stay safe. On Linux another user's process cannot be ours.
    /// </summary>
    public static bool IsRunning(string executable)
    {
        var expected = Path.GetFullPath(executable);
        return Windows ? RunsOnWindows(expected) : RunsOnLinux(expected);
    }

    private static bool RunsOnLinux(string expected)
    {
        foreach (var process in Process.GetProcesses())
            using (process)
            {
                try
                {
                    // A program replaced while it runs reads as "<path> (deleted)".
                    if (new FileInfo($"/proc/{process.Id}/exe").LinkTarget is { } image && (image == expected || image == expected + " (deleted)")) return true;
                }
                catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
            }
        return false;
    }

    [DllImport("kernel32.dll", SetLastError = true)] private static extern IntPtr OpenProcess(uint access, bool inherit, int pid);
    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)] private static extern bool QueryFullProcessImageNameW(IntPtr process, int flags, StringBuilder name, ref int size);
    [DllImport("kernel32.dll")] private static extern bool GetExitCodeProcess(IntPtr process, out uint code);
    [DllImport("kernel32.dll")] private static extern bool CloseHandle(IntPtr handle);

    private static bool RunsOnWindows(string expected)
    {
        foreach (var process in Process.GetProcessesByName(Path.GetFileNameWithoutExtension(expected)))
            using (process)
            {
                var handle = OpenProcess(0x1000, false, process.Id);    // PROCESS_QUERY_LIMITED_INFORMATION
                if (handle == IntPtr.Zero)
                {
                    if (Marshal.GetLastWin32Error() == 87) continue;    // ERROR_INVALID_PARAMETER: already gone
                    return true;
                }
                try
                {
                    var name = new StringBuilder(32768);
                    var size = name.Capacity;
                    if (QueryFullProcessImageNameW(handle, 0, name, ref size))
                    {
                        if (string.Equals(Path.GetFullPath(name.ToString()), expected, StringComparison.OrdinalIgnoreCase)) return true;
                    }
                    else if (!(GetExitCodeProcess(handle, out var code) && code != 259)) return true;   // still active and unreadable
                }
                finally { CloseHandle(handle); }
            }
        return false;
    }

    /// <summary>Opens a file, folder or web page with the player's own program for it.</summary>
    public static void Open(string target) => Process.Start(new ProcessStartInfo { FileName = target, UseShellExecute = true })?.Dispose();

    // ---------------------------------------------------------------- set by the window that hosts the adapter

    /// <summary>Asks the player for music pack files; null when they cancelled. The argument is the owner window.</summary>
    public static Func<object?, Task<IReadOnlyList<string>?>>? PickMusic { get; set; }
    /// <summary>Opens the Randomizer window: the owner window, and the game folder and ROM as they are now.</summary>
    public static Action<object?, Func<(string Folder, string Rom)>>? OpenRandomizer { get; set; }
    /// <summary>Checks for an update and installs it. Null where the window has its own Update button (Windows).</summary>
    public static Func<object?, Task>? OpenUpdate { get; set; }
}
