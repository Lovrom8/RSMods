#nullable enable
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Linq;
using System.Threading.Tasks;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Core;
using RSMods.Core.Settings;
using RSMods.Core.Util;
using RSMods.Data;
using RSMods.Services;
using RSMods.Util;

namespace RSMods.ViewModels;

/// <summary>
/// The v2 Mods page: every mod on one list, by category by default. Mods edited here show their switches,
/// values and keys; mods set up on their own page keep their switch and link there. Changes take effect as they
/// are made, through the same settings Mod Settings edits.
/// </summary>
internal sealed partial class ModsPageViewModel : ObservableObject, IKeybindOwner
{
    private const string OwnPagesTitle = "Set up on their own page";

    private const string LoaderTitle = "RSMods loader";

    private readonly ModCardSource _source;
    private readonly INavigationService _navigation;
    private readonly IDialogService _dialogs;
    private readonly ChangeSessionViewModel _changeSession;
    private readonly SettingsService _settings;
    private readonly DebouncedSaver _hiddenModsSaver;
    private readonly HashSet<string> _collapsedSections = new(StringComparer.Ordinal);
    private List<ModCardViewModel> _cards = [];
    private List<ModSectionViewModel> _allSections = [];
    private List<ModCategoryViewModel> _allCategories = [];
    private HiddenMods? _hiddenMods;
    private ModSwitchGroup? _sceneCleanup;
    private IReadOnlySet<string>? _enabledSnapshot;
    private bool _showingLoaderState;
    private ModCategoryModViewModel? _selectedCategoryMod;

    public ModsPageViewModel(ModCardSource source, INavigationService navigation, IDialogService dialogs,
        ChangeSessionViewModel changeSession, SettingsService settings, AutoSaveService autoSave)
    {
        _source = source;
        _navigation = navigation;
        _dialogs = dialogs;
        _changeSession = changeSession;
        _settings = settings;

        // A failed save stays pending: closing RSMods tries it again and says why it fails.
        _hiddenModsSaver = autoSave.Create(SaveHiddenModsAsync, _ => { });
    }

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

    /// <summary>The page is split into categories, so it gets a row of links to them.</summary>
    [ObservableProperty]
    private bool _hasJumpLinks;

    /// <summary>"12 enabled", with the mods switched on that still need a key.</summary>
    [ObservableProperty]
    private string _summary = string.Empty;

    /// <summary>The page lists the hidden mods in their usual places, until RSMods closes.</summary>
    public bool ShowsHiddenMods => _hiddenMods?.ShowAll == true;

    public bool HasHiddenMods => _hiddenMods?.Count > 0;

    public string HiddenModsLabel
    {
        get
        {
            int count = _hiddenMods?.Count ?? 0;
            string mods = count == 1 ? "mod" : "mods";
            return ShowsHiddenMods ? $"Hide {count} {mods} again" : $"Show {count} hidden {mods}";
        }
    }

    /// <summary>Builds the cards; call once settings are loaded.</summary>
    public void Load()
    {
        _source.RefreshFullscreen();

        if (_cards.Count > 0)
            return;

        _hiddenMods = new HiddenMods(_source.Cards);
        _hiddenMods.Load(RsModsSettings.GUISettings.HiddenMods);

        _cards = _source.Cards
            .Select(c => new ModCardViewModel(c, isFull: !c.HasOwnPage, _source, _navigation, _changeSession.Tracker,
                hiddenMods: _hiddenMods))
            .ToList();

        var cleanupParts = ModPresentation.SceneCleanupMods
            .Select(id => _source.Cards.FirstOrDefault(c => c.ModId == id))
            .OfType<ModCard>()
            .Where(c => c.HasSwitch)
            .Cast<IModSwitch>()
            .ToList();
        if (cleanupParts.Count > 1)
            _sceneCleanup = new ModSwitchGroup(cleanupParts, part => part is ModCard card && _hiddenMods.IsHidden(card));

        foreach (ModCard card in _source.Cards)
            card.PropertyChanged += OnCardChanged;

        // The classic page's helper for the monitor position, beside the two values it fills in.
        if (_cards.FirstOrDefault(c => c.Card.ModId == "LaunchOnExternalMonitorMod") is { } monitor)
            monitor.Extra = new MonitorPositionViewModel(_source.ModSettings);

        UpdateSummary();
        BuildSections();
        BuildCategories();
        RefreshLists();

        _hiddenMods.Changed += OnHiddenModsChanged;
        SaveHiddenMods();
        ShowLoaderState(ModLoaderSwitch.State(Constants.RSFolder));
    }

