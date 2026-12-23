#nullable enable
using System.Collections.Generic;
using System.ComponentModel;
using System.Linq;
using CommunityToolkit.Mvvm.ComponentModel;

namespace RSMods.Core.Settings;

/// <summary>
/// One DLL mod on the v2 pages: a card whose switch is its state (Beat Saber manager style, no Apply step). A mod
/// with one switch uses it as the card's switch; a mod with several (Riff Repeater) gets a group switch that is on
/// while any part is on (<see cref="ModSwitchGroup"/>). Values and key binds stay with the entry they belong to.
/// </summary>
public sealed class ModCard : ObservableObject, IModSwitch
{
    private readonly ModSwitchGroup? _group;

    public ModCard(string modId, string name, string? description, ModPlacement placement, IReadOnlyList<ModCardEntry> entries)
    {
        ModId = modId;
        Name = name;
        Description = description;
        Placement = placement;
        Entries = entries;
        Switches = entries.Where(e => e.CanSwitch).ToList();

        if (Switches.Count > 1)
        {
            _group = new ModSwitchGroup(Switches.Cast<IModSwitch>().ToList());
            _group.PropertyChanged += (_, _) => OnPropertyChanged(nameof(IsOn));
        }

        foreach (ModCardEntry entry in entries)
            entry.PropertyChanged += OnEntryChanged;
    }

    /// <summary>The DLL mod id the manifest names (for example RiffRepeaterMod).</summary>
    public string ModId { get; }
    public string Name { get; }
    public string? Description { get; }
    public bool HasDescription => !string.IsNullOrWhiteSpace(Description);
    public ModPlacement Placement { get; }

    /// <summary>The community plugin the mod comes from; null for RSMods' own mods.</summary>
    public string? PluginId { get; init; }
    public string? CommunityLabel => ModPresentation.CommunityLabel(PluginId);

    /// <summary>The Mods list category; own-page mods keep theirs for search and the flat sorts.</summary>
    public string Category => Placement.Category;
    public string CategoryName => ModPresentation.CategoryName(Placement.Category);

    public IReadOnlyList<ModCardEntry> Entries { get; }
    public IReadOnlyList<ModCardEntry> Switches { get; }

    public bool HasSwitch => Switches.Count > 0;

    /// <summary>Several switches under one card: each entry shows its own, the card shows the group's.</summary>
    public bool IsGroup => _group is not null;

    /// <summary>Set up on a page of its own; the Mods list links there.</summary>
    public bool HasOwnPage => Placement.Page != ModPage.Mods;

    /// <summary>
    /// The Mods list shows the switch of an own-page mod only when it has exactly one and the page has nothing
    /// that changes what the switch means; the others keep their Open link only.
    /// </summary>
    public bool IsLinkOnly =>
        HasOwnPage && (Switches.Count != 1 || ModPresentation.LinkOnlyMods.Contains(ModId) || Entries.Any(e => !e.CanSwitch));

    /// <summary>Whether the Mods list shows the card's switch.</summary>
    public bool ShowsSwitchOnList => HasSwitch && !IsLinkOnly;

    /// <summary>The one entry whose switch is the card's; null for groups and cards without a switch.</summary>
    public ModCardEntry? SingleSwitch => Switches.Count == 1 ? Switches[0] : null;

    /// <summary>On while any part is on; a card without a switch is on while any entry is (Force Re-Enumeration).</summary>
    public bool IsOn
    {
        get => _group?.IsOn ?? (Switches.Count == 1 ? Switches[0].IsOn : Entries.Any(e => e.IsOn));
        set
        {
            if (_group is not null)
                _group.IsOn = value;
            else if (Switches.Count == 1)
                Switches[0].IsOn = value;
        }
    }

    /// <summary>Some switched-on entry waits for a key.</summary>
    public bool NeedsKey => Entries.Any(e => e.NeedsKey);

    /// <summary>The first entry that waits for a key, for the card's note.</summary>
    public ModCardEntry? EntryNeedingKey => Entries.FirstOrDefault(e => e.NeedsKey);

    /// <summary>
    /// Does something in the game: on, and at least one switched-on entry doesn't wait for a key. A mod switched
    /// on with no key isn't counted as applied.
    /// </summary>
    public bool IsApplied => Entries.Any(e => e.IsOn && !e.NeedsKey);

    public bool Matches(string? query)
    {
        if (string.IsNullOrWhiteSpace(query))
            return true;
        string q = query.Trim();
        return ModCardEntry.Contains(Name, q) || ModCardEntry.Contains(Description, q) ||
               ModCardEntry.Contains(CategoryName, q) || Entries.Any(e => e.Matches(q));
    }

    private void OnEntryChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(ModCardEntry.IsOn))
        {
            if (_group is null)
                OnPropertyChanged(nameof(IsOn));
            OnPropertyChanged(nameof(IsApplied));
        }
        else if (e.PropertyName == nameof(ModCardEntry.NeedsKey))
        {
            OnPropertyChanged(nameof(NeedsKey));
            OnPropertyChanged(nameof(EntryNeedingKey));
            OnPropertyChanged(nameof(IsApplied));
        }
    }
}
