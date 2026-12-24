using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Diagnostics;
using System.Linq;
using System.Threading.Tasks;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Core.Update;

namespace RSMods.ViewModels;

/// <summary>One line of the updates list on Folders and updates.</summary>
internal sealed class ModUpdateRowViewModel
{
    private readonly ModUpdateRow _row;

    public ModUpdateRowViewModel(ModUpdateRow row, Func<ModUpdateRow, Task>? installPlugin)
    {
        _row = row;
        CanInstall = row.Package is not null && installPlugin is not null;
        InstallCommand = new AsyncRelayCommand(() => installPlugin!(row), () => CanInstall);
        OpenReleaseCommand = new RelayCommand(OpenRelease, () => HasReleasePage);
    }

    public string Name => _row.Name;

    public bool UpdateAvailable => _row.UpdateAvailable;

    /// <summary>A plugin's update RSMods installs itself, so a button takes the badge's place.</summary>
    public bool CanInstall { get; }

    public bool ShowsBadge => UpdateAvailable && !CanInstall;

    public IAsyncRelayCommand InstallCommand { get; }

    public string InstalledText => _row.Installed switch
    {
        InstalledKind.Version => _row.InstalledVersion is { } v ? ReleaseVersioning.Format(v) : "Installed",
        InstalledKind.FoundUnreadable => "Found, version not readable",
        InstalledKind.NotInstalled => "Not installed",
        _ => "Can't be detected",
    };

    public string LatestText =>
        _row.Repo is null ? "Source not set"
        : _row.CheckFailed ? "Couldn't check"
        : _row.Latest is null ? "Checking…"
        : _row.LatestVersion is { } v ? ReleaseVersioning.Format(v)
        : _row.Latest.TagName;

    public bool HasReleasePage => !string.IsNullOrEmpty(_row.Latest?.HtmlUrl);

    public IRelayCommand OpenReleaseCommand { get; }

    public string AccessibleName =>
        $"{Name}, installed: {InstalledText}, latest: {LatestText}{(UpdateAvailable ? ", update available" : string.Empty)}";

    private void OpenRelease() =>
        Process.Start(new ProcessStartInfo(_row.Latest!.HtmlUrl) { UseShellExecute = true });
}

/// <summary>
/// RSMods and its peer mods against their latest releases: the list on Folders and updates and the sidebar plaque.
/// One check per start, through the shared <see cref="ModUpdateChecker"/> so the page's release notes reuse its fetch.
/// </summary>
internal sealed partial class ModUpdatesViewModel : ObservableObject
{
    private readonly ModUpdateChecker _checker;

    public ModUpdatesViewModel(ModUpdateChecker checker) => _checker = checker;

    /// <summary>Asks GitHub again; the page that owns the check sets it.</summary>
    public IRelayCommand? RetryCommand { get; set; }

    /// <summary>Installs a plugin's update; the main window sets it, since the Plugins page does that.</summary>
    public Func<ModUpdateRow, Task>? InstallPlugin { get; set; }

    public ObservableCollection<ModUpdateRowViewModel> Rows { get; } = [];

    /// <summary>"RSMods 1.2.9" for each tracked item with a newer release; empty hides the plaque.</summary>
    public ObservableCollection<string> PlaqueLines { get; } = [];

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(PlaqueAccessibleName))]
    private bool _hasUpdates;

    [ObservableProperty]
    private bool _isLoading;

    [ObservableProperty]
    private bool _hasFailures;

    public string PlaqueAccessibleName =>
        $"Update available: {string.Join(", ", PlaqueLines)}. Open Folders and updates.";

    public async Task CheckAsync(string? rocksmithFolder, Version officialVersion)
    {
        IsLoading = true;
        try
        {
            IReadOnlyList<ModUpdateRow> rows = await _checker.CheckAsync(rocksmithFolder, officialVersion);
            Apply(rows);
        }
        finally
        {
            IsLoading = false;
        }
    }

    // Also the seam the checks use to show a list without GitHub.
    internal void Apply(IReadOnlyList<ModUpdateRow> rows)
    {
        Rows.Clear();
        foreach (ModUpdateRow row in rows)
            Rows.Add(new ModUpdateRowViewModel(row, InstallPlugin));

        PlaqueLines.Clear();
        foreach (ModUpdateRow row in ModUpdateChecker.Newer(rows))
            PlaqueLines.Add($"{row.Name} {ReleaseVersioning.Format(row.LatestVersion!)}");

        HasFailures = rows.Any(r => r.CheckFailed);
        HasUpdates = PlaqueLines.Count > 0;
        OnPropertyChanged(nameof(PlaqueAccessibleName));
    }
}
