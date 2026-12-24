using System;
using System.ComponentModel;
using System.Threading.Tasks;
using Avalonia;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Core;
using RSMods.Core.Settings;
using RSMods.Core.Update;
using RSMods.Core.Util;
using RSMods.Services;

namespace RSMods.ViewModels;

internal sealed partial class MainWindowViewModel : ObservableObject
{
    private readonly StartupService _startup;
    private readonly SettingsWarningPresenter _warnings;
    private readonly ThemeService _theme;
    private readonly StatusViewModel _status;
    private readonly HomePageViewModel _home;
    private readonly ModsPageViewModel _mods;
    private readonly AudioPageViewModel _audio;
    private readonly MidiPageViewModel _midi;
    private readonly LibraryPageViewModel _library;
    private readonly HotkeysPageViewModel _hotkeys;
    private readonly ModSettingsViewModel _modSettings;
    private readonly ColorsViewModel _colors;
    private readonly RocksmithSettingsViewModel _rocksmith;
    private readonly AsioSettingsViewModel _asio;
    private readonly ThemesViewModel _themes;
    private readonly ProfilesViewModel _profiles;
    private readonly SoundPacksViewModel _soundPacks;
    private readonly SetAndForgetViewModel _setAndForget;
    private readonly TwitchViewModel _twitch;
    private readonly PluginsPageViewModel _plugins;
    private readonly NavigationService _navigation;
    private readonly IDialogService _dialogs;
    private readonly IssueReportService _issueReport;
    private readonly BugReportLogCollector _logCollector;
    private readonly ProfileService _profileService;
    private readonly AutoSaveService _autoSave;
    private readonly ModCardSource _cards;
    private bool _initialized;
    // Opened in Explorer before startup had finished.
    private readonly List<string> _packagesToOpen = [];
    private int _navigationCount; // Bumped on every page change, so a slow page load can't pull the user back
    private bool _profilesBackedUp; // A backup of the current save folder was taken this session
    private bool _backingUpProfiles;
    private static readonly TimeSpan SaveFolderCheckInterval = TimeSpan.FromSeconds(5);
    private DateTime _lastSaveFolderCheck = DateTime.MinValue;
    private bool _checkingSaveFolder;

    [ObservableProperty]
    private ObservableObject _currentPage;

    /// <summary>"RSMods 1.2.8.4-f3c7930f": this GUI's version, for the brand block and the window title.</summary>
    public string VersionText { get; } = $"RSMods {AppVersion.Display}";

    /// <summary>Key of the section currently shown; drives the active sidebar highlight.</summary>
    [ObservableProperty]
    private string _activeSection = "Home";

    [ObservableProperty]
    [NotifyCanExecuteChangedFor(
        nameof(ShowHomeCommand), nameof(ShowModsCommand), nameof(ShowLibraryCommand), nameof(ShowAudioCommand), nameof(ShowMidiCommand),
        nameof(ShowHotkeysCommand), nameof(ShowGuitarSpeakCommand),
        nameof(ShowModSettingsCommand), nameof(ShowColorsCommand), nameof(ShowRocksmithCommand),
        nameof(ShowAsioCommand), nameof(ShowThemesCommand), nameof(ShowProfilesCommand),
        nameof(ShowSoundPacksCommand), nameof(ShowSetAndForgetCommand), nameof(ShowTwitchCommand), nameof(ShowPluginsCommand))]
    [NotifyPropertyChangedFor(nameof(ProfilesLockedReason), nameof(CanSwitchModLoader), nameof(ModLoaderToolTip), nameof(CanShowModsDisabledNote))]
    private bool _sectionsEnabled;

    private BoolSettingFieldViewModel? _backupProfile;

    /// <summary>
    /// As in the old GUI, profiles can only be edited with a backup to fall back on: the Profiles page opens only while
    /// Backup Profile is on and a save folder is set. Null when it's open, else why it's locked (the nav button's tip).
    /// </summary>
    public string? ProfilesLockedReason =>
        !SectionsEnabled ? null
        : !_status.SavePathAvailable ? "Choose your save folder under Setup on the Home page to edit profiles."
        : _backupProfile is { Value: false } ? "Turn on Backup Player Profiles on Library & Profile to edit profiles. Edits need a backup to fall back on."
        : _backingUpProfiles ? "Backing up your profiles before they can be edited…"
        : !_profilesBackedUp ? "Your profiles couldn't be backed up, so editing them stays locked. Turn Backup Profile off and on again to retry."
        : null;

