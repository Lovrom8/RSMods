#nullable enable
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Linq;
using System.Threading.Tasks;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Core.Settings;
using RSMods.Services;
using RSMods.Util;

namespace RSMods.ViewModels;

/// <summary>
/// A mod card on a v2 page. In full mode it shows the card's switch, then each entry's switch, values and keys;
/// on the Mods list, a mod set up on its own page shows only its switch (when it has one plain switch), its
/// needs-a-key note with the Use and Choose key buttons, and where it is set up (a link for a redesigned page).
/// </summary>
internal sealed partial class ModCardViewModel : ObservableObject
{
    private readonly INavigationService _navigation;
    private readonly ChangeTracker _changes;
    private readonly ModCardSource _source;
    private readonly HiddenMods? _hiddenMods;
    private readonly IReadOnlyList<ModEntryRowViewModel> _keyRows;

    public ModCardViewModel(ModCard card, bool isFull, ModCardSource source, INavigationService navigation,
        ChangeTracker changes, IReadOnlySet<string>? hiddenValues = null, HiddenMods? hiddenMods = null)
    {
        Card = card;
        IsFull = isFull;
        _hiddenMods = hiddenMods;
        _navigation = navigation;
        _changes = changes;
        _source = source;

        Rows = isFull
            ? card.Entries.Select(e => new ModEntryRowViewModel(e, ShowsHeader(card, e), source, hiddenValues,
                hasSeparateMidiPlayers: HasSeparateMidiPlayers)).ToList()
            : [];

        // The list card has no key rows of its own; these carry the note and the Use and Choose buttons.
        _keyRows = isFull ? [] : card.Entries.Where(e => e.HasKeybinds).Select(e => new ModEntryRowViewModel(e, false, source, null)).ToList();

        var fields = card.Entries.Select(e => e.Toggle).OfType<SettingFieldViewModel>().ToList();
        if (isFull)
            fields.AddRange(card.Entries
                .SelectMany(e => e.Source.Fields.Append(e.Source.Root))
                .Where(f => !ModPresentation.HiddenSettings.Contains(f.Key)));

        foreach (SettingFieldViewModel field in fields.Distinct())
            TrackField(field);

        if (isFull)
        {
            foreach (KeybindRowViewModel key in Rows.SelectMany(r => r.Keys).Distinct())
                TrackKey(key);
        }

        card.PropertyChanged += OnCardChanged;
        if (card.SingleSwitch?.Key == "AllowAudioInBackground")
            source.FullscreenChanged += OnFullscreenChanged;
    }

    private void TrackField(SettingFieldViewModel field)
    {
        if (field is not (BoolSettingFieldViewModel or NumericSettingFieldViewModel or
            StringSettingFieldViewModel or EnumSettingFieldViewModel or PlayTimeListFieldViewModel))
            return;

        object? previous = FieldValue(field);
        field.ValueChanged += (_, _) =>
        {
            object? current = FieldValue(field);
            if (Equals(current, previous))
                return;

            object? undoValue = previous;
            previous = current;
            _changes.Record(() => SetFieldValue(field, undoValue));
        };
    }

    private void TrackKey(KeybindRowViewModel key)
    {
        string previous = key.Vkey;
        key.PropertyChanged += (_, e) =>
        {
            if (e.PropertyName != nameof(KeybindRowViewModel.Vkey) || key.Vkey == previous)
                return;

            string undoValue = previous;
            previous = key.Vkey;
            _changes.Record(() => key.Vkey = undoValue);
        };
    }

    private static object? FieldValue(SettingFieldViewModel field) => field switch
    {
        BoolSettingFieldViewModel value => value.Value,
        NumericSettingFieldViewModel value => value.Value,
        StringSettingFieldViewModel value => value.Value,
        EnumSettingFieldViewModel value => value.SelectedValue,
        PlayTimeListFieldViewModel value => value.RowsState,
        _ => null,
    };

    private static void SetFieldValue(SettingFieldViewModel field, object? value)
    {
        switch (field)
        {
            case BoolSettingFieldViewModel boolean:
                boolean.Value = (bool)value!;
                break;
            case NumericSettingFieldViewModel number:
                number.Value = (decimal)value!;
                break;
            case StringSettingFieldViewModel text:
                text.Value = (string)value!;
                break;
            case EnumSettingFieldViewModel choice:
                choice.SelectedValue = (string?)value;
                break;
            case PlayTimeListFieldViewModel list:
                list.RowsState = (string)value!;
                break;
        }
    }

    public ModCard Card { get; }

    /// <summary>Full card (switches, values and keys) rather than the Mods list's switch-and-link card.</summary>
    public bool IsFull { get; }

    public string Name => Card.Name;
    public string? Description => Card.Description;
    public bool HasDescription => Card.HasDescription;

    public IReadOnlyList<ModEntryRowViewModel> Rows { get; }

    private bool HasSeparateMidiPlayers => Card.ModId == "MidiMod" && Card.IsGroup;