    /// <summary>Rereads the hidden mods after RSMods.ini changed underneath the page.</summary>
    public void ReloadHiddenMods() => _hiddenMods?.Load(RsModsSettings.GUISettings.HiddenMods);

    [RelayCommand]
    private void ToggleHiddenMods()
    {
        if (_hiddenMods is not null)
            _hiddenMods.ShowAll = !_hiddenMods.ShowAll;
    }

    /// <summary>Lists a hidden mod that a search result or the Hotkeys page leads to, without unhiding it.</summary>
    public void RevealHidden(ModCard card) => _hiddenMods?.Reveal(card);

    /// <summary>Takes the mod listed by <see cref="RevealHidden"/> off the page again.</summary>
    public void EndReveal() => _hiddenMods?.EndReveal();

    private void OnHiddenModsChanged(object? sender, EventArgs e)
    {
        RefreshLists();
        SaveHiddenMods();
    }

    private void SaveHiddenMods()
    {
        if (_hiddenMods?.Stored != RsModsSettings.GUISettings.HiddenMods)
            _hiddenModsSaver.Request();
    }

    private Task SaveHiddenModsAsync()
    {
        RsModsSettings.GUISettings.HiddenMods = _hiddenMods?.Stored ?? string.Empty;
        return _settings.SaveAsync();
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

    partial void OnSortChanged(ModCardSort value)
    {
        // Taken once, so a card doesn't jump away while it's being switched.
        _enabledSnapshot = value == ModCardSort.Enabled ? ModCardCatalog.EnabledSnapshot(_source.Cards) : null;
        BuildSections();
        RefreshLists();
    }

    // The lists hold every mod once built; this shows the ones that aren't hidden and leaves the rest of the page as
    // it is, so hiding a card doesn't rebuild the others or lose the scroll position.
    private void RefreshLists()
    {
        foreach (ModSectionViewModel section in _allSections)
            section.Refresh();
        ListSync.Update(Sections, _allSections.Where(section => section.Items.Count > 0).ToList());
        HasJumpLinks = Sections.Count > 1;

        foreach (ModCategoryViewModel category in _allCategories)
            category.Refresh();
        ListSync.Update(Categories, _allCategories.Where(category => category.ModCount > 0).ToList());
        KeepCategorySelection();

        foreach (ModCardViewModel card in _cards)
            card.RefreshHidden();

        OnPropertyChanged(nameof(HasHiddenMods));
        OnPropertyChanged(nameof(ShowsHiddenMods));
        OnPropertyChanged(nameof(HiddenModsLabel));
    }

    private void BuildCategories()
    {
        IReadOnlyList<ModCard> sorted = ModCardCatalog.Sort(_cards.Select(card => card.Card), ModCardSort.Category);
        foreach (IGrouping<string, ModCard> group in sorted.GroupBy(card => card.Category))
        {
            List<ModCardViewModel> cards = group.Select(ViewModelFor).ToList();
            List<ModCategoryModViewModel> mods = cards
                .OrderBy(card => card.Name, StringComparer.CurrentCultureIgnoreCase)
                .Select(card => new ModCategoryModViewModel(card, group.Key, SelectCategoryMod))
                .ToList();

            _allCategories.Add(new ModCategoryViewModel(
                group.Key,
                ModPresentation.CategoryName(group.Key),
                CategoryItems(cards),
                mods,
                SelectCategory));
        }
    }

    // Hiding a category's last mod takes the category away, so another one is shown.
    private void KeepCategorySelection()
    {
        if (Categories.All(category => category.Key != SelectedCategoryKey))
            SelectedCategoryKey = Categories.FirstOrDefault()?.Key;
        if (_selectedCategoryMod is { Card.IsListed: false })
            _selectedCategoryMod = null;

        UpdateSelectedCategory();
    }

    private ModCardViewModel ViewModelFor(ModCard card) => _cards.First(viewModel => viewModel.Card == card);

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
        ListSync.Update(SelectedCategoryItems, selected?.Items ?? []);
    }

