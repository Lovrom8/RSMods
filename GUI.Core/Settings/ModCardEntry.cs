#nullable enable
using System;
using System.Collections.Generic;
using System.Linq;
using CommunityToolkit.Mvvm.ComponentModel;

namespace RSMods.Core.Settings;

/// <summary>
/// One entry of a mod card on the v2 pages: its switch (when its root setting is a toggle), its values and its
/// key binds, in that order. Wraps the <see cref="ModEntryViewModel"/> the manifest grouping already built, so
/// every page edits the same field view models and saves the same INI keys.
/// </summary>
public sealed class ModCardEntry : ObservableObject, IModSwitch
{
    private IReadOnlyList<string>? _keyValues;

    public ModCardEntry(ModEntryViewModel source, string title, string? description)
    {
        Source = source;
        Title = title;
        Description = description;

        IReadOnlyList<SettingFieldViewModel> values = source.Fields
            .Where(f => !ModPresentation.HiddenSettings.Contains(f.Key))
            .ToList();
        Values = values;

        // The choice that says when the entry acts. "On key" (manual) needs a key; the others act on their own.
        // A tuner choice belongs to Auto tune, which works without its key either way.
        Mode = values.Prepend(source.Root)
            .OfType<EnumSettingFieldViewModel>()
            .FirstOrDefault(f => HasChoice(f, "manual") && !HasChoice(f, "tuner"));

        IsKeyOptional = ModPresentation.KeyOptionalEntries.Contains(source.Key);

        if (source.Toggle is { } toggle)
        {
            toggle.ValueChanged += (_, _) => StateChanged();
        }
        else
        {
            source.Root.ValueChanged += (_, _) => StateChanged();
        }

        if (Mode is not null && Mode != source.Root)
            Mode.ValueChanged += (_, _) => StateChanged();
    }

    public ModEntryViewModel Source { get; }

    /// <summary>The manifest key of the entry's root setting.</summary>
    public string Key => Source.Key;
    public string Title { get; }
    public string? Description { get; }
    public bool HasDescription => !string.IsNullOrWhiteSpace(Description);

    /// <summary>The entry's switch, or null when its root setting is a value (a choice, a font, a number).</summary>
    public BoolSettingFieldViewModel? Toggle => Source.Toggle;
    public bool CanSwitch => Toggle is not null;

    /// <summary>Everything the entry sets besides its switch, in manifest order.</summary>
    public IReadOnlyList<SettingFieldViewModel> Values { get; }
    public bool HasValues => Values.Count > 0;

    public IReadOnlyList<SettingDescriptor> Keybinds => Source.Keybinds;
    public bool HasKeybinds => Keybinds.Count > 0;

    /// <summary>The "When" choice whose "On key" value makes the entry wait for a key; null when it has none.</summary>
    public EnumSettingFieldViewModel? Mode { get; }

    public bool IsKeyOptional { get; }

    /// <summary>
    /// On when its switch is on, or, for an entry whose root is a choice with an Off value, when it isn't Off.
    /// Entries without either (a font, a host choice) are settings, never on.
    /// </summary>
    public bool IsOn
    {
        get
        {
            if (Toggle is { } toggle)
                return toggle.Value;
            if (Source.Root is EnumSettingFieldViewModel choice && HasChoice(choice, "off"))
                return !string.Equals(choice.SelectedValue, "off", StringComparison.OrdinalIgnoreCase);
            return false;
        }
        set
        {
            if (Toggle is { } toggle)
                toggle.Value = value;
        }
    }

    /// <summary>
    /// Switched on, acting only on a key, and every key empty: an empty key disables it in the game (README
    /// Keybinds), so the entry does nothing until one is set. False until the key values are known.
    /// </summary>
    public bool NeedsKey
    {
        get
        {
            if (!IsOn || IsKeyOptional || Keybinds.Count == 0 || _keyValues is null)
                return false;
            if (Mode is not null && !string.Equals(Mode.SelectedValue, "manual", StringComparison.OrdinalIgnoreCase))
                return false;
            return _keyValues.All(string.IsNullOrWhiteSpace);
        }
    }

    /// <summary>The current value of each of <see cref="Keybinds"/>, in the same order; empty means unbound.</summary>
    public void SetKeyValues(IReadOnlyList<string> keyValues)
    {
        _keyValues = keyValues;
        OnPropertyChanged(nameof(NeedsKey));
    }

    public bool Matches(string query) =>
        Contains(Title, query) || Contains(Description, query) ||
        Values.Any(v => Contains(ModPresentation.FieldLabel(v), query)) ||
        Keybinds.Any(k => Contains(k.Label, query));

    internal static bool Contains(string? text, string query) =>
        text?.Contains(query, StringComparison.CurrentCultureIgnoreCase) ?? false;

    private static bool HasChoice(EnumSettingFieldViewModel field, string value) =>
        field.Descriptor.Choices?.Contains(value, StringComparer.OrdinalIgnoreCase) ?? false;

    private void StateChanged()
    {
        OnPropertyChanged(nameof(IsOn));
        OnPropertyChanged(nameof(NeedsKey));
    }
}
