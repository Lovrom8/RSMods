#nullable enable
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RS2014_Mod_Installer.Core;
using RSMods.ASIO;
using RSMods.Core;
using RSMods.Core.Settings;
using RSMods.Rocksmith;
using RSMods.Services;
using RSMods.Util;

namespace RSMods.ViewModels;

internal enum HomeProfileState
{
    Loading,
    /// <summary>No save folder, or no profile in it.</summary>
    Missing,
    /// <summary>The profile file couldn't be read. Nothing was written to it.</summary>
    Failed,
    Ready,
}

/// <summary>One line of a statistics list: the label on the left, the value on the right.</summary>
internal sealed record StatRowViewModel(string Label, string Value);

/// <summary>One line of the setup list. <see cref="State"/> is ok, warn, bad or unknown.</summary>
internal sealed record ReadinessRowViewModel(string State, string Label, string Detail, IRelayCommand OpenCommand);

/// <summary>A switched-on mod as a chip that opens its page.</summary>
internal sealed record HomeModChipViewModel(string Name, IRelayCommand OpenCommand);

/// <summary>A mod in the alphabetical overview, with its enabled state and destination.</summary>
internal sealed record HomeModOverviewItemViewModel(string Name, bool IsEnabled, string Status, IRelayCommand OpenCommand);

/// <summary>The enabled mods of one category (or own page), as chips.</summary>
internal sealed record HomeModGroupViewModel(string Title, IReadOnlyList<HomeModChipViewModel> Chips);

/// <summary>
/// The v2 Home page: the selected profile's statistics, the mods that are on, and what is set up. Reads the
/// profile and never writes it.
/// </summary>
internal sealed partial class HomePageViewModel : ObservableObject
{
    private const string NotDetected = "-";

    private readonly ModCardSource _source;
    private readonly INavigationService _navigation;
    private readonly ProfileService _profiles;
    private readonly SongCatalogService _catalog;
    private readonly StatusViewModel _status;
    private readonly AsioSettingsService _asio;

    private bool _loaded;
    private int _statisticsTicket;
    private int _setupTicket;
    private IReadOnlyDictionary<string, string>? _arrangementPaths;
    private ProfileStatistics? _stats;
    private double? _steamHours;
    private bool _pathsFailed;

    public HomePageViewModel(ModCardSource source, INavigationService navigation, ProfileService profiles,
        SongCatalogService catalog, StatusViewModel status, AsioSettingsService asio)
    {
        _source = source;
        _navigation = navigation;
        _profiles = profiles;
        _catalog = catalog;
        _status = status;
        _asio = asio;
    }

    // ---- Tabs

    /// <summary>0 Statistics, 1 Mods applied, 2 All mods, 3 Setup.</summary>
    [ObservableProperty]
    private int _selectedTabIndex;

    partial void OnSelectedTabIndexChanged(int value)
    {
        // The folders and files can change while another page is open.
        if (value == 3)
            _ = RefreshSetupAsync();
    }

    /// <summary>Builds the lists; call once settings are loaded.</summary>
    public void Load()
    {
        if (_loaded)
            return;
        _loaded = true;

        foreach (ModCard card in _source.Cards)
            card.PropertyChanged += OnCardChanged;
        RebuildMods();

        _status.PropertyChanged += OnStatusChanged;
        _ = ReloadProfilesAsync(showLoading: true);
        _ = RefreshSetupAsync();
    }

