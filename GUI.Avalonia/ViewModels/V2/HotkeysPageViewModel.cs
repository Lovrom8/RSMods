#nullable enable
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Linq;
using System.Threading.Tasks;
using System.Windows.Input;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Core.Settings;
using RSMods.Services;
using RSMods.Util;

namespace RSMods.ViewModels;

/// <summary>
/// The v2 Hotkeys page: every key bind the mods declare in the manifest, grouped like the Mods page, plus the fixed
/// Alt+Enter shortcut. The rows are the ones Mod Settings owns and saves, so a key set here shows on the Mods page
/// and in the classic list. Keys the game or Windows handle are refused with a reason, and commands sharing a key
/// are flagged.
/// </summary>
internal sealed partial class HotkeysPageViewModel : ObservableObject, IKeybindOwner
{
    private readonly ModCardSource _source;
    private readonly INavigationService _navigation;
    private readonly ChangeSessionViewModel _changeSession;
    private readonly List<HotkeyRowViewModel> _rows = [];
    private readonly Dictionary<KeybindRowViewModel, HotkeyRowViewModel> _byKey = [];
    private readonly Dictionary<KeybindRowViewModel, string> _previousKeys = [];
    private List<HotkeySectionViewModel> _sections = [];
    private readonly FixedHotkeyViewModel _altEnter = new(
        "Toggle fullscreen",
        "Alt + Enter",
        "Forwards to the game's own fullscreen toggle. This one is built in and can't be changed.");
    private bool _loaded;

    public HotkeysPageViewModel(ModCardSource source, INavigationService navigation,
        ChangeSessionViewModel changeSession)
    {
        _source = source;
        _navigation = navigation;
        _changeSession = changeSession;
    }

    public ChangeSessionViewModel ChangeSession => _changeSession;

    public ObservableCollection<HotkeySectionViewModel> Sections { get; } = [];

    [ObservableProperty]
    private string _query = string.Empty;

    [ObservableProperty]
    private bool _hasResults = true;

    /// <summary>"22 set · 2 not set".</summary>
    [ObservableProperty]
    private string _summary = string.Empty;

    /// <summary>Commands that share a key; null when none do.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(HasConflicts))]
    private string? _conflictNote;

    public bool HasConflicts => ConflictNote is not null;

    /// <summary>A card's "Mod is off" link was clicked: show that mod where it is turned on.</summary>
    public event Action<ModCard>? ModRequested;

    /// <summary>The keyboard beside the list: which keys are bound, and which the game, Steam or Windows use.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(OffKeyboard), nameof(HasOffKeyboard))]
    private KeyboardMapResult _map = KeyboardMap.Build([]);

    /// <summary>Bound keys the keyboard doesn't draw: mouse buttons, media keys, F13-F24.</summary>
    public IReadOnlyList<OffKeyboardBinding> OffKeyboard => Map.OffKeyboard;
    public bool HasOffKeyboard => Map.OffKeyboard.Count > 0;

    /// <summary>Builds the rows; call once settings are loaded.</summary>
    public void Load()
    {
        if (_loaded)
            return;
        _loaded = true;

        var cards = new List<(string Section, HotkeyCardViewModel Card)>();
        foreach (ModCard card in ModCardCatalog.Sort(_source.Cards, ModCardSort.Category))
        {
            var rows = new List<HotkeyRowViewModel>();
            foreach (ModCardEntry entry in card.Entries.Where(e => e.HasKeybinds))
            {
                ObservableCollection<KeybindRowViewModel> keys = _source.ModSettings.KeybindsFor(entry.Key);
                for (int i = 0; i < keys.Count; i++)
                {
                    string defaultKey = i < entry.Keybinds.Count ? entry.Keybinds[i].Default : string.Empty;
                    var row = new HotkeyRowViewModel(_rows.Count.ToString(), keys[i], card, entry, _navigation, defaultKey);
                    bool trackedByCard = !card.HasOwnPage || card.Placement.Page == ModPage.Library;
                    if (!trackedByCard)
                        _previousKeys[keys[i]] = keys[i].Vkey;
                    row.Key.PropertyChanged += OnKeyChanged;
                    rows.Add(row);
                    _rows.Add(row);
                    _byKey[keys[i]] = row;
                }
            }

            if (rows.Count == 0)
                continue;

            string section = card.HasOwnPage ? ModPresentation.PageName(card.Placement.Page) : card.CategoryName;
            cards.Add((section, new HotkeyCardViewModel(card, rows, c => ModRequested?.Invoke(c))));
        }

        _sections = cards
            .GroupBy(c => c.Section)
            .Select(g => new HotkeySectionViewModel(g.Key, g.Select(c => (object)c.Card).ToList()))
            .ToList();
        _sections.Add(new HotkeySectionViewModel("Fixed", [_altEnter]));

        Refresh();
        Rebuild();
    }

