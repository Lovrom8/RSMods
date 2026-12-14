#nullable enable
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.ComponentModel;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Core;
using RSMods.Core.Settings;
using RSMods.Data;
using RSMods.Services;

namespace RSMods.ViewModels;

/// <summary>
/// The v2 Mods page: every mod on one list, by category by default. Mods edited here show their switches,
/// values and keys; mods set up on their own page keep their switch and link there. Changes take effect as they
/// are made, through the same settings Mod Settings edits.
/// </summary>
internal sealed partial class ModsPageViewModel : ObservableObject, IKeybindOwner
{
    private const string OwnPagesTitle = "Set up on their own page";

    private const string LoaderTitle = "Turn off all mods";
    private const string ResetTitle = "Reset all settings";

    private readonly ModCardSource _source;
    private readonly INavigationService _navigation;
    private readonly IDialogService _dialogs;
    private readonly SettingsService _settings;
    private readonly AutoSaveService _autoSave;
    private readonly IManifestService _manifest;
    private readonly ChangeSessionViewModel _changeSession;
    private readonly HashSet<string> _collapsedSections = new(StringComparer.Ordinal);
    private List<ModCardViewModel> _cards = [];
    private ModSwitchGroup? _sceneCleanup;
    private IReadOnlySet<string>? _enabledSnapshot;
    private bool _showingLoaderState;
    private ModCategoryModViewModel? _selectedCategoryMod;

    public ModsPageViewModel(ModCardSource source, INavigationService navigation, IDialogService dialogs,
        SettingsService settings, AutoSaveService autoSave, IManifestService manifest,
        ChangeSessionViewModel changeSession)
    {
        _source = source;
        _navigation = navigation;
        _dialogs = dialogs;
        _settings = settings;
        _autoSave = autoSave;
        _manifest = manifest;
        _changeSession = changeSession;
    }

    /// <summary>Raised once RSMods.ini holds only the defaults, so every screen can reread it.</summary>
    public event EventHandler? SettingsReset;

    /// <summary>The game loads RSMods: xinput1_3.dll is in the game folder rather than renamed to .off.</summary>
    [ObservableProperty]
    private bool _modsLoaded;

    /// <summary>Why the switch can't be used, or empty: no RSMods DLL in the game folder, or another program's.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(HasModLoaderNote), nameof(CanSwitchModLoader))]
    private string _modLoaderNote = string.Empty;

    /// <summary>A rename is under way; the switch waits for it, so a second flip can't race the first.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(CanSwitchModLoader))]
    private bool _isSwitchingLoader;

    public bool HasModLoaderNote => ModLoaderNote.Length > 0;

    public bool CanSwitchModLoader => !HasModLoaderNote && !IsSwitchingLoader;

    public ChangeSessionViewModel ChangeSession => _changeSession;

    public ObservableCollection<ModSectionViewModel> Sections { get; } = [];

    public ObservableCollection<ModCategoryViewModel> Categories { get; } = [];

    public ObservableCollection<object> SelectedCategoryItems { get; } = [];

