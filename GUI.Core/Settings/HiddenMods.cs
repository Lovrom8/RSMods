#nullable enable
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Linq;

namespace RSMods.Core.Settings;

/// <summary>
/// The mods the player took off the Mods page. Hiding only changes what the page lists: it never touches a mod's
/// switch or settings. Only a mod that is off can be hidden, and switching one on, from any page or from the game,
/// takes it off the hidden list, so no mod acts in the game without its card on the page.
/// </summary>
public sealed class HiddenMods
{
    private const char Separator = ',';

    private readonly IReadOnlyList<ModCard> _cards;
    private readonly HashSet<string> _ids = new(StringComparer.Ordinal);
    private bool _showAll;
    private ModCard? _revealed;

    public HiddenMods(IReadOnlyList<ModCard> cards)
    {
        _cards = cards;
        foreach (ModCard card in cards)
            card.PropertyChanged += OnCardChanged;
    }

    /// <summary>Which mods are hidden, or which of them the page lists anyway, has changed.</summary>
    public event EventHandler? Changed;

    /// <summary>
    /// The hidden mod ids as RSMods.ini keeps them. Ids without a card stay in it, so a mod this build doesn't have
    /// is still hidden when it comes back.
    /// </summary>
    public string Stored => string.Join(Separator, _ids.Order(StringComparer.Ordinal));

    /// <summary>The hidden mods that have a card.</summary>
    public int Count => _cards.Count(IsHidden);

    /// <summary>Lists the hidden mods in their usual places, for this session only.</summary>
    public bool ShowAll
    {
        get => _showAll;
        set
        {
            if (value == _showAll)
                return;

            _showAll = value;
            _revealed = null;
            NotifyChanged();
        }
    }

    public bool IsHidden(ModCard card) => _ids.Contains(card.ModId);

    /// <summary>Whether the page lists the card.</summary>
    public bool IsListed(ModCard card) => ShowAll || !IsHidden(card) || card == _revealed;

    /// <summary>Replaces the hidden mods with the stored ones, leaving out any that were switched on meanwhile.</summary>
    public void Load(string stored)
    {
        const StringSplitOptions trimmed = StringSplitOptions.RemoveEmptyEntries | StringSplitOptions.TrimEntries;
        _ids.Clear();
        _ids.UnionWith(stored.Split(Separator, trimmed));
        _ids.ExceptWith(_cards.Where(c => c.IsOn).Select(c => c.ModId));

        _showAll = false;
        _revealed = null;
        NotifyChanged();
    }

    /// <summary>Hides a mod that is off; one that is on stays.</summary>
    public void Hide(ModCard card)
    {
        if (card.IsOn || !_ids.Add(card.ModId))
            return;

        if (_revealed == card)
            _revealed = null;
        NotifyChanged();
    }

    public void Unhide(ModCard card)
    {
        if (!_ids.Remove(card.ModId))
            return;

        // With none left there is nothing to show, and the next mod hidden should leave the page.
        if (Count == 0)
            _showAll = false;
        NotifyChanged();
    }

    /// <summary>Lists one hidden mod, such as a search result, until <see cref="EndReveal"/> or the next one.</summary>
    public void Reveal(ModCard card)
    {
        if (!IsListed(card))
            SetRevealed(card);
    }

    public void EndReveal() => SetRevealed(null);

    private void SetRevealed(ModCard? card)
    {
        if (card == _revealed)
            return;

        _revealed = card;
        NotifyChanged();
    }

    private void OnCardChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(ModCard.IsOn) && sender is ModCard { IsOn: true } card)
            Unhide(card);
    }

    private void NotifyChanged() => Changed?.Invoke(this, EventArgs.Empty);
}
