#nullable enable
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Diagnostics;
using System.IO;
using System.Threading;
using System.Threading.Tasks;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Core;
using RSMods.Core.Settings;
using RSMods.Core.Update;
using RSMods.Services;
using RSMods.Util;

namespace RSMods.ViewModels;

/// <summary>
/// The plugins in the game's RSMods\Plugins folder, each with its switch, and where a package is installed, from a file
/// picked or dropped here or from the release that updates a plugin. The game loads only the ones switched on, so this
/// page is where the player consents to running one, seeing first whether the team reviewed it.
/// </summary>
internal sealed partial class PluginsPageViewModel(
    SettingsService settings, IDialogService dialogs, IManifestService manifest, IAppEnvironment environment,
    ModUpdateChecker checker, PluginDownloader downloader, ModUpdatesViewModel updatesList)
    : ObservableObject
{
    // Every install unpacks into the same staging folder, so they take turns.
    private readonly SemaphoreSlim _installing = new(1, 1);

    public ObservableCollection<PluginRowViewModel> Plugins { get; } = [];

    public IReadOnlyList<string> Problems => manifest.PluginProblems;

    public bool HasProblems => Problems.Count > 0;

    /// <summary>What closing RSMods asks before it may close; false keeps it open. Set by the main window.</summary>
    public Func<Task<bool>>? ConfirmClose { get; set; }

    [ObservableProperty]
    private bool _hasPlugins;

    /// <summary>The other pages still show the plugins' settings from when RSMods started.</summary>
    [ObservableProperty]
    private bool _needsRestart;

    /// <summary>Empty until the Rocksmith folder is known; nothing can be installed before that.</summary>
    [ObservableProperty]
    [NotifyCanExecuteChangedFor(nameof(InstallCommand))]
    private string _pluginsFolder = string.Empty;

    /// <summary>After a change: when it takes effect, or why it couldn't be saved.</summary>
    [ObservableProperty]
    private string? _statusMessage;

    /// <summary>Lists the folder again on every visit, so a plugin copied in shows without a restart.</summary>
    public async Task InitializeAsync()
    {
        string gameFolder = GenUtil.GetRSDirectory();
        var ini = RsModsSettings.Ini;
        PluginsFolder = string.IsNullOrEmpty(gameFolder) ? string.Empty : PluginCatalog.PluginsFolder(gameFolder);
        if (string.IsNullOrEmpty(gameFolder) || ini is null)
            return;

        // Hashing reads every DLL, so it stays off the UI thread.
        var installed = await Task.Run(() => PluginCatalog.List(gameFolder, ini));

        Plugins.Clear();
        foreach (var plugin in installed)
            Plugins.Add(new PluginRowViewModel(plugin, SwitchAsync, RetryAsync, RemoveAsync, UpdateAsync));
        HasPlugins = Plugins.Count > 0;
        await CheckRestartAsync();

        // Not awaited: the page shows without waiting for GitHub.
        _ = OfferUpdatesAsync(gameFolder, [.. Plugins]);
    }

    private async Task CheckRestartAsync()
    {
        string gameFolder = GenUtil.GetRSDirectory();
        NeedsRestart = await Task.Run(() => manifest.PluginSettingsChanged(gameFolder));
    }

    [RelayCommand]
    private async Task RestartAsync()
    {
        // A restart doesn't wait for anything, so an install has to be finished first.
        await _installing.WaitAsync();
        try
        {
            if (ConfirmClose is null || await ConfirmClose())
                environment.RequestRestart();
        }
        finally
        {
            _installing.Release();
        }
    }

    private async Task OfferUpdatesAsync(string gameFolder, IReadOnlyList<PluginRowViewModel> rows)
    {
        IReadOnlyList<ModUpdateRow> found = await Task.Run(() => checker.CheckPluginsAsync(gameFolder));
        foreach (PluginRowViewModel row in rows)
            row.Update = found.FirstOrDefault(update => update.PluginId == row.Id && update.Package is not null);
    }

    public bool CanInstall => PluginsFolder.Length > 0;

    [RelayCommand(CanExecute = nameof(CanInstall))]
    private async Task InstallAsync()
    {
        var files = await dialogs.PickFilesAsync("Install a plugin", "RSMods plugin", PluginPackage.FilePatterns, allowMultiple: false);
        if (files.Count > 0)
            await InstallFileAsync(files[0]);
    }

    /// <summary>Installs the package the player picked or dropped on the page.</summary>
    public Task InstallFileAsync(string path) => TryInstallAsync(() => InstallAsync(path), "Install a plugin");

    /// <summary>Downloads the package of a plugin's newer release and installs it over the build the player has.</summary>
    public Task UpdateAsync(ModUpdateRow update) =>
        TryInstallAsync(() => DownloadAndInstallAsync(update), "Update plugin");

    private async Task DownloadAndInstallAsync(ModUpdateRow update)
    {
        string path = Path.Combine(Path.GetTempPath(), $"{Guid.NewGuid():N}.rsmod");
        try
        {
            StatusMessage = $"Downloading {update.PluginId} {ReleaseVersioning.Format(update.LatestVersion!)}…";
            await downloader.DownloadAsync(update.Package!, path);
            StatusMessage = null;

            await InstallAsync(path, update.PluginId);
        }
        finally
        {
            File.Delete(path);
        }
    }

    private async Task TryInstallAsync(Func<Task> install, string title)
    {
        await _installing.WaitAsync();
        try
        {
            await install();
        }
        catch (PluginPackageException ex)
        {
            StatusMessage = null;
            await dialogs.ShowErrorAsync(ex.Message, title);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            StatusMessage = null;
            await dialogs.ShowErrorAsync($"The plugin couldn't be installed. If Rocksmith is running, close it and try again.\n\n{ex.Message}", title);
        }
        finally
        {
            _installing.Release();
        }
    }

    private async Task InstallAsync(string path, string? expectedId = null)
    {
        string gameFolder = GenUtil.GetRSDirectory();
        using var package = await Task.Run(() => PluginPackage.Open(path, gameFolder, RsModsSettings.Ini, expectedId));

        InstalledPlugin plugin = package.Plugin;
        if (package.NeedsConsent && !await ConfirmUnverifiedAsync(plugin.Id, $"{plugin.Id} is switched on, so Rocksmith loads this build from its next start. Install it?"))
            return;

        await Task.Run(package.Install);
        await InitializeAsync();

        string installed = plugin.Version is null ? $"{plugin.Id} is installed" : $"{plugin.Id} {plugin.Version} is installed";
        StatusMessage = plugin.Enabled
            ? $"{installed} and loads the next time Rocksmith starts."
            : $"{installed}. Switch it on to use it.";

        // The updates list and the sidebar still show the build it replaced. The releases themselves aren't asked for again.
        await updatesList.CheckAsync(gameFolder, AppVersion.Numeric);
    }

    private async Task RetryAsync(PluginRowViewModel row)
    {
        if (await ForgetCrashAsync(row))
            StatusMessage = $"{row.Id} loads the next time Rocksmith starts.";
    }

    private async Task<bool> ForgetCrashAsync(PluginRowViewModel row)
    {
        try
        {
            PluginRunRecord.Forget(GenUtil.GetRSDirectory(), row.Id);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            StatusMessage = $"{row.Id} is still left out: {ex.Message}";
            return false;
        }

        await InitializeAsync();
        return true;
    }

    private async Task RemoveAsync(PluginRowViewModel row)
    {
        bool confirmed = await dialogs.ShowConfirmAsync(
            $"This deletes {row.Id} and anything it saved in its own folder. It can't be undone.\n\nRemove {row.Id}?",
            "Remove plugin");
        if (!confirmed)
            return;

        // Switched off first, so a copy installed later asks again.
        if (row.Enabled && !await SwitchAsync(row, false))
            return;

        try
        {
            string gameFolder = GenUtil.GetRSDirectory();
            await Task.Run(() => PluginCatalog.Remove(gameFolder, row.Id));
            StatusMessage = $"{row.Id} is removed.";
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            await dialogs.ShowErrorAsync($"{row.Id} couldn't be removed. If Rocksmith is running, close it and try again.\n\n{ex.Message}", "Remove plugin");
        }

        await InitializeAsync();
    }

    // False when the switch stays as it was: the player declined, or the change couldn't be saved.
    private async Task<bool> SwitchAsync(PluginRowViewModel row, bool on)
    {
        if (on && !row.Verified && !await ConfirmUnverifiedAsync(row.Id, $"Switch {row.Id} on?"))
            return false;

        var ini = RsModsSettings.Ini;
        PluginCatalog.SetEnabled(ini, row.Id, on);
        try
        {
            await settings.SaveAsync();
        }
        catch (Exception ex)
        {
            PluginCatalog.SetEnabled(ini, row.Id, !on);
            StatusMessage = $"Couldn't save: {ex.Message}";
            return false;
        }

        await CheckRestartAsync();

        // Switching it on again is asking for another try.
        if (on && row.HasCrashed && !await ForgetCrashAsync(row))
            return true;

        StatusMessage = on
            ? $"{row.Id} loads the next time Rocksmith starts."
            : $"{row.Id} stays out of Rocksmith from its next start.";
        return true;
    }

    private Task<bool> ConfirmUnverifiedAsync(string id, string question) => dialogs.ShowConfirmAsync(
        $"The RSMods team hasn't reviewed this build of {id}. A plugin runs inside Rocksmith with the same access to "
        + "your computer as RSMods itself, so only use it if you trust where it came from.\n\n"
        + question,
        "Unverified plugin");
}

