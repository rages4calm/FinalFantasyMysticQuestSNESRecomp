using Avalonia;
using Avalonia.Controls;
using Avalonia.Headless;
using Avalonia.Threading;
using Avalonia.VisualTree;
using Companion.Launcher.Avalonia;
using Companion.Launcher.Core;
using Companion.Launcher.Input;

/// <summary>
/// Builds the Linux launcher's window and its extra windows off screen and checks what this game adds to them.
/// FFMQ_TEST_SETUP_PACK=FOLDER (an unpacked release) instead runs the real Game setup there with a made-up ROM, so a
/// computer that may never hold the real one (GitHub's) still downloads the tools, compiles, links and can start it.
/// FFMQ_TEST_SCREENSHOTS=FOLDER saves a picture of each. FFMQ_TEST_ROM_FILE makes the Run setup button appear.
/// </summary>
internal static class DesktopTests
{
    private static int failures;
    private static readonly string Scratch = Path.Combine(Path.GetTempPath(), "ffmq-desktop-tests-" + Guid.NewGuid().ToString("N")[..8]);

    private static int Main()
    {
        if (Environment.GetEnvironmentVariable("FFMQ_TEST_SETUP_PACK") is { Length: > 0 } pack)
        {
            Test("Game setup: tools, generate, configure and build, from a made-up ROM", () => SetupFromMadeUpRom(pack));
            return failures;
        }
        AppBuilder.Configure<CompanionApp>().UseSkia().WithInterFont().UseHeadless(new AvaloniaHeadlessPlatformOptions { UseHeadlessDrawing = false }).SetupWithoutStarting();
        Directory.CreateDirectory(Scratch);
        try
        {
            Test("launcher window: Run setup and Randomizer sit beside Play, on every visit", Launcher);
            Test("Randomizer window: preset, hash, pasted link, bad flags", Randomizer);
            Test("flag editor: every flag is there; ranges keep their order", Flags);
            Test("cosmetics: only what differs from the website is kept", Cosmetics);
        }
        finally { try { Directory.Delete(Scratch, true); } catch (Exception) { } }
        Console.WriteLine(failures == 0 ? "all passed" : failures + " failed");
        return failures == 0 ? 0 : 1;
    }

    private static void Test(string name, Action body)
    {
        try { body(); Console.WriteLine("ok    " + name); }
        catch (Exception error) { failures++; Console.WriteLine("FAIL  " + name + "\n      " + error); }
    }
    private static void Check(bool condition, string what) { if (!condition) throw new Exception("expected: " + what); }

    private static string Pack()
    {
        var pack = Path.Combine(Scratch, "pack");
        Directory.CreateDirectory(Path.Combine(pack, "snesrecomp"));
        File.WriteAllText(Path.Combine(pack, SetupBuild.SourceCli), "");
        File.WriteAllText(Path.Combine(pack, SetupPack.Marker), "rev 1");
        return pack;
    }

    private static T Named<T>(Visual root, string name) where T : Control =>
        root.GetVisualDescendants().OfType<T>().FirstOrDefault(control => control.Name == name) ?? throw new Exception("no " + typeof(T).Name + " named " + name);

    private static void Settle() { for (var i = 0; i < 5; i++) { Dispatcher.UIThread.RunJobs(); AvaloniaHeadlessPlatform.ForceRenderTimerTick(); } }

    private static void Picture(Window window, string name)
    {
        Settle();
        var frame = window.CaptureRenderedFrame();
        Check(frame is not null, name + " draws");
        if (Environment.GetEnvironmentVariable("FFMQ_TEST_SCREENSHOTS") is { Length: > 0 } folder) { Directory.CreateDirectory(folder); frame!.Save(Path.Combine(folder, name + ".png")); }
    }

    private static void Launcher()
    {
        var rom = Environment.GetEnvironmentVariable("FFMQ_TEST_ROM_FILE");
        var pack = Pack();
        if (rom is not null) File.WriteAllText(Path.Combine(pack, GameAdapter.RomConfigFile), rom);
        var adapter = new GameAdapter(Path.Combine(Scratch, "data"), pack);
        Extras.Connect(adapter);
        var view = new CompanionView(new LauncherController(adapter), new DesktopLaunchService(), null, new SimulatedControllerBackend());
        var window = new Window { Width = 1120, Height = 800, Content = view };
        Extras.Attach(window, view, adapter);
        window.Show();
        Picture(window, "launcher");
        for (var visit = 0; visit < 2; visit++)
        {
            Named<Button>(view, "randomizer.beside-play");
            Check(view.GetVisualDescendants().OfType<Button>().Count(b => b.Name == "randomizer.beside-play") == 1, "one Randomizer button");
            if (rom is not null) Named<Button>(view, "setup.beside-play");
            foreach (var page in view.PageIds)
            {
                view.Navigate(page); Settle();
                Check(!view.GetVisualDescendants().OfType<TextBlock>().Any(text => text.Text == "Could not open this page"), "page " + page + " opens");
                if (visit == 0) Picture(window, "launcher-" + page.Replace(':', '-'));
            }
            view.Navigate("play"); Settle();
        }
        Check(((IGameTools)adapter).Tools.Any(tool => tool.Id == "update.open"), "Update is on the Tools page");
        window.Close();
        view.Shutdown();
    }

