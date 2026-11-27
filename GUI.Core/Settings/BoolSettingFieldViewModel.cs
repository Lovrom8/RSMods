#nullable enable
using System;
using CommunityToolkit.Mvvm.ComponentModel;

namespace RSMods.Core.Settings;

/// <summary>
/// View model for boolean toggle settings.
/// </summary>
public sealed partial class BoolSettingFieldViewModel(SettingDescriptor descriptor) : SettingFieldViewModel(descriptor)
{
    [ObservableProperty]
    private bool _value;

    private bool _initialValue;
    private bool _isNumeric = descriptor.Default == "0" || descriptor.Default == "1";
    private readonly bool _defaultBool = descriptor.Default.Equals("on", StringComparison.OrdinalIgnoreCase) ||
                                         descriptor.Default.Equals("true", StringComparison.OrdinalIgnoreCase) ||
                                         descriptor.Default == "1";

    partial void OnValueChanged(bool value)
    {
        IsDirty = value != _initialValue;
        NotifyValueChanged();
    }

    public override void Load(IniManager ini)
    {
        if (TryReadMigrationFallback(ini, out string fallback))
        {
            _isNumeric = DetermineIsNumeric(fallback);
            Value = ParseBool(fallback, _defaultBool);
            _initialValue = Value;
            IsDirty = false;
            return;
        }

        string raw = ini.GetString(IniSection, IniKey, Descriptor.Default);
        _isNumeric = DetermineIsNumeric(raw);

        Value = ini.GetBool(IniSection, IniKey, _defaultBool, _isNumeric);
        _initialValue = Value;

        // The DLL compares the exact text ("on", or "1" in numeric sections), so a hand-edited "1", "ON" or "true"
        // reads as off in the game while the GUI shows it on. Stay dirty so the next save writes the canonical form.
        IsDirty = !string.Equals(GetCurrentStringValue(), raw.Trim(), StringComparison.Ordinal);
    }

    private static bool ParseBool(string raw, bool defaultValue)
    {
        string normalized = raw.Trim();
        if (normalized.Equals("on", StringComparison.OrdinalIgnoreCase) ||
            normalized.Equals("true", StringComparison.OrdinalIgnoreCase) ||
            normalized.Equals("yes", StringComparison.OrdinalIgnoreCase) || normalized == "1")
            return true;

        if (normalized.Equals("off", StringComparison.OrdinalIgnoreCase) ||
            normalized.Equals("false", StringComparison.OrdinalIgnoreCase) ||
            normalized.Equals("no", StringComparison.OrdinalIgnoreCase) || normalized == "0")
            return false;

        return defaultValue;
    }

    private bool DetermineIsNumeric(string rawValue)
    {
        // 1. Mod toggles in [Toggle Switches] are strictly "on"/"off" per DLL Settings::IsOn convention
        // IniSection is normalized, so it carries the brackets.
        if (IniSection.Equals("[Toggle Switches]", StringComparison.OrdinalIgnoreCase))
            return false;

        // 2. Rocksmith.ini native sections are strictly numeric 1/0
        if (IniSection.Equals("[Audio]", StringComparison.OrdinalIgnoreCase) ||
            IniSection.Equals("[Renderer.Win32]", StringComparison.OrdinalIgnoreCase) ||
            IniSection.Equals("[Net]", StringComparison.OrdinalIgnoreCase))
            return true;

        // 3. If present on disk, preserve the existing written format
        if (rawValue == "0" || rawValue == "1")
            return true;
        if (rawValue.Equals("on", StringComparison.OrdinalIgnoreCase) || rawValue.Equals("off", StringComparison.OrdinalIgnoreCase))
            return false;

        // 4. Default fallback: only numeric if explicitly "0" or "1"
        return Descriptor.Default == "0" || Descriptor.Default == "1";
    }

    public override void Save(IniManager ini)
    {
        ini.SetBool(IniSection, IniKey, Value, _isNumeric);
        _initialValue = Value;
        IsDirty = false;
    }

    public override string GetCurrentStringValue() => Value ? (_isNumeric ? "1" : "on") : (_isNumeric ? "0" : "off");

    public override bool MatchesCondition(string expectedValue)
    {
        bool expBool = expectedValue.Equals("on", StringComparison.OrdinalIgnoreCase) ||
                       expectedValue == "1" ||
                       expectedValue.Equals("true", StringComparison.OrdinalIgnoreCase);
        return Value == expBool;
    }
}