internal sealed partial class PluginRowViewModel : ObservableObject
{
    private readonly Func<PluginRowViewModel, bool, Task<bool>> _switch;
    private readonly Func<PluginRowViewModel, Task> _retry;
    private readonly Func<PluginRowViewModel, Task> _remove;
    private readonly Func<ModUpdateRow, Task> _install;
    private bool _reverting;

    public PluginRowViewModel(InstalledPlugin plugin, Func<PluginRowViewModel, bool, Task<bool>> switchAsync,
        Func<PluginRowViewModel, Task> retryAsync, Func<PluginRowViewModel, Task> removeAsync, Func<ModUpdateRow, Task> updateAsync)
    {
        Plugin = plugin;
        _switch = switchAsync;
        _retry = retryAsync;
        _remove = removeAsync;
        _install = updateAsync;
        _enabled = plugin.Enabled;
    }

    public InstalledPlugin Plugin { get; }

    public string Id => Plugin.Id;

    public bool Verified => Plugin.Verified;

    public string Details => (Plugin.Version, Plugin.Author) switch
    {
        (null, null) => "No version information",
        (string version, null) => $"Version {version}",
        (null, string author) => $"By {author}",
        (string version, string author) => $"Version {version} · by {author}",
    };

    public bool NeedsNewerRsMods => Plugin.MissingInterfaces.Count > 0;