    private void BuildSections()
    {
        _allSections = [];
        Sections.Clear();

        if (Sort != ModCardSort.Category)
        {
            IReadOnlyList<ModCard> sorted = ModCardCatalog.Sort(
                _cards.Select(card => card.Card), Sort, _enabledSnapshot);
            _allSections.Add(CreateSection(null, sorted.Select(card => (object)ViewModelFor(card)).ToList()));
            return;
        }

        IReadOnlyList<ModCard> byCategory = ModCardCatalog.Sort(
            _cards.Select(card => card.Card), ModCardSort.Category);

        foreach (var category in byCategory.Where(c => !c.HasOwnPage).GroupBy(c => c.Category))
        {
            List<ModCardViewModel> cards = category.Select(ViewModelFor).ToList();
            _allSections.Add(CreateSection(ModPresentation.CategoryName(category.Key), CategoryItems(cards)));
        }

        var ownPage = byCategory.Where(c => c.HasOwnPage).Select(c => (object)ViewModelFor(c)).ToList();
        if (ownPage.Count > 0)
            _allSections.Add(CreateSection(OwnPagesTitle, ownPage));
    }

    private IReadOnlyList<object> CategoryItems(IReadOnlyList<ModCardViewModel> cards)
    {
        var items = new List<object>();
        List<ModCard> cardModels = cards.Select(card => card.Card).ToList();
        if (_sceneCleanup is not null)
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
    private readonly IReadOnlyList<object> _allItems;
    private readonly HashSet<string> _collapsedSections;

    public ModSectionViewModel(string? title, IReadOnlyList<object> allItems, HashSet<string> collapsedSections)
    {
        Title = title;
        _allItems = allItems;
        _collapsedSections = collapsedSections;
        _isExpanded = title is null || !collapsedSections.Contains(title);
    }

    public string? Title { get; }
    public bool HasTitle => Title is not null;

    /// <summary>The cards and card groups the page lists.</summary>
    public ObservableCollection<object> Items { get; } = [];

    public void Refresh() => ListSync.Update(Items, ListedItems.Of(_allItems));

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
    private readonly IReadOnlyList<object> _allItems;
    private readonly IReadOnlyList<ModCategoryModViewModel> _allMods;
    private readonly Action<string> _select;

    public ModCategoryViewModel(string key, string title, IReadOnlyList<object> allItems,
        IReadOnlyList<ModCategoryModViewModel> allMods, Action<string> select)
    {
        Key = key;
        Title = title;
        _allItems = allItems;
        _allMods = allMods;
        _select = select;
    }

    public string Key { get; }
    public string Title { get; }

    /// <summary>The mods listed under the category; hidden ones aren't counted.</summary>
    public int ModCount => Mods.Count;
    public ObservableCollection<ModCategoryModViewModel> Mods { get; } = [];

    /// <summary>The cards and card groups shown while the category is selected.</summary>
    public IReadOnlyList<object> Items { get; private set; } = [];

    public void Refresh()
    {
        Items = ListedItems.Of(_allItems);
        ListSync.Update(Mods, _allMods.Where(mod => mod.Card.IsListed).ToList());
        OnPropertyChanged(nameof(ModCount));
    }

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
internal sealed class ModGroupBlockViewModel(string title, string description, ModSwitchGroup group, IReadOnlyList<ModCardViewModel> allCards)
{
    public string Title { get; } = title;
    public string Description { get; } = description;
    public ModSwitchGroup Group { get; } = group;

    /// <summary>The group's cards the page lists; without any, the group isn't listed either.</summary>
    public ObservableCollection<ModCardViewModel> Cards { get; } = [];

    public void Refresh() => ListSync.Update(Cards, allCards.Where(card => card.IsListed).ToList());
}

/// <summary>Picks the cards and card groups the Mods page lists, leaving out hidden mods.</summary>
internal static class ListedItems
{
    public static IReadOnlyList<object> Of(IReadOnlyList<object> items)
    {
        foreach (ModGroupBlockViewModel group in items.OfType<ModGroupBlockViewModel>())
            group.Refresh();

        return items.Where(IsListed).ToList();
    }

    private static bool IsListed(object item) => item switch
    {
        ModCardViewModel card => card.IsListed,
        ModGroupBlockViewModel group => group.Cards.Count > 0,
        _ => true,
    };
}

/// <summary>Fills the secondary monitor position from where this window is.</summary>
internal sealed class MonitorPositionViewModel(ModSettingsViewModel modSettings)
{
    public ModSettingsViewModel ModSettings { get; } = modSettings;
}
