#nullable enable
using System;
using System.Collections.Generic;
using System.Linq;

namespace RSMods.Core.Settings;

public enum ModSearchKind
{
    Mod,
    Setting,
    Hotkey,
}

/// <summary>
/// One search result over the mod cards: a mod, one of its settings (an entry or a value) or one of its key binds.
/// <see cref="Entry"/> and <see cref="Field"/> say which setting; <see cref="KeybindIndex"/> is the position in
/// <see cref="ModCardEntry.Keybinds"/> of a hotkey.
/// </summary>
public sealed record ModSearchHit(
    ModSearchKind Kind,
    string Title,
    string Hint,
    int Rank,
    ModCard Card,
    ModCardEntry? Entry = null,
    SettingFieldViewModel? Field = null,
    int KeybindIndex = -1);

/// <summary>
/// The text matching of the global search. Every word of the query has to appear somewhere in the item; the rank
/// says how well the title matches, best first.
/// </summary>
public static class SearchMatch
{
    public const int NoMatch = -1;

    /// <summary>0 title starts with the query, 1 a word of it does, 2 title contains it, 3 only the other texts match.</summary>
    public static int Rank(string? query, string? title, params string?[] other)
    {
        string[] words = query?.Split(' ', StringSplitOptions.RemoveEmptyEntries) ?? [];
        string q = string.Join(' ', words);
        if (q.Length == 0)
            return NoMatch;

        string all = string.Join(' ', other.Prepend(title).Where(t => !string.IsNullOrWhiteSpace(t)));
        foreach (string word in words)
        {
            if (!all.Contains(word, StringComparison.CurrentCultureIgnoreCase))
                return NoMatch;
        }

        if (title is null)
            return 3;
        if (title.StartsWith(q, StringComparison.CurrentCultureIgnoreCase))
            return 0;
        if (title.Split(' ', '-', '/', '(').Any(w => w.StartsWith(q, StringComparison.CurrentCultureIgnoreCase)))
            return 1;
        return title.Contains(q, StringComparison.CurrentCultureIgnoreCase) ? 2 : 3;
    }
}

/// <summary>Finds mods, their settings and their hotkeys for the global search.</summary>
public static class ModSearch
{
    public static IReadOnlyList<ModSearchHit> Find(IEnumerable<ModCard> cards, string? query)
    {
        var hits = new List<ModSearchHit>();
        if (string.IsNullOrWhiteSpace(query))
            return hits;

        foreach (ModCard card in cards)
        {
            string hint = card.Description ?? card.CategoryName;
            int rank = SearchMatch.Rank(query, card.Name, card.Description, card.CategoryName);
            if (rank >= 0)
                hits.Add(new ModSearchHit(ModSearchKind.Mod, card.Name, hint, rank, card));

            foreach (ModCardEntry entry in card.Entries)
            {
                // The only entry of a card is the mod itself; only the parts of a multi-entry card are settings.
                if (card.Entries.Count > 1 &&
                    !string.Equals(entry.Title, card.Name, StringComparison.CurrentCultureIgnoreCase) &&
                    SearchMatch.Rank(query, entry.Title, entry.Description) is var entryRank and >= 0)
                    hits.Add(new ModSearchHit(ModSearchKind.Setting, entry.Title, card.Name, entryRank, card, entry));

                foreach (SettingFieldViewModel field in entry.Values)
                {
                    string label = ModPresentation.FieldLabel(field);
                    if (SearchMatch.Rank(query, label, field.Hint) is var fieldRank and >= 0)
                        hits.Add(new ModSearchHit(ModSearchKind.Setting, label, card.Name, fieldRank, card, entry, field));
                }

                for (int i = 0; i < entry.Keybinds.Count; i++)
                {
                    if (SearchMatch.Rank(query, entry.Keybinds[i].Label) is var keyRank and >= 0)
                        hits.Add(new ModSearchHit(ModSearchKind.Hotkey, entry.Keybinds[i].Label, card.Name, keyRank, card, entry, null, i));
                }
            }
        }

        return hits;
    }
}
