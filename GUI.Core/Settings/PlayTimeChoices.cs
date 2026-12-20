#nullable enable
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;

namespace RSMods.Core.Settings;

/// <summary>One play time on Nonstop Play's PLAY TIME slider: a length in minutes, or no limit.</summary>
public readonly record struct PlayTimeChoice(int Minutes, bool IsNoLimit)
{
    public static PlayTimeChoice NoLimit => new(0, true);

    /// <summary>The text the slider shows: whole hours from two hours up read as hours, the rest as minutes.</summary>
    public string Label
    {
        get
        {
            if (IsNoLimit)
                return "No limit";
            if (Minutes >= 120 && Minutes % 60 == 0)
                return $"{Minutes / 60} hours";
            return Minutes == 1 ? "1 minute" : $"{Minutes} minutes";
        }
    }

    /// <summary>The form the list is saved in: minutes, and 0 for no limit.</summary>
    public string Text => IsNoLimit ? "0" : Minutes.ToString(CultureInfo.InvariantCulture);
}

/// <summary>
/// Reads the Nonstop Play time list the way the DLL does (NonStopPlayLengthPolicy.hpp): comma-separated minutes, where 0
/// means no limit. Keep the two in step.
/// </summary>
public static class PlayTimeChoices
{
    /// <summary>The choices the game ships with: 5 to 90 minutes in steps of 5.</summary>
    public const string GameDefault = "5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90";

    /// <summary>The slider holds at most this many choices.</summary>
    public const int MaxChoices = 31;

    public const int MaxMinutes = 24 * 60;

    /// <summary>The list's entries as written, trimmed, without empty ones.</summary>
    public static IReadOnlyList<string> SplitEntries(string? text) =>
        (text ?? "").Split(',').Select(TrimBlanks).Where(entry => entry.Length > 0).ToList();

    public static string JoinEntries(IEnumerable<string> entries) =>
        string.Join(", ", entries.Select(TrimBlanks).Where(entry => entry.Length > 0));

    /// <summary>
    /// One entry as a play time: whole minutes from 1 to 24 hours, or 0 for no limit. Like the DLL, only ASCII blanks
    /// are trimmed, leading zeros are fine, and a number over 100000 is not read.
    /// </summary>
    public static bool TryParseEntry(string? entry, out PlayTimeChoice choice)
    {
        choice = default;
        string text = TrimBlanks(entry ?? "");
        if (text.Length == 0)
            return false;

        int minutes = 0;
        foreach (char c in text)
        {
            if (c is < '0' or > '9')
                return false;
            minutes = minutes * 10 + (c - '0');
            if (minutes > 100000)
                return false;
        }

        if (minutes == 0)
        {
            choice = PlayTimeChoice.NoLimit;
            return true;
        }
        if (minutes > MaxMinutes)
            return false;

        choice = new PlayTimeChoice(minutes, false);
        return true;
    }

    // Space, tab and the line and page breaks: the set the DLL trims.
    private static string TrimBlanks(string text) => text.Trim(' ', '\t', '\n', '\v', '\f', '\r');

    /// <summary>
    /// The choices in slider order: by length, no limit last. Entries that aren't play times and repeats are dropped,
    /// and only the first <see cref="MaxChoices"/> are kept. Empty means the game uses its own choices.
    /// </summary>
    public static IReadOnlyList<PlayTimeChoice> Parse(string? text)
    {
        var minutes = new SortedSet<int>();
        bool noLimit = false;

        foreach (string entry in (text ?? "").Split(','))
        {
            if (!TryParseEntry(entry, out PlayTimeChoice choice))
                continue;
            if (choice.IsNoLimit)
                noLimit = true;
            else
                minutes.Add(choice.Minutes);
        }

        var choices = minutes.Select(value => new PlayTimeChoice(value, false)).ToList();
        if (noLimit)
            choices.Add(PlayTimeChoice.NoLimit);
        return choices.Take(MaxChoices).ToList();
    }
}