    /// <summary>
    /// Offers a captured key to a row waiting for one. A key the game or Windows handle is refused with the reason
    /// shown under the row, and the row keeps waiting; anything else goes through the same capture Mod Settings uses.
    /// </summary>
    public async Task<bool> CaptureKeybindAsync(KeybindRowViewModel row, string frameworkKeyName, KeyCapturePhase phase)
    {
        if (phase != KeyCapturePhase.Mouse && UnbindableKeys.Refusal(frameworkKeyName) is { } refusal)
        {
            if (_byKey.TryGetValue(row, out HotkeyRowViewModel? shown))
                shown.Notice = refusal + " Press another key, or click away to cancel.";
            return false;
        }

        return await _source.ModSettings.CaptureKeybindAsync(row, frameworkKeyName, phase);
    }

    partial void OnQueryChanged(string value) => Rebuild();

    private void OnKeyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(KeybindRowViewModel.Vkey))
        {
            if (sender is KeybindRowViewModel key && _previousKeys.TryGetValue(key, out string? previous) &&
                key.Vkey != previous)
            {
                _previousKeys[key] = key.Vkey;
                _changeSession.Tracker.Record(() => key.Vkey = previous);
            }

            Refresh();
        }
    }

    private void Refresh()
    {
        var conflicts = KeyConflicts.Find(_rows.Select(r => new KeyBinding(r.Id, r.Key.Vkey)));
        var byId = _rows.ToDictionary(r => r.Id);

        foreach (HotkeyRowViewModel row in _rows)
        {
            row.Conflict = conflicts.TryGetValue(row.Id, out IReadOnlyList<string>? others)
                ? $"Shared with {string.Join(", ", others.Select(id => byId[id].FullName))}. Pressing the key triggers {(others.Count == 1 ? "both" : "all of them")}."
                : null;
        }

        int bound = _rows.Count(r => r.IsBound);
        Summary = $"{bound} set · {_rows.Count - bound} not set";

        int sharing = conflicts.Count;
        ConflictNote = sharing == 0 ? null : $"{sharing} commands share a key with another command. Pressing it triggers all of them.";

        Map = KeyboardMap.Build(_rows.Select(r => new BoundCommand(r.Key.Vkey, r.Label, r.CardName)));
    }

    private void Rebuild()
    {
        Sections.Clear();
        string query = Query.Trim();

        foreach (HotkeySectionViewModel section in _sections)
        {
            List<object> items = section.Items.Where(i => Matches(section, i, query)).ToList();
            if (items.Count > 0)
                Sections.Add(new HotkeySectionViewModel(section.Title, items));
        }

        HasResults = Sections.Count > 0;
    }

    private static bool Matches(HotkeySectionViewModel section, object item, string query)
    {
        if (query.Length == 0 || Contains(section.Title, query))
            return true;

        return item switch
        {
            HotkeyCardViewModel card => Contains(card.Name, query) || Contains(card.Heading, query)
                || card.Rows.Any(r => Contains(r.Label, query) || Contains(r.Key.KeyDisplay, query)),
            FixedHotkeyViewModel fixedKey => Contains(fixedKey.Name, query) || Contains(fixedKey.KeyText, query),
            _ => false,
        };
    }

    private static bool Contains(string text, string query) => text.Contains(query, StringComparison.OrdinalIgnoreCase);
}

/// <summary>A heading and the cards under it.</summary>
internal sealed class HotkeySectionViewModel(string title, IReadOnlyList<object> items)
{
    public string Title { get; } = title;
    public IReadOnlyList<object> Items { get; } = items;
}

/// <summary>One mod and the keys it listens for. A mod that is switched off keeps its keys, with a note.</summary>
internal sealed partial class HotkeyCardViewModel : ObservableObject
{
    private readonly ModCard _card;
    private readonly Action<ModCard> _openMod;

    public HotkeyCardViewModel(ModCard card, IReadOnlyList<HotkeyRowViewModel> rows, Action<ModCard> openMod)
    {
        _card = card;
        _openMod = openMod;
        Rows = rows;
        card.PropertyChanged += (_, e) =>
        {
            if (e.PropertyName == nameof(ModCard.IsOn))
                OnPropertyChanged(nameof(IsOff));
        };
    }

    public bool IsVolumeControl => _card.ModId == "VolumeDisplayMod";
    public string Name => _card.Name;
    public string Heading => IsVolumeControl ? ManifestKeybinds.AudioCategory : Name;
    public string OffAction => IsVolumeControl ? "Open Volume Control" : "Mod is off: turn it on";
    public IReadOnlyList<HotkeyRowViewModel> Rows { get; }

    /// <summary>The mod has a switch and it is off.</summary>
    public bool IsOff => _card.HasSwitch && !_card.IsOn;

    /// <summary>Goes to the mod, so it can be turned on.</summary>
    [CommunityToolkit.Mvvm.Input.RelayCommand]
    private void OpenMod() => _openMod(_card);
}

