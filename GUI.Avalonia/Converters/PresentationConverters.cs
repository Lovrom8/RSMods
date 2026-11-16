#nullable enable
using System;
using System.Globalization;
using Avalonia.Data.Converters;
using RSMods.Core.Settings;

namespace RSMods.Converters;

/// <summary>A setting's plain label on the v2 pages (<see cref="ModPresentation.FieldLabel"/>).</summary>
public sealed class FieldLabelConverter : IValueConverter
{
    public static readonly FieldLabelConverter Instance = new();

    public object? Convert(object? value, Type targetType, object? parameter, CultureInfo culture)
        => value is SettingFieldViewModel field ? ModPresentation.FieldLabel(field) : value;

    public object ConvertBack(object? value, Type targetType, object? parameter, CultureInfo culture)
        => throw new NotSupportedException();
}

/// <summary>What a stored choice means, for example "manual" as "On key" (<see cref="ModPresentation.ChoiceLabel"/>).</summary>
public sealed class ChoiceLabelConverter : IValueConverter
{
    public static readonly ChoiceLabelConverter Instance = new();

    public object? Convert(object? value, Type targetType, object? parameter, CultureInfo culture)
        => value is string choice ? ModPresentation.ChoiceLabel(choice) : value;

    public object ConvertBack(object? value, Type targetType, object? parameter, CultureInfo culture)
        => throw new NotSupportedException();
}