    /// <summary>RSMods and its peer mods against their latest releases; the sidebar plaque shows what is newer.</summary>
    public ModUpdatesViewModel Updates => _status.Updates;

    /// <summary>The Appearance page's state; the window reads the animated background switch from it.</summary>
    public ThemesViewModel Appearance => _themes;

    public bool ModsLoaded
    {
        get => _mods.ModsLoaded;
        set => _mods.ModsLoaded = value;
    }

    // The top bar switch reads "Disable all Mods", so it is on only when the loader was switched off. A missing or
    // foreign xinput1_3.dll leaves it off and locked, with the note saying why, instead of looking like a choice.
    public bool ModsDisabled
    {
        get => !ModsLoaded && !_mods.HasModLoaderNote;
        set => ModsLoaded = !value;
    }

    public bool CanShowModsDisabledNote => CanSwitchModLoader && ModsDisabled && _mods.ModLoaderNote.Length == 0 && !_mods.IsSwitchingLoader;

    public bool CanSwitchModLoader => !SetupApp.IsRunning && SectionsEnabled && _mods.CanSwitchModLoader;

    public string ModLoaderToolTip
    {
        get
        {
            const string explanation = "On: the next game launch skips RSMods, and its settings stay saved. Off: the game loads RSMods.";
            if (SetupApp.IsRunning)
                return "Close the setup program before changing whether RSMods loads.";

            if (!SectionsEnabled)
                return "Finish setup before changing whether RSMods loads.";

            if (_mods.IsSwitchingLoader)
                return "Wait for the RSMods loader file change to finish.";

            return _mods.ModLoaderNote.Length == 0
                ? explanation
                : $"{_mods.ModLoaderNote}\n\n{explanation}";
        }
    }

    [RelayCommand]
    private void TurnModsOn() => ModsDisabled = false;

    /// <summary>The plaque: Folders and updates, scrolled to its updates list and marked like a search result.</summary>
    [RelayCommand]
    private async Task ShowUpdatesAsync()
    {
        await _navigation.NavigateToAsync(NavigationTarget.Status);
        if (Viewport is not null)
            await Viewport.LandAsync([_status.Updates]);
    }

    /// <summary>A mod's setup program; the window is covered while it's open.</summary>
    public SetupAppRunner SetupApp { get; }

    private bool CanShowProfiles => SectionsEnabled && ProfilesLockedReason is null;

    public MainWindowViewModel(
        StartupService startup,
        SettingsWarningPresenter warnings,
        ThemeService theme,
        StatusViewModel status,
        HomePageViewModel home,
        ModsPageViewModel mods,
        LibraryPageViewModel library,
        HotkeysPageViewModel hotkeys,
        ModSettingsViewModel modSettings,
        ColorsViewModel colors,
        RocksmithSettingsViewModel rocksmith,
        AsioSettingsViewModel asio,
        ThemesViewModel themes,
        ProfilesViewModel profiles,
        SoundPacksViewModel soundPacks,
        SetAndForgetViewModel setAndForget,
        TwitchViewModel twitch,
        PluginsPageViewModel plugins,
        NavigationService navigation,
        IDialogService dialogs,
        AutoSaveService autoSave,
        ModCardSource cards,
        SetupAppRunner setupApp,
        IssueReportService issueReport,
        BugReportLogCollector logCollector,
        ProfileService profileService)
    {
        _issueReport = issueReport;
        _logCollector = logCollector;
        _profileService = profileService;
        _startup = startup;
        _warnings = warnings;
        _theme = theme;
        _status = status;
        _home = home;
        _mods = mods;
        _audio = new AudioPageViewModel(cards, navigation, mods.ChangeSession);
        _library = library;
        _hotkeys = hotkeys;
        _hotkeys.ModRequested += OpenModFromHotkeys;
        _modSettings = modSettings;
        _midi = new MidiPageViewModel(cards, navigation, mods.ChangeSession);
        _colors = colors;
        _rocksmith = rocksmith;
        _asio = asio;
        _themes = themes;
        _profiles = profiles;
        _soundPacks = soundPacks;
        _setAndForget = setAndForget;
        _twitch = twitch;
        _plugins = plugins;
        _status.Updates.InstallPlugin = InstallPluginUpdateAsync;
        _plugins.ConfirmClose = ConfirmCloseAsync;
        _navigation = navigation;
        _dialogs = dialogs;
        _autoSave = autoSave;
        _cards = cards;
        SetupApp = setupApp;
        _currentPage = status;

        SetupApp.PropertyChanged += (_, e) =>
        {
            if (e.PropertyName == nameof(SetupAppRunner.IsRunning))
            {
                OnPropertyChanged(nameof(CanSwitchModLoader));
                OnPropertyChanged(nameof(ModLoaderToolTip));
                OnPropertyChanged(nameof(CanShowModsDisabledNote));
            }
        };

        // The window follows the theme however it changes: the top bar switch or the Appearance page.
        if (Application.Current is { } app)
            app.ActualThemeVariantChanged += (_, _) => OnPropertyChanged(nameof(IsLightTheme));

        _navigation.RegisterHandler(HandleNavigationAsync);
        _themes.SettingsReset += (_, _) => ReloadSettings();
        _mods.PropertyChanged += OnModLoaderChanged;
        _status.PropertyChanged += (_, e) =>
        {
            if (e.PropertyName == nameof(StatusViewModel.SavePathAvailable))
                ProfilesLockChanged();
            else if (e.PropertyName == nameof(StatusViewModel.SavePath) && SectionsEnabled)
                OnSaveFolderChanged();
        };
    }