/// <summary>A shortcut the DLL fixes and the GUI can only show.</summary>
internal sealed class FixedHotkeyViewModel(string name, string keyText, string description)
{
    public string Name { get; } = name;
    public string KeyText { get; } = keyText;
    public string Description { get; } = description;
}

/// <summary>
/// One key bind on the Hotkeys page: the shared row Mod Settings saves, with what only this page shows (unbound state,
/// the manifest default, a conflict, a refused key).
/// </summary>
internal sealed partial class HotkeyRowViewModel : ObservableObject
{
    private readonly ModCard _card;
    private readonly INavigationService _navigation;
    private readonly string _defaultKey;

    public HotkeyRowViewModel(string id, KeybindRowViewModel key, ModCard card, ModCardEntry entry,
        INavigationService navigation, string defaultKey)
    {
        Id = id;
        Key = key;
        _card = card;
        _navigation = navigation;
        Entry = entry;
        _defaultKey = KeyConversion.VirtualKey(defaultKey);
        if (string.IsNullOrEmpty(_defaultKey))
            _defaultKey = defaultKey;
        HasNoDefault = string.IsNullOrEmpty(_defaultKey);

        if (entry.Mode is { } mode)
            mode.PropertyChanged += (_, e) =>
            {
                if (e.PropertyName == nameof(EnumSettingFieldViewModel.SelectedValue))
                {
                    OnPropertyChanged(nameof(InactiveModeReason));
                    OnPropertyChanged(nameof(HasInactiveMode));
                }
            };

        key.PropertyChanged += (_, e) =>
        {
            switch (e.PropertyName)
            {
                case nameof(KeybindRowViewModel.Vkey):
                    OnPropertyChanged(nameof(IsBound));
                    OnPropertyChanged(nameof(IsUnbound));
                    OnPropertyChanged(nameof(ButtonText));
                    OnPropertyChanged(nameof(Warning));
                    OnPropertyChanged(nameof(HasWarning));
                    OnPropertyChanged(nameof(IsDefault));
                    ResetToDefaultCommand.NotifyCanExecuteChanged();
                    break;
                case nameof(KeybindRowViewModel.IsCapturing):
                    // A refusal belongs to one attempt: a new attempt, or giving up, clears it.
                    Notice = null;
                    OnPropertyChanged(nameof(IsCapturing));
                    OnPropertyChanged(nameof(ButtonText));
                    break;
            }
        };
    }

    public string Id { get; }

    /// <summary>The shared row; the key button captures into it.</summary>
    public KeybindRowViewModel Key { get; }

    public string Label => Key.DisplayName;

    /// <summary>The mod the command belongs to.</summary>
    public string CardName => _card.Name;

    public ModCardEntry Entry { get; }

    /// <summary>"Start Loop (Riff Repeater)", for naming this command next to another.</summary>
    public string FullName =>
        string.Equals(Label, _card.Name, StringComparison.OrdinalIgnoreCase) ? Label : $"{Label} ({_card.Name})";

    public string? InactiveModeReason
    {
        get
        {
            if (Entry.Mode is not { SelectedValue: { } mode } ||
                string.Equals(mode, "manual", StringComparison.OrdinalIgnoreCase))
                return null;

            return $"{_card.Name} is set to {ModPresentation.ChoiceLabel(mode)}. Set it to On key to use this key.";
        }
    }

    public bool HasInactiveMode => InactiveModeReason is not null;

    [RelayCommand]
    private Task OpenModAsync() => _navigation.NavigateToAsync(NavigationTarget.Mods, _card);

    /// <summary>The DLL ships this command with no key.</summary>
    public bool HasNoDefault { get; }

    public bool IsBound => !string.IsNullOrEmpty(Key.Vkey);
    public bool IsUnbound => !IsBound;
    public bool IsCapturing => Key.IsCapturing;

    public string ButtonText => IsCapturing ? "Press a key…" : IsBound ? Key.KeyDisplay : "Not set";

    public bool IsDefault => string.Equals(Key.Vkey, _defaultKey, StringComparison.OrdinalIgnoreCase);

    public ICommand ClearCommand => Key.ClearCommand;

    [RelayCommand(CanExecute = nameof(CanResetToDefault))]
    private void ResetToDefault() => Key.Vkey = _defaultKey;

    private bool CanResetToDefault() => !IsDefault;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(HasConflict))]
    private string? _conflict;

    public bool HasConflict => Conflict is not null;

    /// <summary>Why the key just pressed was refused; cleared when the next attempt starts.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(Warning), nameof(HasWarning))]
    private string? _notice;

    /// <summary>A refusal, or a key set earlier (in the INI) that the game or Windows handle.</summary>
    public string? Warning => Notice ?? UnbindableKeys.Refusal(Key.Vkey);

    public bool HasWarning => Warning is not null;
}
