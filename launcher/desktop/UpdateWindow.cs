using Avalonia;
using Avalonia.Controls;
using Avalonia.Media;

/// <summary>Check, show what's new, then update this folder in place. Nothing installs until the player presses Update.</summary>
internal sealed class UpdateWindow : Window
{
    private readonly string install;
    private readonly TextBlock summary = Ui.Words("Checking GitHub for a newer build…", 15, null, true), notes = Ui.Words(""), status = Ui.Words("", 13, Ui.Muted);
    private readonly ProgressBar progress = new() { Minimum = 0, Maximum = 1, IsVisible = false, Height = 10 };
    private readonly Button update, again, cancel;
    private CancellationTokenSource? operation;
    private UpdateCheck? result;

    /// <summary>The updated launcher to start, once an update went in.</summary>
    public string? Installed { get; private set; }

    public UpdateWindow(string install)
    {
        this.install = install;
        Ui.Style(this, "Final Fantasy Mystic Quest · Update", 760, 620);
        update = Ui.Button("Update", "update.install", () => _ = UpdateAsync(), true);
        again = Ui.Button("Check again", "update.check", () => _ = CheckAsync());
        cancel = Ui.Button("Cancel", "update.cancel", () => operation?.Cancel());
        var onStart = new CheckBox { Content = "Check for updates when the launcher starts", IsChecked = UpdateService.ReadCheckOnStart(install) };
        onStart.IsCheckedChanged += (_, _) => { try { UpdateService.WriteCheckOnStart(install, onStart.IsChecked == true); } catch (Exception error) { Say("Could not save that choice: " + error.Message, true); } };
        var bottom = new StackPanel { Spacing = 10, Margin = new Thickness(0, 14, 0, 0), Children = { progress, status, onStart, Ui.Row(update, again, cancel, Ui.Button("Close", "update.close", Close)) } };
        var top = new StackPanel { Spacing = 6, Margin = new Thickness(0, 0, 0, 14), Children = { Ui.Words("Updates", 26, Ui.Accent, true), Ui.Words("This build: " + (UpdateService.CurrentVersion(install)?.ToString() ?? "unknown") + " · " + install, 13, Ui.Muted), summary } };
        DockPanel.SetDock(top, Dock.Top); DockPanel.SetDock(bottom, Dock.Bottom);
        Content = new DockPanel { Margin = new Thickness(26, 22), Children = { top, bottom, new Border { Background = Ui.Surface, Child = new ScrollViewer { Content = notes, Padding = new Thickness(16) } } } };
        Buttons();
        Opened += async (_, _) => await CheckAsync();
        Closing += (_, args) => { if (operation is null) return; args.Cancel = true; operation.Cancel(); Say("Cancelling safely…"); };
    }

    private void Say(string text, bool bad = false) { status.Text = text; status.Foreground = bad ? Ui.Bad : Ui.Muted; }
    private void Buttons()
    {
        var idle = operation is null;
        update.IsEnabled = idle && result?.IsNewer == true && Installed is null;
        again.IsEnabled = idle && Installed is null; cancel.IsEnabled = !idle; progress.IsVisible = !idle;
    }
    private static string Megabytes(long bytes) => (bytes / 1048576.0).ToString("0.0") + " MB";

    private async Task RunAsync(Func<CancellationToken, Task> work)
    {
        if (operation is not null) return;
        operation = new(); Buttons();
        try { await work(operation.Token); }
        catch (OperationCanceledException) { Say("Cancelled. Nothing was changed; this build is exactly as it was."); }
        catch (UpdateException error) { Say(error.Message, true); }
        catch (Exception error) { Say("The update stopped: " + error.Message, true); }
        finally { operation.Dispose(); operation = null; progress.IsIndeterminate = false; Buttons(); }
    }

    private Task CheckAsync() => RunAsync(async token =>
    {
        progress.IsIndeterminate = true; summary.Text = "Checking GitHub for a newer build…"; summary.Foreground = Ui.Muted;
        result = await UpdateService.CheckAsync(install, null, token);
        notes.Text = result.Latest?.Notes ?? "";
        if (result.Latest is not { } latest) summary.Text = "No downloadable build was found.";
        else if (result.IsNewer) { summary.Text = "Update available: " + latest.Version + " · " + Megabytes(latest.Zip.Size) + " download. Your saves and settings stay where they are."; summary.Foreground = Ui.Good; }
        else { summary.Text = "You have the latest build (" + result.Current + ")."; summary.Foreground = Ui.Text; }
        Say(result.IsNewer ? "Read what's new, then press Update. The launcher restarts when it is done." : "Nothing to do. You can close this window.");
    });

    private async Task UpdateAsync()
    {
        if (result?.Latest is not { } latest || !result.IsNewer) return;
        if (UpdateService.IsGameRunning(install)) { Say("Close the game first. It must not be running while it is updated.", true); return; }
        await RunAsync(async token =>
        {
            progress.Value = 0;
            var report = new Progress<UpdateProgress>(value =>
            {
                if (operation is null) return;
                progress.Value = value.Total > 0 ? Math.Clamp((double)value.Done / value.Total, 0, 1) : 0;
                Say(value.Phase == "Downloading" ? "Downloading and verifying · " + Megabytes(value.Done) + " of " + Megabytes(value.Total) : value.Phase + "…");
            });
            var installed = await UpdateService.DownloadAndInstallAsync(install, latest, report, cancel: token);
            Installed = Path.Combine(installed.NewDirectory, UpdateService.LauncherName);
        });
        if (Installed is null) return;
        summary.Text = "Update installed."; Say("Restarting the launcher…");
        await Task.Delay(900);
        Close();
    }
}
