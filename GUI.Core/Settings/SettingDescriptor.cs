#nullable enable
using System.Collections.Generic;
using System.Text.Json.Serialization;

namespace RSMods.Core.Settings;

public enum SettingType
{
    Bool,
    Int,
    Enum,
    String,
    Color,
    Key
}

public sealed record IniLocation(
    [property: JsonPropertyName("section")] string Section,
    [property: JsonPropertyName("name")] string Name
);

public sealed record SettingVisibilityCondition(
    [property: JsonPropertyName("key")] string Key,
    [property: JsonPropertyName("equals")] string ExpectedValue
);

/// <summary>A name for one number an Int setting stores, e.g. 1 = "Digitech Whammy DT".</summary>
public sealed record SettingValueLabel(
    [property: JsonPropertyName("value")] int Value,
    [property: JsonPropertyName("label")] string Label
);

public sealed record SettingDescriptor(
    [property: JsonPropertyName("key")] string Key,
    [property: JsonPropertyName("ini")] IniLocation Ini,
    [property: JsonPropertyName("type")] SettingType Type,
    [property: JsonPropertyName("default")] string Default,
    [property: JsonPropertyName("label")] string Label,
    [property: JsonPropertyName("hint")] string? Hint,
    [property: JsonPropertyName("category")] string Category,
    [property: JsonPropertyName("min")] int? Min,
    [property: JsonPropertyName("max")] int? Max,
    [property: JsonPropertyName("scale")] double? Scale,
    [property: JsonPropertyName("choices")] IReadOnlyList<string>? Choices,
    [property: JsonPropertyName("choicesSource")] string? ChoicesSource,
    [property: JsonPropertyName("visibleWhen")] SettingVisibilityCondition? VisibleWhen,
    [property: JsonPropertyName("editor")] string? Editor,
    // A bespoke screen (e.g. the Guitar Speak mapping card) writes this value, so the generic form leaves it out.
    [property: JsonPropertyName("editedBy")] string? EditedBy = null,
    // Id of the DLL mod that declares this setting.
    [property: JsonPropertyName("mod")] string? Mod = null,
    // Key of the setting whose Mod Settings entry lists this one; the DLL works it out (see ModCatalog).
    [property: JsonPropertyName("entry")] string? Entry = null,
    // Only on the setting that starts an entry.
    [property: JsonPropertyName("heading")] string? Heading = null,
    [property: JsonPropertyName("entryTitle")] string? EntryTitle = null,
    [property: JsonPropertyName("migratesFrom")] IniLocation? MigratesFrom = null,
    // An Int's named values in display order; the INI still stores the number, and the GUI shows a picker.
    [property: JsonPropertyName("valueLabels")] IReadOnlyList<SettingValueLabel>? ValueLabels = null
)
{
    /// <summary>Where an <c>exe:</c> editor's program is: the plugin's folder for a plugin's setting, else null for RSMods.exe's.</summary>
    [JsonIgnore]
    public string? SetupFolder { get; init; }

    /// <summary>The plugin that declares the setting; null for RSMods' own mods.</summary>
    [JsonIgnore]
    public string? PluginId { get; init; }
}
