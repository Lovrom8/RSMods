#nullable enable
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Threading.Tasks;
using CommunityToolkit.Mvvm.ComponentModel;
using RSMods.Core;
using RSMods.Core.Settings;
using RSMods.Services;
using RSMods.Util;

namespace RSMods.ViewModels;

/// <summary>
/// The plugins in the game's RSMods\Plugins folder, each with its switch. The game loads only the ones switched on,
/// so this page is where the player consents to running one, seeing first whether the team reviewed it.
/// </summary>
internal sealed partial class PluginsPageViewModel(SettingsService settings, IDialogService dialogs, IManifestService manifest)
    : ObservableObject
{
    public ObservableCollection<PluginRowViewModel> Plugins { get; } = [];

    public IReadOnlyList<string> Problems => manifest.PluginProblems;

    public bool HasProblems => Problems.Count > 0;

    [ObservableProperty]
    private bool _hasPlugins;

    [ObservableProperty]
    private string _pluginsFolder = string.Empty;

    /// <summary>After a switch: when it takes effect, or why it couldn't be saved.</summary>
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
            Plugins.Add(new PluginRowViewModel(plugin, SwitchAsync));
        HasPlugins = Plugins.Count > 0;
    }

    // False when the switch stays as it was: the player declined, or the change couldn't be saved.
    private async Task<bool> SwitchAsync(PluginRowViewModel row, bool on)
    {
        if (on && !row.Verified && !await ConfirmUnverifiedAsync(row.Id))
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

        StatusMessage = on
            ? $"{row.Id} loads the next time Rocksmith starts. Its settings show after RSMods restarts."
            : $"{row.Id} stays out of Rocksmith from its next start.";
        return true;
    }

    private Task<bool> ConfirmUnverifiedAsync(string id) => dialogs.ShowConfirmAsync(
        $"The RSMods team hasn't reviewed this build of {id}. A plugin runs inside Rocksmith with the same access to "
        + "your computer as RSMods itself, so only switch it on if you trust where it came from.\n\n"
        + $"Switch {id} on?",
        "Unverified plugin");
}

internal sealed partial class PluginRowViewModel : ObservableObject
{
    private readonly Func<PluginRowViewModel, bool, Task<bool>> _switch;
    private bool _reverting;

    public PluginRowViewModel(InstalledPlugin plugin, Func<PluginRowViewModel, bool, Task<bool>> switchAsync)
    {
        Plugin = plugin;
        _switch = switchAsync;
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

    // The game won't load it, so it can only be switched off.
    public bool CanSwitch => !NeedsNewerRsMods || Enabled;

    // The start of the hash is enough to tell two builds apart when reporting a problem.
    public string HashText => $"SHA-256 {Plugin.Sha256[..16]}…";

    [ObservableProperty]
    private bool _enabled;

    partial void OnEnabledChanged(bool value)
    {
        OnPropertyChanged(nameof(CanSwitch));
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