    [ObservableProperty]
    private string _query = string.Empty;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(IsSortedByCategory), nameof(IsSortedByEnabled), nameof(IsSortedByName))]
    private ModCardSort _sort = ModCardSort.Category;

    public bool IsSortedByCategory => Sort == ModCardSort.Category;
    public bool IsSortedByEnabled => Sort == ModCardSort.Enabled;
    public bool IsSortedByName => Sort == ModCardSort.Name;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(IsCardsView), nameof(VisibleSections), nameof(VisibleCategories), nameof(VisibleDetails))]
    private bool _isByCategoryView;

    public bool IsCardsView => !IsByCategoryView;

    // Only the active presentation needs editor controls.
    public IEnumerable<ModSectionViewModel>? VisibleSections => IsCardsView ? Sections : null;
    public IEnumerable<ModCategoryViewModel>? VisibleCategories => IsByCategoryView ? Categories : null;
    public IEnumerable<object>? VisibleDetails => IsByCategoryView ? SelectedCategoryItems : null;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(HasSelectedCategory), nameof(SelectedCategoryTitle), nameof(SelectedCategoryCount))]
    private string? _selectedCategoryKey;

    public bool HasSelectedCategory => SelectedCategoryKey is not null;

    public string SelectedCategoryTitle =>
        Categories.FirstOrDefault(category => category.Key == SelectedCategoryKey)?.Title ?? string.Empty;

    public int SelectedCategoryCount =>
        Categories.FirstOrDefault(category => category.Key == SelectedCategoryKey)?.ModCount ?? 0;

    [ObservableProperty]
    private bool _hasResults = true;

    /// <summary>The page is split into categories, so it gets a row of links to them.</summary>
    [ObservableProperty]
    private bool _hasJumpLinks;

    /// <summary>"12 enabled", with the mods switched on that still need a key.</summary>
    [ObservableProperty]
    private string _summary = string.Empty;

    /// <summary>Builds the cards; call once settings are loaded.</summary>
    public void Load()
    {
        if (_cards.Count > 0)
            return;

        _cards = _source.Cards
            .Select(c => new ModCardViewModel(c, isFull: !c.HasOwnPage, _source, _navigation, _changeSession.Tracker))
            .ToList();

        var cleanupParts = ModPresentation.SceneCleanupMods
            .Select(id => _source.Cards.FirstOrDefault(c => c.ModId == id))
            .OfType<ModCard>()
            .Where(c => c.HasSwitch)
            .Cast<IModSwitch>()
            .ToList();
        if (cleanupParts.Count > 1)
            _sceneCleanup = new ModSwitchGroup(cleanupParts);

        foreach (ModCard card in _source.Cards)
            card.PropertyChanged += OnCardChanged;

        // The classic page's helper for the monitor position, beside the two values it fills in.
        if (_cards.FirstOrDefault(c => c.Card.ModId == "LaunchOnExternalMonitorMod") is { } monitor)
            monitor.Extra = new MonitorPositionViewModel(_source.ModSettings);

        UpdateSummary();
        Rebuild();
        ShowLoaderState(ModLoaderSwitch.State(Constants.RSFolder));
    }

    private void ShowLoaderState(ModLoaderState state)
    {
        _showingLoaderState = true;
        try
        {
            ModsLoaded = state == ModLoaderState.On;
            ModLoaderNote = state switch
            {
                ModLoaderState.Missing => "xinput1_3.dll isn't in the Rocksmith folder. Reinstall RSMods to load the mods.",
                ModLoaderState.OtherProgram => "The xinput1_3.dll in the Rocksmith folder belongs to another program, so it's left alone. Reinstall RSMods to use the mods.",
                _ => string.Empty,
            };
        }
        finally
        {
            _showingLoaderState = false;
        }
    }

    partial void OnModsLoadedChanged(bool value)
    {
        if (!_showingLoaderState && !IsSwitchingLoader)
            _ = SwitchModLoaderAsync(value);
    }

    // The switch shows what's on disk afterwards, so a rename that failed flips it back.
    private async Task SwitchModLoaderAsync(bool on)
    {
        string folder = Constants.RSFolder;
        IsSwitchingLoader = true;
        string? error;
        try
        {
            error = await Task.Run(() => SwitchModLoader(folder, on));
        }
        finally
        {
            ShowLoaderState(await Task.Run(() => ModLoaderSwitch.State(folder)));
            IsSwitchingLoader = false;
        }

        if (error is not null)
            await _dialogs.ShowErrorAsync(error, LoaderTitle);
    }

    // Null when the switch went through, else why it didn't.
    private static string? SwitchModLoader(string folder, bool on)
    {
        if (ModLoaderSwitch.GameIsRunning())
            return "Close Rocksmith 2014 first. The game has RSMods loaded while it runs.";

        try
        {
            ModLoaderSwitch.Set(folder, on);
            return null;
        }
        catch (ModLoaderSwitchException ex)
        {
            return ex.Message;
        }
    }

    /// <summary>Puts every RSMods setting back to its default after asking.</summary>
    [RelayCommand]
    private async Task ResetAllSettingsAsync()
    {
        bool confirmed = await _dialogs.ShowConfirmAsync(
            "Reset every mod setting, key bind, color and RSMods option to its default?\n\n" +
            "RSMods.ini is replaced by a file with only the defaults. This can't be undone.",
            ResetTitle);
        if (!confirmed)
            return;

        // A change still waiting to save would write its old value back over the defaults.
        if (!await _autoSave.FlushAllAsync())
        {
            await _dialogs.ShowErrorAsync("RSMods couldn't save a pending change, so nothing was reset.", ResetTitle);
            return;
        }

        try
        {
            await _settings.ResetToDefaultsAsync(_manifest);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            await _dialogs.ShowErrorAsync(
                $"RSMods.ini couldn't be reset. Close anything that has it open, such as an editor, and try again.\n{ex.Message}",
                ResetTitle);
            return;
        }

        SettingsReset?.Invoke(this, EventArgs.Empty);
    }

    public Task<bool> CaptureKeybindAsync(KeybindRowViewModel row, string frameworkKeyName, KeyCapturePhase phase) =>
        _source.ModSettings.CaptureKeybindAsync(row, frameworkKeyName, phase);

    [RelayCommand]
    private void SortByCategory() => Sort = ModCardSort.Category;

    [RelayCommand]
    private void SortByEnabled() => Sort = ModCardSort.Enabled;

    [RelayCommand]
    private void SortByName() => Sort = ModCardSort.Name;

    [RelayCommand]
    private void ShowCards() => IsByCategoryView = false;

    [RelayCommand]
    private void ShowByCategory() => IsByCategoryView = true;

    partial void OnQueryChanged(string value) => Rebuild();

    partial void OnSortChanged(ModCardSort value)
    {
        // Taken once, so a card doesn't jump away while it's being switched.
        _enabledSnapshot = value == ModCardSort.Enabled ? ModCardCatalog.EnabledSnapshot(_source.Cards) : null;
        Rebuild();
    }

    private void Rebuild()
    {
        Sections.Clear();
        AddSections();
        RebuildCategories();
        HasJumpLinks = Sections.Count > 1;
    }

    private void RebuildCategories()
    {
        string? previousCategory = SelectedCategoryKey;
        string? previousModId = _selectedCategoryMod?.Card.Card.ModId;
        string query = Query.Trim();
        List<ModCardViewModel> matches = _cards.Where(card => card.Card.Matches(query)).ToList();
        IReadOnlyList<ModCard> sorted = ModCardCatalog.Sort(matches.Select(card => card.Card), ModCardSort.Category);

        _selectedCategoryMod = null;
        Categories.Clear();
        AddCategories(sorted, matches);
        RestoreCategorySelection(previousCategory, previousModId);
    }

    private void AddCategories(IReadOnlyList<ModCard> sorted, IReadOnlyList<ModCardViewModel> matches)
    {
        foreach (IGrouping<string, ModCard> group in sorted.GroupBy(card => card.Category))
        {
            List<ModCardViewModel> cards = group
                .Select(card => matches.First(match => match.Card == card))
                .ToList();
            List<ModCategoryModViewModel> mods = cards
                .OrderBy(card => card.Name, StringComparer.CurrentCultureIgnoreCase)
                .Select(card => new ModCategoryModViewModel(card, group.Key, SelectCategoryMod))
                .ToList();

            Categories.Add(new ModCategoryViewModel(
                group.Key,
                ModPresentation.CategoryName(group.Key),
                cards,
                mods,
                SelectCategory));
        }
    }

    private void RestoreCategorySelection(string? previousCategory, string? previousModId)
    {
        string? nextCategory = Categories.FirstOrDefault(category => category.Key == previousCategory)?.Key
            ?? Categories.FirstOrDefault()?.Key;
        SelectedCategoryKey = nextCategory;

        if (nextCategory is not null && previousModId is not null)
        {
            _selectedCategoryMod = Categories.First(category => category.Key == nextCategory).Mods
                .FirstOrDefault(mod => mod.Card.Card.ModId == previousModId);
        }

        UpdateSelectedCategory();
    }

    private void SelectCategory(string categoryKey)
    {
        _selectedCategoryMod = null;
        SelectedCategoryKey = categoryKey;
        UpdateSelectedCategory();
    }

    private void SelectCategoryMod(ModCategoryModViewModel mod)
    {
        _selectedCategoryMod = mod;
        SelectedCategoryKey = mod.CategoryKey;
        UpdateSelectedCategory();
    }

    private void UpdateSelectedCategory()
    {
        ModCategoryViewModel? selected = Categories.FirstOrDefault(category => category.Key == SelectedCategoryKey);
        foreach (ModCategoryViewModel category in Categories)
        {
            category.IsSelected = category == selected;
            foreach (ModCategoryModViewModel mod in category.Mods)
                mod.IsSelected = mod == _selectedCategoryMod;
        }

        OnPropertyChanged(nameof(HasSelectedCategory));
        OnPropertyChanged(nameof(SelectedCategoryTitle));
        OnPropertyChanged(nameof(SelectedCategoryCount));
        SelectedCategoryItems.Clear();
        if (selected is null)
            return;

        foreach (object item in CategoryItems(selected.Cards, Query.Trim()))
            SelectedCategoryItems.Add(item);
    }

    private void AddSections()
    {
        string query = Query.Trim();
        List<ModCardViewModel> matches = _cards.Where(c => c.Card.Matches(query)).ToList();
        HasResults = matches.Count > 0;
        if (matches.Count == 0)
            return;

        // A flat list for the other sorts; a search keeps the categories so a hit shows where it lives.
        if (Sort != ModCardSort.Category && query.Length == 0)
        {
            IReadOnlyList<ModCard> sorted = ModCardCatalog.Sort(matches.Select(c => c.Card), Sort, _enabledSnapshot);
            Sections.Add(CreateSection(null, sorted.Select(c => (object)matches.First(m => m.Card == c)).ToList()));
            return;
        }

        IReadOnlyList<ModCard> byCategory = ModCardCatalog.Sort(matches.Select(c => c.Card), ModCardSort.Category);
        ModCardViewModel Vm(ModCard card) => matches.First(m => m.Card == card);

        foreach (var category in byCategory.Where(c => !c.HasOwnPage).GroupBy(c => c.Category))
        {
            List<ModCardViewModel> cards = category.Select(Vm).ToList();
            Sections.Add(CreateSection(ModPresentation.CategoryName(category.Key), CategoryItems(cards, query)));
        }

        var ownPage = byCategory.Where(c => c.HasOwnPage).Select(c => (object)Vm(c)).ToList();
        if (ownPage.Count > 0)
            Sections.Add(CreateSection(OwnPagesTitle, ownPage));
    }

    private IReadOnlyList<object> CategoryItems(IReadOnlyList<ModCardViewModel> cards, string query)
    {
        var items = new List<object>();
        List<ModCard> cardModels = cards.Select(card => card.Card).ToList();
        if (_sceneCleanup is not null && query.Length == 0)
        {
            List<ModCard> grouped = cardModels.Where(card => ModPresentation.SceneCleanupMods.Contains(card.ModId)).ToList();
            if (grouped.Count > 0)
            {
                items.Add(new ModGroupBlockViewModel(
                    "Scene & highway cleanup",
                    "Hide venue and instrument decorations. Lyrics stays separate.",
                    _sceneCleanup,
                    grouped.OrderBy(card => IndexIn(ModPresentation.SceneCleanupMods, card.ModId))
                        .Select(card => cards.First(viewModel => viewModel.Card == card))
                        .ToList()));
                cardModels = cardModels.Except(grouped).ToList();
            }
        }

        items.AddRange(cardModels.Select(card => cards.First(viewModel => viewModel.Card == card)));
        return items;
    }

    private ModSectionViewModel CreateSection(string? title, IReadOnlyList<object> items) =>
        new(title, items, _collapsedSections);

    private void OnCardChanged(object? sender, PropertyChangedEventArgs e)
    {
        bool summaryChanged = e.PropertyName is nameof(ModCard.IsApplied) or nameof(ModCard.IsOn) or nameof(ModCard.NeedsKey);
        bool categoryStatusChanged = e.PropertyName is nameof(ModCard.IsOn) or nameof(ModCard.NeedsKey);
        if (summaryChanged)
            UpdateSummary();

        if (!categoryStatusChanged)
            return;

        if (sender is ModCard card)
            UpdateCategoryModStatus(card);
    }

    private void UpdateCategoryModStatus(ModCard card)
    {
        foreach (ModCategoryModViewModel mod in Categories.SelectMany(category => category.Mods))
        {
            if (mod.Card.Card == card)
                mod.RefreshStatus();
        }
    }

    private void UpdateSummary()
    {
        int applied = ModCardCatalog.CountApplied(_source.Cards);
        int needKey = ModCardCatalog.CountNeedingKey(_source.Cards);
        Summary = needKey == 0 ? $"{applied} enabled" : $"{applied} enabled · {needKey} switched on, need a key";
    }

    private static int IndexIn(IReadOnlyList<string> list, string id)
    {
        for (int i = 0; i < list.Count; i++)
        {
            if (list[i] == id)
                return i;
        }
        return list.Count;
    }
}