    private static void Randomizer()
    {
        var pack = Pack();
        var window = new RandomizerWindow(() => (pack, ""));
        window.Show(); Settle();
        var seed = Named<TextBox>(window, "rando.seed"); var flags = Named<TextBox>(window, "rando.flags"); var preset = Named<ComboBox>(window, "rando.preset");
        Check(RandoLink.IsSeed(seed.Text!) && RandoLink.IsFlags(flags.Text!), "a seed and the default flags are filled in");
        Named<TextBox>(window, "rando.paste").Text = "https://www.ffmqrando.net/?s=1A2B3C4D&f=OIwwGolut0gJ"; Settle();
        Check(seed.Text == "1A2B3C4D" && flags.Text == "OIwwGolut0gJ" && (string)preset.SelectedItem! == "(custom flags)", "the pasted link fills the form");
        Check(window.GetVisualDescendants().OfType<TextBlock>().Any(text => text.Text == "NMMIOOON"), "the website's title hash");
        Picture(window, "randomizer");
        var paste = Named<TextBox>(window, "rando.paste");
        Check((string)preset.SelectedItem! == "(custom flags)", "a link's flags are custom"); preset.SelectedItem = "Oops"; Settle(); seed.Text = "1A2B3C4D"; Settle(); var typed = flags.Text;
        seed.Text = "DEADBEEF"; Settle(); Check(flags.Text != typed, "Oops flags follow the seed");
        paste.Text = "1A2B3C4D"; Settle();
        Check(seed.Text == "1A2B3C4D" && flags.Text == typed && (string)preset.SelectedItem! == "Oops", "a pasted seed picks the Oops flags");
        flags.Text = "OIwwGolut0gJ"; Settle();
        Check((string)preset.SelectedItem! == "(custom flags)", "typed flags are custom");
        flags.Text = "nope!"; Settle();
        Check(window.GetVisualDescendants().OfType<TextBlock>().Any(text => text.Text?.StartsWith("these flags are not valid") == true), "bad flags are called out");
        Check(!Named<Button>(window, "rando.play").IsEnabled, "nothing to play yet");
        window.Close();
    }

    private static void Flags()
    {
        var window = new RandoFlagsWindow(RandoGenerator.ReadFlags("OIwwGolut0gJ"));
        window.Show(); Picture(window, "flags");
        var missing = RandoOptionInfo.Flags.Where(option => typeof(FFMQLib.Flags).GetProperty(option.Property)?.CanWrite == true && !window.GetVisualDescendants().OfType<Control>().Any(control => control.Name == "rando:" + option.Property)
            && option.VisibleWhenProperty is null).Select(option => option.Property).ToList();
        Check(missing.Count == 0, "every flag has a control; missing: " + string.Join(", ", missing));
        Check(RandoGenerator.WriteFlags(window.Flags) == "OIwwGolut0gJ", "opening it changes nothing");
        var lower = Named<ComboBox>(window, "rando:EnemiesScalingLower"); var upper = Named<ComboBox>(window, "rando:EnemiesScalingUpper");
        lower.SelectedIndex = lower.ItemCount - 1; Settle();
        Check(Convert.ToInt32(window.Flags.EnemiesScalingLower) <= Convert.ToInt32(window.Flags.EnemiesScalingUpper), "the range keeps its order");
        Check(((RandoChoice)upper.SelectedItem!).Value == window.Flags.EnemiesScalingUpper.ToString(), "and the other list shows it");
        window.Close();
    }

