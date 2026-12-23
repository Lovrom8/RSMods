#nullable enable
using System;
using System.Collections.Generic;
using System.Linq;

namespace RSMods.Core.Settings;

public enum ModCardSort
{
    /// <summary>The Mods list categories in their order, then the mods set up on their own page.</summary>
    Category,
    /// <summary>Mods that were on when the sort was picked first, then by name.</summary>
    Enabled,
    Name,
}

/// <summary>
/// Builds the v2 mod cards: one per DLL mod the manifest declares, holding the entries
/// <see cref="ModCatalog"/> grouped, placed by <see cref="ModPresentation"/>.
/// </summary>
public static class ModCardCatalog
{
    public static IReadOnlyList<ModCard> Build(IReadOnlyList<SettingDescriptor> manifestOrder, IReadOnlyList<ModEntryViewModel> entries)
    {
        var position = new Dictionary<string, int>(StringComparer.OrdinalIgnoreCase);
        for (int i = 0; i < manifestOrder.Count; i++)
            position.TryAdd(manifestOrder[i].Key, i);

        var entriesByMod = entries
            .Where(e => e.Root.Descriptor.Mod is not null && !ModPresentation.HiddenSettings.Contains(e.Key))
            .GroupBy(e => e.Root.Descriptor.Mod!, StringComparer.Ordinal)
            .ToDictionary(g => g.Key, g => g.ToList(), StringComparer.Ordinal);

        var cards = new List<ModCard>();
        foreach (SettingDescriptor first in manifestOrder.Where(d => d.Mod is not null).DistinctBy(d => d.Mod, StringComparer.Ordinal))
        {
            string modId = first.Mod!;
            List<ModEntryViewModel> modEntries = entriesByMod.TryGetValue(modId, out var list) ? list : [];
            IReadOnlyList<string> order = ModPresentation.EntryOrder.TryGetValue(modId, out var o) ? o : [];

            List<ModCardEntry> cardEntries = modEntries
                .OrderBy(e => IndexOf(order, e.Key))
                .ThenBy(e => position.TryGetValue(e.Key, out int p) ? p : int.MaxValue)
                .Select(e => ToCardEntry(e, modEntries.Count))
                .ToList();

            string name = ModPresentation.ModNames.TryGetValue(modId, out string? n) ? n
                : cardEntries.FirstOrDefault()?.Title ?? modId;
            string? description = ModPresentation.ModDescriptions.TryGetValue(modId, out string? d) ? d
                : cardEntries.FirstOrDefault()?.Description;

            ModPlacement placement = first.PluginId is null
                ? ModPresentation.PlacementFor(modId)
                : ModPresentation.CommunityPlacement(modId);
            cards.Add(new ModCard(modId, name, description, placement, cardEntries) { PluginId = first.PluginId });
        }

        return cards;
    }

    /// <summary>
    /// The cards in the given order. <paramref name="enabledSnapshot"/> holds the mods that were on when the
    /// Enabled sort was picked, so a card doesn't jump away while it is being switched.
    /// </summary>
    public static IReadOnlyList<ModCard> Sort(IEnumerable<ModCard> cards, ModCardSort sort, IReadOnlySet<string>? enabledSnapshot = null) =>
        sort switch
        {
            ModCardSort.Name => cards.OrderBy(c => c.Name, StringComparer.CurrentCultureIgnoreCase).ToList(),
            ModCardSort.Enabled => cards
                .OrderByDescending(c => enabledSnapshot?.Contains(c.ModId) ?? c.IsOn)
                .ThenBy(c => c.Name, StringComparer.CurrentCultureIgnoreCase)
                .ToList(),
            _ => cards
                .OrderBy(c => c.HasOwnPage)
                .ThenBy(c => c.Placement.CategoryOrder)
                .ThenBy(c => c.HasOwnPage ? c.Placement.PageOrder : 0)
                .ThenBy(c => ModPresentation.PlacementIndex(c.ModId))
                .ToList(),
        };

    /// <summary>The mods on now, for <see cref="Sort"/>.</summary>
    public static IReadOnlySet<string> EnabledSnapshot(IEnumerable<ModCard> cards) =>
        cards.Where(c => c.IsOn).Select(c => c.ModId).ToHashSet(StringComparer.Ordinal);

    /// <summary>Mods that act in the game; a mod switched on without the key it needs isn't counted.</summary>
    public static int CountApplied(IEnumerable<ModCard> cards) => cards.Count(c => c.IsApplied);

    /// <summary>Mods switched on that do nothing until a key is set.</summary>
    public static int CountNeedingKey(IEnumerable<ModCard> cards) => cards.Count(c => c.IsOn && !c.IsApplied);

    private static ModCardEntry ToCardEntry(ModEntryViewModel entry, int entriesInMod)
    {
        // A lone entry is the card itself; its title and description would repeat the card's.
        if (ModPresentation.Entries.TryGetValue(entry.Key, out var text))
            return new ModCardEntry(entry, text.Name, text.Description);
        return new ModCardEntry(entry, entry.Title, entriesInMod > 1 ? FirstLine(entry.Description ?? entry.Root.Hint) : null);
    }

    private static string? FirstLine(string? text) =>
        string.IsNullOrWhiteSpace(text) ? null : text.Split('\n')[0].Trim();

    private static int IndexOf(IReadOnlyList<string> list, string key)
    {
        for (int i = 0; i < list.Count; i++)
        {
            if (string.Equals(list[i], key, StringComparison.OrdinalIgnoreCase))
                return i;
        }
        return list.Count;
    }
}