    public string NeedsNewerText => $"Needs a newer RSMods: this one doesn't have {string.Join(", ", Plugin.MissingInterfaces)}.";

    public bool HasCrashed => Plugin.StoppedWhile != PluginStage.None;

    public string CrashText => $"Rocksmith stopped while this plugin was {PluginRunRecord.Describe(Plugin.StoppedWhile)}"
        + (Enabled ? ", so it is left out until you try it again or install another build." : ". Switch it on to try it again.");

    // Switched off, the switch itself is the way to try it again.
    public bool CanRetry => HasCrashed && Enabled;

    // The game won't load it, so it can only be switched off.
    public bool CanSwitch => !NeedsNewerRsMods || Enabled;

    // The start of the hash is enough to tell two builds apart when reporting a problem.
    public string HashText => $"SHA-256 {Plugin.Sha256[..16]}…";

    /// <summary>The newer release, once GitHub has answered; null without one that has a package to install.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(HasUpdate), nameof(UpdateText))]
    private ModUpdateRow? _update;

    public bool HasUpdate => Update is not null;

    public string UpdateText => Update?.LatestVersion is { } version ? $"Update to {ReleaseVersioning.Format(version)}" : string.Empty;

    [RelayCommand]
    private Task InstallUpdateAsync() => Update is null ? Task.CompletedTask : _install(Update);

    public bool HasHelp => Plugin.HelpUrl is not null;

    [RelayCommand]
    private void GetHelp() => Process.Start(new ProcessStartInfo(Plugin.HelpUrl!) { UseShellExecute = true });

    [RelayCommand]
    private Task RetryAsync() => _retry(this);

    [RelayCommand]
    private Task RemoveAsync() => _remove(this);

    [ObservableProperty]
    private bool _enabled;

    partial void OnEnabledChanged(bool value)
    {
        OnPropertyChanged(nameof(CanSwitch));
        OnPropertyChanged(nameof(CanRetry));
        OnPropertyChanged(nameof(CrashText));
        if (!_reverting)
            _ = ApplyAsync(value);
    }

    private async Task ApplyAsync(bool on)
    {
        if (await _switch(this, on))
            return;

        _reverting = true;
        Enabled = !on;
        _reverting = false;
    }
}
