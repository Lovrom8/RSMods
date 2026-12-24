#nullable enable
using System.Collections.Generic;
using System.Collections.ObjectModel;

namespace RSMods.Core.Util;

/// <summary>Brings a list shown on a page up to date without rebuilding the items that stay.</summary>
public static class ListSync
{
    /// <summary>
    /// Makes <paramref name="shown"/> equal to <paramref name="wanted"/>. Items in both keep their place, and so
    /// their controls and the page's scroll position, as long as both lists have them in the same order.
    /// </summary>
    public static void Update<T>(ObservableCollection<T> shown, IReadOnlyList<T> wanted)
    {
        var staying = new HashSet<T>(wanted);
        for (int i = shown.Count - 1; i >= 0; i--)
        {
            if (!staying.Contains(shown[i]))
                shown.RemoveAt(i);
        }

        for (int i = 0; i < wanted.Count; i++)
        {
            if (i == shown.Count || !Equals(shown[i], wanted[i]))
                shown.Insert(i, wanted[i]);
        }

        // Left over only when the order changed.
        while (shown.Count > wanted.Count)
            shown.RemoveAt(shown.Count - 1);
    }
}
