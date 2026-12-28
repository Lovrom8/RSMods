using System;
using System.Diagnostics;
using System.IO;
using System.Reflection;
using System.Threading.Tasks;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RS2014_Mod_Installer.Core;
using RSMods.Core;
using RSMods.Core.Update;
using RSMods.Data;
using RSMods.Services;
using RSMods.Util;

namespace RSMods.ViewModels;

/// <summary>
/// The default landing page: startup status, the resolved Rocksmith install and save folders,
/// and the latest GitHub release notes.
/// </summary>
internal sealed partial class StatusViewModel : ObservableObject
{
    private readonly IDialogService _dialogs;
    private readonly ModUpdateChecker _checker;
    private readonly IAppEnvironment _environment;
    private readonly AutoSaveService _autoSave;
    private int _buildTicket;

    public StatusViewModel(IDialogService dialogs, ModUpdateChecker checker, ModUpdatesViewModel updates, IAppEnvironment environment, AutoSaveService autoSave)
    {
        _dialogs = dialogs;
        _checker = checker;
        Updates = updates;
        Updates.RetryCommand = RetryReleaseCommand;
        _environment = environment;
        _autoSave = autoSave;

        CurrentVersion = AppVersion.Numeric.ToString();
    }

    /// <summary>RSMods and its peer mods against their latest releases.</summary>
    public ModUpdatesViewModel Updates { get; }