    public bool ShowSwitch => IsFull ? Card.HasSwitch && !HasSeparateMidiPlayers : Card.ShowsSwitchOnList;

    public bool ShowExclusiveAltTabHint =>
        ShowSwitch && _source.IsExclusiveFullscreen &&
        Card.SingleSwitch is { Key: "AllowAudioInBackground", IsOn: true };

    /// <summary>The Mods list card's note and its Use and Choose key buttons, for the entry that waits for a key.</summary>
    public bool ShowNeedsKeyNote => !IsFull && Card.NeedsKey;

    public ModEntryRowViewModel? NeedKeyRow => _keyRows.FirstOrDefault(r => r.NeedsKey);

    /// <summary>The Mods page lists the card; pages that can't hide mods always do.</summary>
    public bool IsListed => _hiddenMods?.IsListed(Card) != false;

    public bool IsHidden => _hiddenMods?.IsHidden(Card) == true;

    /// <summary>Only a mod that is off can be hidden.</summary>
    public bool ShowHideLink => _hiddenMods is not null && !Card.IsOn;

    public string HideLabel => IsHidden ? "Unhide" : "Hide";

    public string HideAutomationName => HideLabel + " " + Name;

    [RelayCommand]
    private void ToggleHidden()
    {
        if (IsHidden)
            _hiddenMods?.Unhide(Card);
        else
            _hiddenMods?.Hide(Card);
    }

    public void RefreshHidden()
    {
        OnPropertyChanged(nameof(IsHidden));
        OnPropertyChanged(nameof(HideLabel));
        OnPropertyChanged(nameof(HideAutomationName));
    }

    /// <summary>Opens the Hotkeys page on this mod's keys.</summary>
    [RelayCommand]
    private Task ChooseKeyAsync() => _navigation.NavigateToAsync(NavigationTarget.Hotkeys, Card.Name);

    /// <summary>Only a page of the new design is linked; the others are named, so nothing leads to a classic screen.</summary>
    public bool ShowOpen => !IsFull && Card.Placement.Page == ModPage.Library;

    public string OpenLabel => "Open " + ModPresentation.PageName(Card.Placement.Page);

    public bool ShowSetUpNote => !IsFull && Card.HasOwnPage && Card.Placement.Page != ModPage.Library;

    public string SetUpNote => "Set up on the " + ModPresentation.PageName(Card.Placement.Page) + " page.";

    private static bool OpensModSettingsFor(ModCard card) => card.Placement.Page switch
    {
        ModPage.GuitarSpeak => true,
        ModPage.Appearance => card.ModId == "RainbowNotesMod",
        _ => false,
    };

    /// <summary>Page-specific content shown after the entries (the Library page's backup and profile choices).</summary>
    [ObservableProperty]
    private object? _extra;

    [RelayCommand]
    private Task OpenAsync() => OpenPageAsync(Card, _navigation);

    /// <summary>Goes to the page that sets the mod up; a mod on the Mods list opens that list.</summary>
    public static Task OpenPageAsync(ModCard card, INavigationService navigation)
    {
        if (OpensModSettingsFor(card))
        {
            var location = new ModSettingsLocation(card.Entries.FirstOrDefault()?.Key, SectionOf(card.Placement.Page));
            return navigation.NavigateToAsync(NavigationTarget.ModSettings, location);
        }

        return card.Placement.Page switch
        {
            ModPage.Mods => navigation.NavigateToAsync(NavigationTarget.Mods),
            ModPage.Audio => navigation.NavigateToAsync(NavigationTarget.Audio),
            ModPage.Midi => navigation.NavigateToAsync(NavigationTarget.Midi),
            ModPage.Twitch => navigation.NavigateToAsync(NavigationTarget.Twitch),
            ModPage.Library => navigation.NavigateToAsync(NavigationTarget.Library),
            _ => navigation.NavigateToAsync(NavigationTarget.Colors),
        };
    }

    // The navigation item that stays highlighted while Mod Settings shows the mod.
    private static string SectionOf(ModPage page) => page switch
    {
        ModPage.Audio => "Audio",
        ModPage.GuitarSpeak => "GuitarSpeak",
        ModPage.Appearance => "Colors",
        _ => "ModSettings",
    };

    // The card's own switch stands for a lone switch entry, so that entry doesn't repeat the card's title.
    private static bool ShowsHeader(ModCard card, ModCardEntry entry) =>
        card.IsGroup || (entry != card.SingleSwitch && card.Entries.Count > 1 && entry.Values.Count > 1);

    private void OnCardChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(ModCard.IsOn))
        {
            OnPropertyChanged(nameof(ShowExclusiveAltTabHint));
            OnPropertyChanged(nameof(ShowHideLink));
        }
        else if (e.PropertyName == nameof(ModCard.NeedsKey))
        {
            OnPropertyChanged(nameof(ShowNeedsKeyNote));
            OnPropertyChanged(nameof(NeedKeyRow));
        }
    }

    private void OnFullscreenChanged(object? sender, EventArgs e) =>
        OnPropertyChanged(nameof(ShowExclusiveAltTabHint));
}