    private static void Cosmetics()
    {
        var window = new RandoCosmeticsWindow(new Dictionary<string, string>());
        window.Show(); Picture(window, "cosmetics");
        Named<Button>(window, "cosmetics.ok").RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Button.ClickEvent)); Settle();
        Check(window.Values.Count == 0, "nothing touched, nothing changed: " + string.Join(", ", window.Values));
        window = new RandoCosmeticsWindow(new Dictionary<string, string> { ["MusicMode"] = "Mute" });
        window.Show(); Settle();
        Check(Named<ComboBox>(window, "rando:MusicMode").SelectedItem is RandoChoice { Value: "Mute" }, "a changed value shows");
        Named<Button>(window, "cosmetics.ok").RaiseEvent(new Avalonia.Interactivity.RoutedEventArgs(Button.ClickEvent)); Settle();
        Check(window.Values.Count == 1 && window.Values["MusicMode"] == "Mute", "and is kept");
    }

    /// <summary>512 KB of RTS with a valid header: nothing of the game's. Built beside the release, in build-check.</summary>
    private static void SetupFromMadeUpRom(string pack)
    {
        pack = Path.GetFullPath(pack);
        var tree = Path.Combine(pack, "build-check");
        var cfg = Path.Combine(tree, "cfg");
        Directory.CreateDirectory(cfg);
        var rom = new byte[0x80000];
        Array.Fill(rom, (byte)0x60);
        System.Text.Encoding.ASCII.GetBytes("MADE UP TEST ROM     ").CopyTo(rom, 0x7FC0);
        new byte[] { 0x20, 2, 9, 3, 1, 0x33, 0, 0xFF, 0xFF, 0, 0 }.CopyTo(rom, 0x7FD5);
        // Reset waits for interrupts forever; every interrupt returns at once.
        new byte[] { 0xCB, 0x80, 0xFD }.CopyTo(rom, 0);
        rom[0x10] = 0x40;
        for (var at = 0x7FE0; at < 0x8000; at += 2) { rom[at] = (byte)(at == 0x7FFC ? 0x00 : 0x10); rom[at + 1] = 0x80; }
        var romPath = Path.Combine(tree, "made-up.sfc");
        File.WriteAllBytes(romPath, rom);
        var crc = 0xFFFFFFFFu;
        foreach (var value in rom) { crc ^= value; for (var bit = 0; bit < 8; bit++) crc = (crc & 1) != 0 ? (crc >> 1) ^ 0xEDB88320u : crc >> 1; }
        var identity = Path.Combine(tree, "rom_identity.txt");
        File.WriteAllLines(identity, File.ReadAllLines(Path.Combine(pack, "rom_identity.txt")).Where(line => !line.StartsWith("expected_"))
            .Append("expected_crc32 = " + (~crc).ToString("x8"))
            .Append("expected_sha256 = " + Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(rom)).ToLowerInvariant()));
        // The same settings, without the checks that the real ROM's bytes are there.
        foreach (var file in Directory.GetFiles(Path.Combine(pack, "recomp")).Where(file => Path.GetExtension(file) is ".cfg" or ".toml"))
            File.WriteAllLines(Path.Combine(cfg, Path.GetFileName(file)), File.ReadAllLines(file).Where(line => !line.TrimStart().StartsWith("expect_bytes")));
        // The mods name the ROM they are for; these name this one. Enemy HP and Difficulty are on, so their code runs too.
        var mods = Path.Combine(tree, "mods", "preloaded");
        RandoBuilder.WriteMods(Path.Combine(pack, "mods", "preloaded"), mods, Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(rom)).ToLowerInvariant());
        var gameplay = Directory.GetFiles(Path.Combine(mods, "packages", "ffmq.gameplay"), "manifest.toml", SearchOption.AllDirectories).Single();
        File.WriteAllText(gameplay, System.Text.RegularExpressions.Regex.Replace(File.ReadAllText(gameplay), "(id = \"(?:difficulty|enemy_hp)\"\nname[^\\[]*?default_enabled = )false", "$1true"));
        var gen = Path.Combine(tree, "gen");
        var build = Path.Combine(tree, "build");
        var clock = System.Diagnostics.Stopwatch.StartNew();
        SetupBuild.RunAsync(pack, romPath, build, new SetupBuild.Variant(identity, cfg, gen, new[] { "-DFFMQ_ROM_IDENTITY=" + identity.Replace('\\', '/'), "-DFFMQ_GEN_DIR=" + gen.Replace('\\', '/'), "-DFFMQ_MOD_CATALOG=" + mods.Replace('\\', '/') }),
            null, CancellationToken.None).GetAwaiter().GetResult();
        Console.WriteLine($"      {clock.Elapsed.TotalSeconds:0}s: {Path.Combine(build, GameProcess.ExeName)}");
        Check(Directory.Exists(Path.Combine(build, "mods", "preloaded", "packages")) && File.Exists(Path.Combine(build, SetupPack.Marker)), "its files are beside it");
    }
}