/// <summary>A collapsible heading and the cards (or card groups) under it.</summary>
internal sealed partial class ModSectionViewModel : ObservableObject
{
    private readonly HashSet<string> _collapsedSections;

    public ModSectionViewModel(string? title, IReadOnlyList<object> items, HashSet<string> collapsedSections)
    {
        Title = title;
        Items = items;
        _collapsedSections = collapsedSections;
        _isExpanded = title is null || !collapsedSections.Contains(title);
    }

    public string? Title { get; }
    public bool HasTitle => Title is not null;
    public IReadOnlyList<object> Items { get; }

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(ToggleAutomationName), nameof(ExpandGlyph))]
    private bool _isExpanded;

    public string ToggleAutomationName => IsExpanded ? $"Collapse {Title} category" : $"Expand {Title} category";

    public string ExpandGlyph => IsExpanded ? "▾" : "▸";

    partial void OnIsExpandedChanged(bool value)
    {
        if (Title is null)
            return;

        if (value)
            _collapsedSections.Remove(Title);
        else
            _collapsedSections.Add(Title);
    }

    [RelayCommand]
    private void ToggleExpanded() => IsExpanded = !IsExpanded;
}

/// <summary>A category and its compact mod rows on the left side of the Mods page's category view.</summary>
internal sealed partial class ModCategoryViewModel : ObservableObject
{
    private readonly Action<string> _select;

