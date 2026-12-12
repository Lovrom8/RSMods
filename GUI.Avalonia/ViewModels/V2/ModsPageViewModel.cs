#nullable enable
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Linq;
using System.Threading.Tasks;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Core.Settings;
using RSMods.Services;

namespace RSMods.ViewModels;

/// <summary>
/// The v2 Mods page: every mod on one list, by category by default. Mods edited here show their switches,
/// values and keys; mods set up on their own page keep their switch and link there. Changes save as they are
/// made, through the same settings Mod Settings edits.
/// </summary>
internal sealed partial class ModsPageViewModel : ObservableObject, IKeybindOwner
{
    private const string OwnPagesTitle = "Set up on their own page";

    private readonly ModCardSource _source;
    private readonly INavigationService _navigation;
    private List<ModCardViewModel> _cards = [];
    private ModSwitchGroup? _sceneCleanup;
    private IReadOnlySet<string>? _enabledSnapshot;

    public ModsPageViewModel(ModCardSource source, INavigationService navigation)
    {
        _source = source;
        _navigation = navigation;
    }

    public ObservableCollection<ModSectionViewModel> Sections { get; } = [];

    [ObservableProperty]
    private string _query = string.Empty;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(IsSortedByCategory), nameof(IsSortedByEnabled), nameof(IsSortedByName))]
    private ModCardSort _sort = ModCardSort.Category;

    public bool IsSortedByCategory => Sort == ModCardSort.Category;
    public bool IsSortedByEnabled => Sort == ModCardSort.Enabled;
    public bool IsSortedByName => Sort == ModCardSort.Name;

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
            .Select(c => new ModCardViewModel(c, isFull: !c.HasOwnPage, _source, _navigation))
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
    }

    public Task<bool> CaptureKeybindAsync(KeybindRowViewModel row, string frameworkKeyName, KeyCapturePhase phase) =>
        _source.ModSettings.CaptureKeybindAsync(row, frameworkKeyName, phase);

    [RelayCommand]
    private void SortByCategory() => Sort = ModCardSort.Category;

    [RelayCommand]
    private void SortByEnabled() => Sort = ModCardSort.Enabled;

    [RelayCommand]
    private void SortByName() => Sort = ModCardSort.Name;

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
        HasJumpLinks = Sections.Count > 1;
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
            Sections.Add(new ModSectionViewModel(null, sorted.Select(c => (object)matches.First(m => m.Card == c)).ToList()));
            return;
        }

        IReadOnlyList<ModCard> byCategory = ModCardCatalog.Sort(matches.Select(c => c.Card), ModCardSort.Category);
        ModCardViewModel Vm(ModCard card) => matches.First(m => m.Card == card);

        foreach (var category in byCategory.Where(c => !c.HasOwnPage).GroupBy(c => c.Category))
        {
            var items = new List<object>();
            var cards = category.ToList();
            if (_sceneCleanup is not null && query.Length == 0)
            {
                var grouped = cards.Where(c => ModPresentation.SceneCleanupMods.Contains(c.ModId)).ToList();
                if (grouped.Count > 0)
                {
                    items.Add(new ModGroupBlockViewModel(
                        "Scene & highway cleanup",
                        "Hide venue and instrument decorations. Lyrics stays separate.",
                        _sceneCleanup,
                        grouped.OrderBy(c => IndexIn(ModPresentation.SceneCleanupMods, c.ModId)).Select(Vm).ToList()));
                    cards = cards.Except(grouped).ToList();
                }
            }
            items.AddRange(cards.Select(Vm));
            Sections.Add(new ModSectionViewModel(ModPresentation.CategoryName(category.Key), items));
        }

        var ownPage = byCategory.Where(c => c.HasOwnPage).Select(c => (object)Vm(c)).ToList();
        if (ownPage.Count > 0)
            Sections.Add(new ModSectionViewModel(OwnPagesTitle, ownPage));
    }

    private void OnCardChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName is nameof(ModCard.IsApplied) or nameof(ModCard.IsOn) or nameof(ModCard.NeedsKey))
            UpdateSummary();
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

/// <summary>A heading and the cards (or card groups) under it; no heading for the flat sorts.</summary>
internal sealed class ModSectionViewModel(string? title, IReadOnlyList<object> items)
{
    public string? Title { get; } = title;
    public bool HasTitle => Title is not null;
    public IReadOnlyList<object> Items { get; } = items;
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