    private void OnModLoaderChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(ModsPageViewModel.ModsLoaded))
        {
            OnPropertyChanged(nameof(ModsLoaded));
            OnPropertyChanged(nameof(ModsDisabled));
            OnPropertyChanged(nameof(CanShowModsDisabledNote));
        }

        if (e.PropertyName is nameof(ModsPageViewModel.CanSwitchModLoader) or nameof(ModsPageViewModel.ModLoaderNote))
        {
            OnPropertyChanged(nameof(CanSwitchModLoader));
            OnPropertyChanged(nameof(ModLoaderToolTip));
            OnPropertyChanged(nameof(CanShowModsDisabledNote));
            OnPropertyChanged(nameof(ModsDisabled));
        }
    }

    /// <summary>
    /// Run when the window comes back to the front: picks up a save folder or a profile the game made meanwhile,
    /// such as on a first run. Only while one is missing, at most every few seconds, and without asking anything.
    /// </summary>
    public async Task RecheckSaveFolderAsync()
    {
        bool waiting = !_status.SavePathAvailable || _home.IsMissing;
        bool checkedRecently = DateTime.UtcNow - _lastSaveFolderCheck < SaveFolderCheckInterval;
        if (!SectionsEnabled || !waiting || checkedRecently || _checkingSaveFolder)
            return;

        _lastSaveFolderCheck = DateTime.UtcNow;
        _checkingSaveFolder = true;
        try
        {
            if (_status.SavePathAvailable)
            {
                await _home.RecheckProfilesAsync();
                return;
            }

            string found = await Task.Run(RSLocationResolver.DetectSaveFolder);
            if (found.Length > 0 && !_status.SavePathAvailable)
                _status.UseDetectedSaveFolder(found);
        }
        finally
        {
            _checkingSaveFolder = false;
        }
    }

    /// <summary>
    /// Rereads RSMods.ini on every screen that holds its values, after it was reset to the defaults. Custom Colors
    /// rereads it each time it's shown.
    /// </summary>
    private void ReloadSettings()
    {
        _modSettings.Load();
        _mods.ReloadHiddenMods();
        _library.ReloadBackupCount();
        _profiles.ReloadSongListTitles();

        _theme.ApplyFromSettings();
        _themes.Reload();
        _mods.ChangeSession.Tracker.MarkSaved();
    }

    /// <summary>
    /// A new save folder is another account: the loaded profile, its backups and the backup that unlocked editing
    /// all belong to the old one, so they're dropped and the new folder is backed up before edits unlock again.
    /// </summary>
    private void OnSaveFolderChanged()
    {
        _profilesBackedUp = false;
        _profiles.Reset();
        if (CurrentPage == _profiles)
            ShowStatus();
        ProfilesLockChanged();
        _ = BackUpProfilesForEditingAsync();
    }

    /// <summary>
    /// Takes the backup profile edits rely on, as the old GUI did when Backup Profile was switched on, for a save
    /// folder that hasn't been backed up this session. Edits stay locked until it succeeds.
    /// </summary>
    private async Task BackUpProfilesForEditingAsync()
    {
        if (_backingUpProfiles)
            return; // The running backup checks for a folder change when it finishes

        _backingUpProfiles = true;
        ProfilesLockChanged();
        try
        {
            while (!_profilesBackedUp && _status.SavePathAvailable && _backupProfile is { Value: true })
            {
                string savePath = _status.SavePath!;
                bool backedUp = await _startup.BackUpProfilesAsync(_status.RocksmithFolder!, savePath);
                if (savePath != _status.SavePath)
                    continue; // The folder changed meanwhile; back up the new one instead
                _profilesBackedUp = backedUp;
                break;
            }
        }
        finally
        {
            _backingUpProfiles = false;
            ProfilesLockChanged();
        }
    }

    private void ProfilesLockChanged()
    {
        OnPropertyChanged(nameof(ProfilesLockedReason));
        ShowProfilesCommand.NotifyCanExecuteChanged();
    }

    private async Task HandleNavigationAsync(NavigationTarget target, object? parameter)
    {
        if (!SectionsEnabled && target != NavigationTarget.Status)
            return;

        switch (target)
        {
            case NavigationTarget.Home:
                ShowHome();
                break;
            case NavigationTarget.Status:
                ShowStatus();
                break;
            case NavigationTarget.Mods:
                if (parameter is ModCard card)
                {
                    ShowMods();
                    if (Viewport is not null)
                        await Viewport.LandAsync([card]);
                }
                else
                {
                    ShowMods();
                }
                break;
            case NavigationTarget.Audio:
                ShowAudio();
                break;
            case NavigationTarget.Library:
                ShowLibrary();
                break;
            case NavigationTarget.Hotkeys:
                if (parameter is string filter)
                    _hotkeys.Query = filter;
                ShowHotkeys();
                break;
            case NavigationTarget.ModSettings:
                if (parameter is ModSettingsLocation location)
                    ShowModSettingsAt(location.EntryKey, location.Section);
                else
                    ShowModSettingsAt(parameter as string, "ModSettings");
                break;
            case NavigationTarget.Midi:
                ShowMidi();
                break;
            case NavigationTarget.Colors:
                await ShowColorsAsync();
                break;
            case NavigationTarget.Rocksmith:
                await ShowRocksmithAsync();
                break;
            case NavigationTarget.Asio:
                await ShowAsioAsync();
                break;
            case NavigationTarget.Themes:
                await ShowThemesAsync();
                break;
            case NavigationTarget.Profiles:
                if (CanShowProfiles)
                    await ShowProfilesAsync();
                break;
            case NavigationTarget.SoundPacks:
                await ShowSoundPacksAsync();
                break;
            case NavigationTarget.SetAndForget:
                await ShowSetAndForgetAsync();
                break;
            case NavigationTarget.Twitch:
                ShowTwitch();
                break;
            case NavigationTarget.Plugins:
                await ShowPluginsAsync();
                break;
        }
    }

    /// <summary>
    /// Runs the one-time startup resolution once the window is shown so its dialogs have an owner.
    /// </summary>
    public async Task InitializeAsync()
    {
        if (_initialized)
            return;
        _initialized = true;

        var result = await _startup.RunAsync();
        if (!result.Completed)
        {
            // The resolver already requested shutdown; leave the status page in its resolving state.
            _status.StatusMessage = "Rocksmith 2014 could not be located. Closing…";
            return;
        }

        // Settings are loaded now, so the saved appearance can replace the default theme.
        _theme.ApplyFromSettings();
        _themes.LoadAnimatedBackground();

        _status.RocksmithFolder = result.RocksmithFolder;
        _profilesBackedUp = result.ProfilesBackedUp;
        _status.SavePath = result.SavePath;
        _status.SavePathAvailable = result.SavePathAvailable;
        _status.IsReady = true;
        _status.StatusMessage = "Startup complete. Settings loaded and ready to configure.";

        // Settings are loaded now, so the settings screens can build their snapshots.
        _modSettings.Load();
        _mods.Load();
        _library.Load();
        _hotkeys.Load();
        _home.Load();

        // Switching Backup Profile in Mod Settings locks or unlocks the Profiles page straight away.
        _backupProfile = _modSettings.Coordinator.Find<BoolSettingFieldViewModel>("BackupProfile");
        if (_backupProfile is not null)
        {
            _backupProfile.PropertyChanged += (_, e) =>
            {
                if (e.PropertyName != nameof(BoolSettingFieldViewModel.Value))
                    return;
                ProfilesLockChanged();
                if (_backupProfile.Value)
                    _ = BackUpProfilesForEditingAsync();
            };
        }

        SectionsEnabled = true;
        ShowHome();
        Task openingPlugins = OpenWaitingPluginsAsync();

        // Twitch is application-scoped and starts whether or not its page is opened.
        await _twitch.InitializeAsync();

        // Installing may ask something, and only one question should be open at a time.
        await openingPlugins;
        await _warnings.PresentAsync(result.Warnings);
    }

    /// <summary>True when closing has to check something first; see <see cref="ConfirmCloseAsync"/>.</summary>
    public bool HasWorkBeforeClose =>
        IsWritingFiles || _twitch.RulesDirty || _autoSave.HasUnsavedChanges;

    private bool IsWritingFiles => _soundPacks.IsBusy || _setAndForget.IsBusy || _profiles.IsBusy;

    /// <summary>
    /// Run before the window closes: a long job still writing game files, unsaved Twitch reward rules, and settings
    /// still waiting to save (retried if that fails). False keeps the window open.
    /// </summary>
    public async Task<bool> ConfirmCloseAsync()
    {
        // Closing kills the background thread mid-write, which can leave audio.psarc, cache.psarc or a profile cut short.
        if (IsWritingFiles && await _dialogs.ShowChoiceAsync(
                "RSMods is still working on your game files (sound packs, Set and Forget or a profile). " +
                "Closing now can leave a file half-written.\n\nWait for it to finish before closing?",
                "Still working", "Keep RSMods open", "Close anyway"))
            return false;

        if (_twitch.RulesDirty
            && await _dialogs.ShowChoiceAsync(
                "Your Twitch reward rules have changes that aren't saved. Save them before closing?",
                "Unsaved reward rules", "Save", "Discard")
            && !await _twitch.SaveRulesBeforeCloseAsync())
        {
            ShowTwitch(); // The page says why they weren't saved
            return false;
        }

        while (!await _autoSave.FlushAllAsync())
        {
            string reason = _autoSave.LastError?.Message ?? "Unknown error.";
            if (!await _dialogs.ShowChoiceAsync(
                    $"Some settings couldn't be saved:\n{reason}\n\nClosing now loses those changes.",
                    "Couldn't save settings", "Retry", "Close anyway"))
                break;
        }

        return true;
    }

    /// <summary>Shows a page once it has loaded, unless the user went to another one while it did.</summary>
    private async Task ShowPageAsync(ObservableObject page, string section, Func<Task> initialize)
    {
        int navigation = ++_navigationCount;
        await initialize();
        if (navigation != _navigationCount)
            return;

        CurrentPage = page;
        ActiveSection = section;
    }

    private void ShowPage(ObservableObject page, string section)
    {
        _navigationCount++;
        CurrentPage = page;
        ActiveSection = section;
    }

    [RelayCommand(CanExecute = nameof(SectionsEnabled))]
    private void ShowHome() => ShowPage(_home, "Home");

    // Reached from Home's setup list; Home stays highlighted.
    [RelayCommand]
    private void ShowStatus() => ShowPage(_status, "Home");

    [RelayCommand(CanExecute = nameof(SectionsEnabled))]
    private void ShowMods() => ShowPage(_mods, "Mods");

    [RelayCommand(CanExecute = nameof(SectionsEnabled))]
    private void ShowLibrary() => ShowPage(_library, "Library");

    [RelayCommand(CanExecute = nameof(SectionsEnabled))]
    private void ShowHotkeys() => ShowPage(_hotkeys, "Hotkeys");

    [RelayCommand(CanExecute = nameof(SectionsEnabled))]
    private void ShowModSettings()
    {
        _modSettings.ShowModList = false;
        ShowPage(_modSettings, "ModSettings");
    }

    [RelayCommand(CanExecute = nameof(SectionsEnabled))]
    private void ShowAudio() => ShowPage(_audio, "Audio");

    [RelayCommand(CanExecute = nameof(SectionsEnabled))]
    private void ShowMidi()
    {
        _modSettings.Select("AutoTuneForSong");
        ShowPage(_midi, "Midi");
    }

    [RelayCommand(CanExecute = nameof(SectionsEnabled))]
    private void ShowGuitarSpeak() => ShowModSettingsAt("GuitarSpeak", "GuitarSpeak");

    private void ShowModSettingsAt(string? entryKey, string section)
    {
        _modSettings.ShowModList = false;
        if (entryKey is not null)
            _modSettings.Select(entryKey);
        ShowPage(_modSettings, section);
    }

    [RelayCommand(CanExecute = nameof(SectionsEnabled))]
    private Task ShowColorsAsync() =>
        // Colors live in the already-loaded RSMods.ini store; the snapshot is built on first navigation.
        ShowPageAsync(_colors, "Colors", _colors.InitializeAsync);

    [RelayCommand(CanExecute = nameof(SectionsEnabled))]
    private Task ShowRocksmithAsync() =>
        // Rocksmith.ini is loaded lazily on first navigation; presents its own validation warnings.
        ShowPageAsync(_rocksmith, "Rocksmith", _rocksmith.InitializeAsync);

    [RelayCommand(CanExecute = nameof(SectionsEnabled))]
    private Task ShowAsioAsync() =>
        // RS_ASIO.ini + device enumeration are loaded lazily on first navigation.
        ShowPageAsync(_asio, "Asio", _asio.InitializeAsync);

    [RelayCommand(CanExecute = nameof(SectionsEnabled))]
    private Task ShowThemesAsync() =>
        // Appearance reads the already-loaded GUI settings; the snapshot is built on first navigation.
        ShowPageAsync(_themes, "Themes", _themes.InitializeAsync);

    [RelayCommand(CanExecute = nameof(CanShowProfiles))]
    private Task ShowProfilesAsync() =>
        // Profiles enumerate from the resolved save folder; the lists are built on first navigation.
        ShowPageAsync(_profiles, "Profiles", _profiles.InitializeAsync);

    [RelayCommand(CanExecute = nameof(SectionsEnabled))]
    private Task ShowSoundPacksAsync() =>
        // SoundPacks reads its unpacked state from the resolved Rocksmith folder on first navigation.
        ShowPageAsync(_soundPacks, "SoundPacks", _soundPacks.InitializeAsync);

    [RelayCommand(CanExecute = nameof(SectionsEnabled))]
    private Task ShowSetAndForgetAsync() =>
        // Stock cache-mod files and the tuning database are prepared on first navigation.
        ShowPageAsync(_setAndForget, "SetAndForget", _setAndForget.InitializeAsync);

    [RelayCommand(CanExecute = nameof(SectionsEnabled))]
    private void ShowTwitch() => ShowPage(_twitch, "Twitch");

    [RelayCommand(CanExecute = nameof(SectionsEnabled))]
    private Task ShowPluginsAsync() =>
        // The plugins folder is listed again on every visit.
        ShowPageAsync(_plugins, "Plugins", _plugins.InitializeAsync);

    /// <summary>
    /// Installs a package the player opened in Explorer, on the Plugins page, where it can be switched on. One opened
    /// while RSMods is still starting waits until the game folder and the settings are known.
    /// </summary>
    public async Task OpenPluginFileAsync(string path)
    {
        if (!SectionsEnabled)
        {
            _packagesToOpen.Add(path);
            return;
        }

        await ShowPluginsAsync();
        await _plugins.InstallFileAsync(path);
    }

    private async Task OpenWaitingPluginsAsync()
    {
        foreach (string package in _packagesToOpen)
            await OpenPluginFileAsync(package);
    }

    // On the Plugins page, which asks about unverified builds and says when the update takes effect.
    private async Task InstallPluginUpdateAsync(ModUpdateRow update)
    {
        await ShowPluginsAsync();
        await _plugins.UpdateAsync(update);
    }
}