    private void OnStatusChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName is nameof(StatusViewModel.SavePath) or nameof(StatusViewModel.SavePathAvailable))
        {
            OnPropertyChanged(nameof(MissingText));
            _ = ReloadProfilesAsync(showLoading: true);
        }
        else if (e.PropertyName == nameof(StatusViewModel.RocksmithFolder))
            _ = RefreshSetupAsync();
    }

    // ---- Statistics: the profile picker and the state of the read

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(IsLoading), nameof(IsMissing), nameof(IsFailed), nameof(IsReady))]
    private HomeProfileState _state = HomeProfileState.Loading;

    public bool IsLoading => State == HomeProfileState.Loading;
    public bool IsMissing => State == HomeProfileState.Missing;
    public bool IsFailed => State == HomeProfileState.Failed;
    public bool IsReady => State == HomeProfileState.Ready;

    /// <summary>What to do about a missing profile: without a save folder the game hasn't been run yet.</summary>
    public string MissingText => _status.SavePathAvailable
        ? "You can configure mods now and create a profile in Rocksmith later."
        : "Launch Rocksmith 2014 once and create a profile. RSMods picks it up automatically, and you can configure mods meanwhile.";

    [ObservableProperty]
    private IReadOnlyList<string> _profileNames = [];

    [ObservableProperty]
    private string? _selectedProfile;

    partial void OnSelectedProfileChanged(string? value)
    {
        if (value is not null)
            _ = LoadStatisticsAsync(value, showLoading: true);
    }

    /// <summary>Game build line above the picker.</summary>
    [ObservableProperty]
    private string _buildSummary = string.Empty;

    /// <summary>"Steam account total · selected-profile counters", or only the counters when Steam has no playtime.</summary>
    [ObservableProperty]
    private string _sourceNote = string.Empty;

    /// <summary>Looks for profiles again while none were found, such as after the game made its first one.</summary>
    public Task RecheckProfilesAsync() => IsMissing ? ReloadProfilesAsync(showLoading: false) : Task.CompletedTask;

    private async Task ReloadProfilesAsync(bool showLoading)
    {
        if (showLoading)
            State = HomeProfileState.Loading;
        string? savePath = _status.SavePathAvailable ? _status.SavePath : null;

        (IReadOnlyList<string> names, double? steam) = await Task.Run(() =>
        {
            Dictionary<string, string> available;
            try
            {
                available = savePath is null ? [] : _profiles.GetAvailableProfiles();
            }
            catch (Exception)
            {
                available = [];
            }

            return ((IReadOnlyList<string>)available.Keys.OrderBy(n => n, StringComparer.CurrentCultureIgnoreCase).ToList(),
                SteamPlaytime.ReadHours(savePath));
        });

        _steamHours = steam;
        ProfileNames = names;
        if (names.Count == 0)
        {
            SelectedProfile = null;
            _stats = null;
            State = HomeProfileState.Missing;
            return;
        }

        string pick = _profiles.ChooseInitialProfile(_source.ModSettings.Coordinator, names, SelectedProfile);
        if (pick == SelectedProfile)
            await LoadStatisticsAsync(pick, showLoading: true);
        else
            SelectedProfile = pick;
    }

    private async Task LoadStatisticsAsync(string profile, bool showLoading)
    {
        int ticket = ++_statisticsTicket;
        if (showLoading)
            State = HomeProfileState.Loading;

        IReadOnlyDictionary<string, string>? paths = _arrangementPaths;
        try
        {
            ProfileStatistics stats = await Task.Run(() => _profiles.ReadStatistics(profile, paths!));
            if (ticket != _statisticsTicket)
                return;

            _stats = stats;
            Apply(stats);
            State = HomeProfileState.Ready;
        }
        catch (Exception)
        {
            if (ticket != _statisticsTicket)
                return;
            _stats = null;
            State = HomeProfileState.Failed;
        }

        // Score Attack by path needs the song library; it loads once, after the first profile shows.
        if (_arrangementPaths is null && !_pathsFailed && ticket == _statisticsTicket && IsReady)
            _ = LoadArrangementPathsAsync();
    }

    private async Task LoadArrangementPathsAsync()
    {
        try
        {
            SongCatalogResult catalog = await _catalog.GetSongsAsync();
            _arrangementPaths = await Task.Run(() => ArrangementPaths.Build(catalog.Songs));
        }
        catch (Exception)
        {
            _pathsFailed = true;
            RebuildPathSections();
            return;
        }

        if (SelectedProfile is { } profile)
            await LoadStatisticsAsync(profile, showLoading: false);
    }

    [RelayCommand]
    private Task CheckProfileLocationAsync() => _navigation.NavigateToAsync(NavigationTarget.Status);

    // ---- Statistics: the values

    [ObservableProperty]
    private IReadOnlyList<StatRowViewModel> _playingRows = [];

    [ObservableProperty]
    private IReadOnlyList<StatRowViewModel> _streakRows = [];

    [ObservableProperty]
    private long _leadPlays;

    [ObservableProperty]
    private long _rhythmPlays;

    [ObservableProperty]
    private long _bassPlays;

    [ObservableProperty]
    private string _arrangementRecordsText = NotDetected;

    [ObservableProperty]
    private string _favouritesText = NotDetected;

    [ObservableProperty]
    private string _songListsText = NotDetected;

    [ObservableProperty]
    private string _guitarcadePlaysText = NotDetected;

    private void Apply(ProfileStatistics s)
    {
        SourceNote = _steamHours is null ? "Profile counters only" : "Steam account total · selected-profile counters";

        PlayingRows =
        [
            new("Steam account playtime", _steamHours is { } hours ? hours.ToString("0.0", CultureInfo.InvariantCulture) + " h" : "Not in local cache"),
            new("Play time counter", s.TimePlayedSeconds is { } seconds ? (seconds / 3600).ToString("0.0", CultureInfo.InvariantCulture) + " h" : NotDetected),
            new("Mastered songs", Plain(s.MasteredSongs)),
            new("Completed lessons", Plain(s.LessonsCompleted)),
        ];

        // Current and longest streak are one row when they are the same number.
        var weeks = s.ConsecutiveWeeks is not null && s.ConsecutiveWeeks == s.MaxConsecutiveWeeks
            ? new List<StatRowViewModel> { new("Week streak (your longest)", Plain(s.ConsecutiveWeeks)) }
            : [new("Current week streak", Plain(s.ConsecutiveWeeks)), new("Longest week streak", Plain(s.MaxConsecutiveWeeks))];
        StreakRows =
        [
            new("Current day streak", Plain(s.ConsecutiveDays)),
            new("Longest day streak", Plain(s.MaxConsecutiveDays)),
            .. weeks,
            new("Unique chords played", Plain(s.UniqueChordsPlayed)),
        ];

        LeadPlays = s.PlaysFor(ProfileStatisticsReader.Lead);
        RhythmPlays = s.PlaysFor(ProfileStatisticsReader.Rhythm);
        BassPlays = s.PlaysFor(ProfileStatisticsReader.Bass);
        ArrangementRecordsText = ActivityScale.FormatCount(s.ArrangementRecords);
        FavouritesText = s.FavouriteSongs.ToString(CultureInfo.InvariantCulture);
        SongListsText = s.SongLists.ToString(CultureInfo.InvariantCulture);
        GuitarcadePlaysText = Grouped(s.GuitarcadePlayedTotal);
        RebuildPathSections();
    }

    private static string Plain(long? value) => value is { } v ? v.ToString(CultureInfo.InvariantCulture) : NotDetected;

    private static string Grouped(long? value) => value is { } v ? ActivityScale.FormatCount(v) : NotDetected;

    // ---- Statistics: what follows the selected path

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(Instrument), nameof(GuitarcadeSharedNote))]
    private string _selectedPath = ProfileStatisticsReader.Lead;

    partial void OnSelectedPathChanged(string value) => RebuildPathSections();

    [RelayCommand]
    private void SelectPath(string path) => SelectedPath = path;

    public string Instrument => SelectedPath == ProfileStatisticsReader.Bass ? "Bass" : "Guitar";

    public string GuitarcadeSharedNote => Instrument == "Guitar" ? "Lead and Rhythm share guitar scores." : "Bass scores are tracked separately.";

    [ObservableProperty]
    private IReadOnlyList<StatRowViewModel> _guitarcadeRows = [];

    [ObservableProperty]
    private string _guitarcadeEmptyText = string.Empty;

    [ObservableProperty]
    private IReadOnlyList<StatRowViewModel> _scoreAttackRows = [];

    /// <summary>Why there are no Score Attack rows: nothing recorded, or the song library hasn't matched them to paths.</summary>
    [ObservableProperty]
    private string _scoreAttackEmptyText = string.Empty;

    [ObservableProperty]
    private IReadOnlyList<StatRowViewModel> _scoreAttackTotals = [];

    private void RebuildPathSections()
    {
        if (_stats is not { } s)
            return;

        string path = SelectedPath;
        string instrument = Instrument;

        GuitarcadeRows = s.Guitarcade
            .Where(r => r.Instrument == instrument)
            .Select(r => new StatRowViewModel(r.Game, Grouped(r.Score)))
            .ToList();
        GuitarcadeEmptyText = GuitarcadeRows.Count == 0 ? $"No {instrument.ToLowerInvariant()} Guitarcade scores recorded." : string.Empty;

        if (s.ScoreAttackByPath is { } byPath)
        {
            ScoreAttackRows = byPath[path]
                .Where(r => r.Score is not null)
                .Select(r => new StatRowViewModel($"{r.Difficulty} · best of {r.Records} matched arrangements", Grouped(r.Score)))
                .ToList();
            ScoreAttackEmptyText = ScoreAttackRows.Count == 0 ? $"No matched {path.ToLowerInvariant()} Score Attack scores recorded." : string.Empty;
        }
        else
        {
            ScoreAttackRows = [];
            ScoreAttackEmptyText = _pathsFailed
                ? "Score Attack by path needs the song library, which could not be read."
                : "Matching arrangements to paths…";
        }

        ScoreAttackTotals =
        [
            new("Hard clears (all paths)", Grouped(s.ScoreAttackHardClears)),
            new("Plays · Easy and above", Grouped(s.ScoreAttackPlaysEasyAndMore)),
        ];
    }

    // ---- Mods applied

    [ObservableProperty]
    private IReadOnlyList<HomeModGroupViewModel> _modGroups = [];

    [ObservableProperty]
    private IReadOnlyList<HomeModChipViewModel> _needKeyMods = [];

    [ObservableProperty]
    private IReadOnlyList<HomeModOverviewItemViewModel> _allMods = [];

    [ObservableProperty]
    private string _modsSummary = string.Empty;

    public bool HasNeedKeyMods => NeedKeyMods.Count > 0;
    public bool HasModGroups => ModGroups.Count > 0;

    private void OnCardChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName is nameof(ModCard.IsApplied) or nameof(ModCard.IsOn) or nameof(ModCard.NeedsKey))
            RebuildMods();
    }

    private void RebuildMods()
    {
        IReadOnlyList<ModCard> ordered = ModCardCatalog.Sort(_source.Cards, ModCardSort.Category);
        HomeModChipViewModel Chip(ModCard card) =>
            new(card.Name, new AsyncRelayCommand(() => ModCardViewModel.OpenPageAsync(card, _navigation)));

        AllMods = ModCardCatalog.Sort(_source.Cards, ModCardSort.Name)
            .Select(card =>
            {
                string status = !card.IsOn ? "Off" : card.NeedsKey ? "Enabled, needs a key" : "Enabled";
                IRelayCommand open = new AsyncRelayCommand(() => ModCardViewModel.OpenPageAsync(card, _navigation));
                return new HomeModOverviewItemViewModel(card.Name, card.IsOn, status, open);
            })
            .ToList();

        List<ModCard> applied = ordered.Where(c => c.IsApplied).ToList();
        ModGroups = applied
            .GroupBy(c => c.HasOwnPage ? ModPresentation.PageName(c.Placement.Page) : c.CategoryName)
            .Select(g => new HomeModGroupViewModel(g.Key, g.Select(Chip).ToList()))
            .ToList();
        NeedKeyMods = ordered.Where(c => c.IsOn && !c.IsApplied).Select(Chip).ToList();
        ModsSummary = $"{applied.Count} mods enabled.";
        OnPropertyChanged(nameof(HasModGroups));
        OnPropertyChanged(nameof(HasNeedKeyMods));
    }

    // ---- Setup

    [ObservableProperty]
    private IReadOnlyList<ReadinessRowViewModel> _readiness = [];

    private async Task RefreshSetupAsync()
    {
        int ticket = ++_setupTicket;
        string? folder = _status.RocksmithFolder;

        IReadOnlyList<ReadinessRow> rows = await Task.Run(() => Gather(folder));
        if (ticket != _setupTicket)
            return;

        BuildSummary = rows[0].Detail;
        Readiness = rows
            .Select(r => new ReadinessRowViewModel(r.State.ToString().ToLowerInvariant(), r.Label, r.Detail,
                new AsyncRelayCommand(() => OpenSetup(r.Target))))
            .ToList();
    }

    private Task OpenSetup(SetupTarget target) => _navigation.NavigateToAsync(target switch
    {
        SetupTarget.RocksmithIni => NavigationTarget.Rocksmith,
        SetupTarget.RsAsio => NavigationTarget.Asio,
        _ => NavigationTarget.Status,
    });

    private IReadOnlyList<ReadinessRow> Gather(string? folder)
    {
        bool gameFound = !string.IsNullOrEmpty(folder) && folder.IsRSFolder();
        bool iniFound = gameFound && File.Exists(Path.Combine(folder!, RocksmithSettings.DefaultFileName));
        GameBuild build = gameFound ? IdentifyBuild(folder!) : GameBuild.NotFound;
        return SetupReadiness.Build(folder, gameFound, build, iniFound, ReadAsio(folder, gameFound), WwiseInstallation.Check());
    }

    // A file the GUI can't read for another reason (permissions, a disk error) is shown as an unknown build.
    private static GameBuild IdentifyBuild(string folder)
    {
        try
        {
            return GameBuilds.Identify(folder);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return GameBuild.Unknown;
        }
    }

    // RS_ASIO.ini is only read here; AsioSettings would create or rewrite the file.
    private AsioSetupFacts ReadAsio(string? folder, bool gameFound)
    {
        if (!gameFound || _asio.FindMissingFiles().Count > 0)
            return new AsioSetupFacts(false, true, null, null, null, null);

        var ini = new IniManager(Path.Combine(folder!, AsioSettings.DefaultFileName), fillDefaults: false);
        ini.Load();
        string? Read(string section, string key) => ini.TryGetString(section, key, out string value) ? value.Trim() : null;

        bool enabled = Read("[Config]", "EnableAsio") is not ("0" or "false" or "off" or "no");
        return new AsioSetupFacts(true, enabled, Read("[Asio.Output]", "Driver"), Read("[Asio]", "BufferSizeMode"),
            int.TryParse(Read("[Asio]", "CustomBufferSize"), out int samples) ? samples : null, Read("[Config]", "EnableWasapiOutputs"));
    }
}