    // The installed DLL decides which releases to check, so the fetch waits for the folder startup resolves.
    // Fetched once; failures degrade to a quiet retry link rather than blocking the page.
    partial void OnRocksmithFolderChanged(string? value)
    {
        _ = RefreshBuildBadgeAsync(value);
        _ = LoadLatestReleaseAsync();
    }

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(HasBuildBadge))]
    private GameBuildBadge? _buildBadge;

    public bool HasBuildBadge => BuildBadge is not null;

    private async Task RefreshBuildBadgeAsync(string? folder)
    {
        int ticket = ++_buildTicket;
        if (string.IsNullOrWhiteSpace(folder))
        {
            BuildBadge = null;
            return;
        }

        GameBuildBadge badge = await Task.Run(() =>
        {
            try
            {
                return GameBuildPresentation.Describe(GameBuilds.IdentifyInfo(folder));
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                return GameBuildPresentation.Describe(new GameBuildInfo
                {
                    Build = GameBuild.Unknown,
                    Name = "Unknown build",
                    Status = GameBuildStatus.Unknown,
                    Guidance = "Could not read Rocksmith2014.exe to identify the game build."
                });
            }
        });

        if (ticket == _buildTicket)
            BuildBadge = badge;
    }

    [ObservableProperty]
    private string _statusMessage = "Resolving your Rocksmith 2014 install…";

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(DebugLogEnabled), nameof(HasRocksmithFolder))]
    private string? _rocksmithFolder;

    public bool HasRocksmithFolder => !string.IsNullOrEmpty(RocksmithFolder);

    /// <summary>RSMods_debug.txt in the Rocksmith folder; the game logs to it from its next start.</summary>
    public bool DebugLogEnabled
    {
        get => HasRocksmithFolder && DebugLogFile.IsEnabled(RocksmithFolder!);
        set
        {
            if (!HasRocksmithFolder || value == DebugLogEnabled)
                return;
            try
            {
                DebugLogFile.SetEnabled(RocksmithFolder!, value);
                StatusMessage = value
                    ? "Debug log on. Rocksmith writes RSMods_debug.txt from its next start."
                    : "Debug log off.";
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                // Deleting fails while the game still has the log open.
                StatusMessage = $"Could not change the debug log: {ex.Message}";
            }
            OnPropertyChanged();
        }
    }

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(SavePathDisplay))]
    private string? _savePath;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(SavePathDisplay))]
    private bool _savePathAvailable;

    [ObservableProperty]
    [NotifyCanExecuteChangedFor(nameof(SetSavePathCommand), nameof(SetRocksmithFolderCommand))]
    private bool _isReady;

    public string SavePathDisplay => SavePathAvailable ? SavePath! : "No save folder set. Profile Edits stays disabled until one is selected.";

    // ---- Latest release ----

    [ObservableProperty]
    private bool _isLoadingRelease;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(IsUpToDate))]
    private bool _hasRelease;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(IsUpToDate))]
    private bool _updateAvailable;

    /// <summary>The installed build's version, e.g. "1.2.8.4", or a custom build's own release version.</summary>
    [ObservableProperty]
    private string? _currentVersion;

    /// <summary>True once the release is known and it is not newer than the installed build.</summary>
    public bool IsUpToDate => HasRelease && !UpdateAvailable;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(HasReleaseError))]
    private string? _releaseError;

    public bool HasReleaseError => !string.IsNullOrEmpty(ReleaseError);

    /// <summary>Set instead of a release when the installed custom build names no releases to check.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(HasNoReleaseSource))]
    private string? _noReleaseSource;

    public bool HasNoReleaseSource => !string.IsNullOrEmpty(NoReleaseSource);

    [ObservableProperty]
    private string? _releaseTitle;

    [ObservableProperty]
    private string? _releaseVersion;

    [ObservableProperty]
    private string? _releasePublished;

    [ObservableProperty]
    private string? _releaseNotes;

    [ObservableProperty]
    [NotifyCanExecuteChangedFor(nameof(OpenReleaseCommand))]
    private string? _releaseUrl;

    /// <summary>
    /// Points RSMods at a different Rocksmith install. Every screen has already loaded its settings from the current
    /// one, so the app restarts to load the new one's, after writing any change still waiting to save.
    /// </summary>
    [RelayCommand(CanExecute = nameof(IsReady))]
    private async Task SetRocksmithFolderAsync()
    {
        string? picked = await RSLocationResolver.ChooseRSFolderAsync(_dialogs);
        if (picked is null || string.Equals(picked, RocksmithFolder, StringComparison.OrdinalIgnoreCase))
        {
            StatusMessage = "Rocksmith folder unchanged.";
            return;
        }

        bool restart = await _dialogs.ShowChoiceAsync(
            $"RSMods will restart to load your settings from\n{picked}",
            "Change Rocksmith folder",
            "Restart",
            "Cancel");
        if (!restart)
        {
            StatusMessage = "Rocksmith folder unchanged.";
            return;
        }

        // Pending changes belong to the current folder, so they're written there before it's switched.
        if (!await _autoSave.FlushAllAsync())
        {
            StatusMessage = "Rocksmith folder unchanged.";
            await _dialogs.ShowErrorAsync(
                $"Some settings couldn't be saved, so the Rocksmith folder wasn't changed:\n{_autoSave.LastError?.Message}",
                "Change Rocksmith folder");
            return;
        }

        Constants.RSFolder = picked;
        Constants.SaveBaseSettings();

        StatusMessage = "Restarting…";
        _environment.RequestRestart();
    }

    [RelayCommand(CanExecute = nameof(IsReady))]
    private async Task SetSavePathAsync()
    {
        string? picked = await RSLocationResolver.ChangeSaveFolderAsync(_dialogs);
        if (picked is null)
        {
            StatusMessage = "Save folder unchanged.";
            return;
        }

        ShowSaveFolder(picked);
        StatusMessage = "Save folder updated.";
    }

    /// <summary>Switches to a save folder found without asking, such as the one the game made on its first run.</summary>
    public void UseDetectedSaveFolder(string folder)
    {
        ShowSaveFolder(RSLocationResolver.UseSaveFolder(folder));
        StatusMessage = "Save folder found.";
    }

    private void ShowSaveFolder(string folder)
    {
        // Setting SavePath has the main window drop the old account's profiles and back up the new folder's
        // before profile edits unlock again. Available first: that backup is skipped while no save folder is available.
        SavePathAvailable = true;
        SavePath = folder;
        Constants.SaveBaseSettings();
    }

    // Retry asks GitHub again instead of reusing the failed answer.
    [RelayCommand]
    private Task RetryReleaseAsync()
    {
        _checker.Reset();
        return LoadLatestReleaseAsync();
    }

    private async Task LoadLatestReleaseAsync()
    {
        if (IsLoadingRelease)
            return;

        // The updates list and this page's release notes share one fetch per repo.
        Task updatesCheck = Updates.CheckAsync(RocksmithFolder, AppVersion.Numeric);
        try
        {
            await LoadReleaseNotesAsync();
        }
        finally
        {
            await updatesCheck;
        }
    }

    private async Task LoadReleaseNotesAsync()
    {
        // A custom build is updated from its own releases, or from none: an official release would drop its mods.
        ReleaseSource? source = InstalledBuild.Releases(RocksmithFolder, AppVersion.Numeric);
        if (source is null)
        {
            HasRelease = false;
            NoReleaseSource = "This is a custom RSMods build that names no release page, so RSMods can't check it for updates. Get updates from whoever made the build.";
            return;
        }

        CurrentVersion = source.Version.ToString();

        IsLoadingRelease = true;
        ReleaseError = null;
        try
        {
            ReleaseInfo release = await _checker.GetReleaseAsync(source.Repo);

            ReleaseTitle = release.Title;
            ReleaseVersion = release.TagName;
            ReleasePublished = release.PublishedAt?.ToLocalTime().ToString("d MMM yyyy");
            ReleaseNotes = release.Notes;
            ReleaseUrl = release.HtmlUrl;
            HasRelease = true;

            // The badge shows only when the published release is strictly newer than the installed build; if the
            // tag has no parseable version we stay quiet rather than nagging.
            UpdateAvailable =
                ReleaseVersioning.TryExtractVersion(release.TagName, out Version latest)
                && ReleaseVersioning.IsNewer(latest, source.Version);
        }
        catch (Exception)
        {
            // Offline, rate-limited, or a schema change: keep the page usable, offer a retry.
            HasRelease = false;
            ReleaseError = "Couldn't reach GitHub to load the latest release.";
        }
        finally
        {
            IsLoadingRelease = false;
        }
    }

    private bool CanOpenRelease => !string.IsNullOrEmpty(ReleaseUrl);

    [RelayCommand(CanExecute = nameof(CanOpenRelease))]
    private void OpenRelease() =>
        Process.Start(new ProcessStartInfo(ReleaseUrl!) { UseShellExecute = true });
}