    public ModCategoryViewModel(string key, string title, IReadOnlyList<ModCardViewModel> cards,
        IReadOnlyList<ModCategoryModViewModel> mods, Action<string> select)
    {
        Key = key;
        Title = title;
        Cards = cards;
        Mods = mods;
        _select = select;
    }

    public string Key { get; }
    public string Title { get; }
    public int ModCount => Cards.Count;
    public IReadOnlyList<ModCardViewModel> Cards { get; }
    public IReadOnlyList<ModCategoryModViewModel> Mods { get; }

    [ObservableProperty]
    private bool _isSelected;

    [RelayCommand]
    private void Select() => _select(Key);
}

/// <summary>A compact mod row that selects its category and keeps its enabled state visible.</summary>
internal sealed partial class ModCategoryModViewModel : ObservableObject
{
    private readonly Action<ModCategoryModViewModel> _select;

    public ModCategoryModViewModel(ModCardViewModel card, string categoryKey, Action<ModCategoryModViewModel> select)
    {
        Card = card;
        CategoryKey = categoryKey;
        _select = select;
    }

    public ModCardViewModel Card { get; }
    public string CategoryKey { get; }
    public string Status => !Card.Card.IsOn ? "Off" : Card.Card.NeedsKey ? "Enabled, needs a key" : "Enabled";

    public void RefreshStatus() => OnPropertyChanged(nameof(Status));

    [ObservableProperty]
    private bool _isSelected;

    [RelayCommand]
    private void Select() => _select(this);
}

/// <summary>Cards under one group switch that is on while any of them is on (Scene &amp; highway cleanup).</summary>
internal sealed class ModGroupBlockViewModel(string title, string description, ModSwitchGroup group, IReadOnlyList<ModCardViewModel> cards)
{
    public string Title { get; } = title;
    public string Description { get; } = description;
    public ModSwitchGroup Group { get; } = group;
    public IReadOnlyList<ModCardViewModel> Cards { get; } = cards;
}

/// <summary>Fills the secondary monitor position from where this window is.</summary>
internal sealed class MonitorPositionViewModel(ModSettingsViewModel modSettings)
{
    public ModSettingsViewModel ModSettings { get; } = modSettings;
}