/// <summary>One entry inside a full card: its switch (in a group), values, key binds and needs-a-key note.</summary>
internal sealed partial class ModEntryRowViewModel : ObservableObject
{
    private readonly ModCardSource _source;

    public ModEntryRowViewModel(ModCardEntry entry, bool showHeader, ModCardSource source, IReadOnlySet<string>? hiddenValues,
        bool hasSeparateMidiPlayers = false)
    {
        Entry = entry;
        ShowHeader = showHeader;
        Title = hasSeparateMidiPlayers && entry.Key == "AutoTuneForSong" ? "Auto Tune for Song (Player 1)" : entry.Title;
        _source = source;
        Values = hiddenValues is null ? entry.Values : entry.Values.Where(v => !hiddenValues.Contains(v.Key)).ToList();
        Keys = entry.HasKeybinds ? source.ModSettings.KeybindsFor(entry.Key) : [];

        entry.PropertyChanged += (_, e) =>
        {
            if (e.PropertyName == nameof(ModCardEntry.IsOn))
            {
                OnPropertyChanged(nameof(KeysEnabled));
                OnPropertyChanged(nameof(ShowOffNote));
                OnPropertyChanged(nameof(ShowExclusiveAltTabHint));
            }
            else if (e.PropertyName == nameof(ModCardEntry.NeedsKey))
            {
                OnPropertyChanged(nameof(NeedsKey));
                OnPropertyChanged(nameof(SuggestedKeyText));
                OnPropertyChanged(nameof(HasSuggestedKey));
            }
        };

        if (entry.Key == "PreventMidSongPause")
            source.FullscreenChanged += OnFullscreenChanged;

        if (entry.Key is "AutoTuneForSong" or "AutoTuneForSongP2")
            source.ModSettings.SoftwarePedalSelectionChanged += (_, _) => OnPropertyChanged(nameof(SoftwarePedal));
    }

    public ModCardEntry Entry { get; }
    public string Title { get; }
    public SoftwarePedalViewModel? SoftwarePedal => _source.ModSettings.SoftwarePedalFor(Entry.Key);
    public string? Description => Entry.Description;
    public bool HasDescription => ShowHeader && Entry.HasDescription;

    /// <summary>The entry has its own title line (and its own switch when it has one).</summary>
    public bool ShowHeader { get; }
    public bool ShowSwitch => ShowHeader && Entry.CanSwitch;

    public IReadOnlyList<SettingFieldViewModel> Values { get; }
    public bool HasValues => Values.Count > 0;

    /// <summary>The key bind rows Mod Settings owns and saves.</summary>
    public ObservableCollection<KeybindRowViewModel> Keys { get; }
    public bool HasKeys => Keys.Count > 0;

    /// <summary>Keys of a switched-off entry are greyed out, like its values.</summary>
    public bool KeysEnabled => !Entry.CanSwitch || Entry.IsOn;

    /// <summary>A switched-off entry says why its settings are greyed out.</summary>
    public bool ShowOffNote => Entry.CanSwitch && !Entry.IsOn && (HasValues || HasKeys);
    public string OffNote => "Turn on " + Title + " to change these.";
    public bool ShowExclusiveAltTabHint =>
        _source.IsExclusiveFullscreen && Entry.Key == "PreventMidSongPause" && Entry.IsOn;

    public bool NeedsKey => Entry.NeedsKey;

    /// <summary>"Use T": the DLL's default keys that no other bind has taken; null when there are none.</summary>
    public string? SuggestedKeyText
    {
        get
        {
            var free = FreeSuggestions().Select(s => KeyConversion.VKeyToUI(s.Vkey)).ToList();
            return free.Count == 0 ? null : "Use " + string.Join(" and ", free);
        }
    }

    public bool HasSuggestedKey => SuggestedKeyText is not null;

    [RelayCommand]
    private async Task UseSuggestedKeyAsync()
    {
        foreach (var (row, vkey) in FreeSuggestions().ToList())
            await _source.ModSettings.AssignKeyAsync(row, vkey);
    }

    private IEnumerable<(KeybindRowViewModel Row, string Vkey)> FreeSuggestions()
    {
        var taken = _source.ModSettings.AllKeybinds
            .Select(r => r.Vkey)
            .Where(k => !string.IsNullOrEmpty(k))
            .ToHashSet(StringComparer.OrdinalIgnoreCase);

        for (int i = 0; i < Keys.Count && i < Entry.Keybinds.Count; i++)
        {
            string stored = Entry.Keybinds[i].Default;
            string vkey = KeyConversion.VirtualKey(stored);
            if (string.IsNullOrEmpty(vkey))
                vkey = stored;
            if (!string.IsNullOrEmpty(vkey) && string.IsNullOrEmpty(Keys[i].Vkey) && taken.Add(vkey))
                yield return (Keys[i], vkey);
        }
    }

    private void OnFullscreenChanged(object? sender, EventArgs e) =>
        OnPropertyChanged(nameof(ShowExclusiveAltTabHint));
}
