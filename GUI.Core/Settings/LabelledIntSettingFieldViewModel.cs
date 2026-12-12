#nullable enable
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using CommunityToolkit.Mvvm.ComponentModel;

namespace RSMods.Core.Settings;

/// <summary>
/// An Int setting whose numbers have names (<see cref="SettingDescriptor.ValueLabels"/>), shown as a picker of the
/// names. The INI keeps the number. A stored number without a name is listed as itself rather than replaced.
/// </summary>
public sealed partial class LabelledIntSettingFieldViewModel : SettingFieldViewModel
{
    private readonly int _defaultInt;
    private SettingValueLabel? _initialChoice;

    [ObservableProperty]
    private IReadOnlyList<SettingValueLabel> _choices;

    [ObservableProperty]
    private SettingValueLabel? _selectedChoice;

    public LabelledIntSettingFieldViewModel(SettingDescriptor descriptor) : base(descriptor)
    {
        _defaultInt = int.TryParse(descriptor.Default, NumberStyles.Integer, CultureInfo.InvariantCulture, out int parsed) ? parsed : 0;
        _choices = descriptor.ValueLabels ?? [];
    }

    partial void OnSelectedChoiceChanged(SettingValueLabel? value)
    {
        IsDirty = value != _initialChoice;
        NotifyValueChanged();
    }

    public override void Load(IniManager ini)
    {
        int stored = ReadStored(ini);

        IReadOnlyList<SettingValueLabel> labels = Descriptor.ValueLabels ?? [];
        SettingValueLabel? match = labels.FirstOrDefault(label => label.Value == stored);
        if (match is null)
        {
            match = new SettingValueLabel(stored, stored.ToString(CultureInfo.InvariantCulture));
            labels = [.. labels, match];
        }

        Choices = labels;
        SelectedChoice = match;
        _initialChoice = match;
        IsDirty = false;
    }

    public override void Save(IniManager ini)
    {
        if (SelectedChoice is { } choice)
            ini.SetInt(IniSection, IniKey, choice.Value);

        _initialChoice = SelectedChoice;
        IsDirty = false;
    }

    public override string GetCurrentStringValue() =>
        (SelectedChoice?.Value ?? _defaultInt).ToString(CultureInfo.InvariantCulture);

    private int ReadStored(IniManager ini)
    {
        if (!TryReadMigrationFallback(ini, out string fallback))
            return ini.GetInt(IniSection, IniKey, _defaultInt);

        bool parsed = int.TryParse(fallback, NumberStyles.Integer, CultureInfo.InvariantCulture, out int value);
        return parsed ? value : _defaultInt;
    }
}
