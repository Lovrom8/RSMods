#nullable enable
using System;
using CommunityToolkit.Mvvm.ComponentModel;

namespace RSMods.Core.Settings;

/// <summary>
/// Base class for all data-driven mod setting field view models.
/// </summary>
public abstract partial class SettingFieldViewModel(SettingDescriptor descriptor) : ObservableObject
{
    public SettingDescriptor Descriptor { get; } = descriptor;

    public string Key => Descriptor.Key;
    public string Label => Descriptor.Label;
    public string? Hint => Descriptor.Hint;
    public bool HasHint => !string.IsNullOrWhiteSpace(Hint);
    /// <summary>True when shown under another sub-setting of its mod rather than the mod itself; set by <see cref="ModCatalog"/>.</summary>
    public bool IsNested { get; internal set; }

    public string IniSection { get; } = NormalizeSection(descriptor.Ini.Section);
    public string IniKey => Descriptor.Ini.Name;

    /// <summary>
    /// False while the setting its <c>visibleWhen</c> names doesn't hold (e.g. its mod is off). The setting stays on
    /// screen, greyed out, so the user can see what a mod offers before turning it on.
    /// </summary>
    [ObservableProperty]
    private bool _isEnabled = true;

    [ObservableProperty]
    private bool _isDirty;

    public event EventHandler? ValueChanged;

    public abstract void Load(IniManager ini);
    public abstract void Save(IniManager ini);
    public abstract string GetCurrentStringValue();

    public virtual bool MatchesCondition(string expectedValue) =>
        string.Equals(GetCurrentStringValue(), expectedValue, StringComparison.OrdinalIgnoreCase);

    protected void NotifyValueChanged() => ValueChanged?.Invoke(this, EventArgs.Empty);

    protected bool TryReadMigrationFallback(IniManager ini, out string value)
    {
        if (Descriptor.MigratesFrom is not { } legacy || ini.TryGetString(IniSection, IniKey, out _))
        {
            value = "";
            return false;
        }

        if (ini.TryGetStringWithFallback(
                IniSection, IniKey, NormalizeSection(legacy.Section), legacy.Name, out value))
            return true;

        value = Descriptor.Default;
        return true;
    }

    protected internal static string NormalizeSection(string section) => section.StartsWith('[') && section.EndsWith(']') ? section : $"[{section}]";
}
