#nullable enable
using RSMods.Core.Settings;

namespace RSMods.Core.Tests;

public sealed class LabelledIntSettingTests
{
    private const string Manifest = """
        [
          { "key": "TuningPedal", "ini": { "section": "Mod Settings", "name": "TuningPedal" }, "type": "Int",
            "default": "0", "label": "Pedal", "category": "Mod Settings",
            "valueLabels": [ { "value": 0, "label": "None" }, { "value": 1, "label": "Digitech Whammy DT" },
                             { "value": 2, "label": "Digitech Whammy Bass" } ] },
          { "key": "PedalChannel", "ini": { "section": "Mod Settings", "name": "PedalChannel" }, "type": "Int",
            "default": "1", "label": "Channel", "category": "Mod Settings",
            "visibleWhen": { "key": "TuningPedal", "equals": "2" } }
        ]
        """;

    private static (SettingsCoordinator Coordinator, LabelledIntSettingFieldViewModel Field) Create()
    {
        var coordinator = new SettingsCoordinator(new ManifestService(Manifest));
        var field = coordinator.Find<LabelledIntSettingFieldViewModel>("TuningPedal");
        Assert.NotNull(field);
        return (coordinator, field);
    }

    private static IniManager Ini(TemporaryDirectory directory, string text)
    {
        string path = directory.File("RSMods.ini");
        File.WriteAllText(path, text);
        var ini = new IniManager(path);
        ini.Load();
        return ini;
    }

    [Fact]
    public void ReadsTheValueLabelsFromTheManifest()
    {
        SettingDescriptor setting = new ManifestService(Manifest).AllSettings.Single(s => s.Key == "TuningPedal");

        Assert.Equal(
            [new SettingValueLabel(0, "None"), new SettingValueLabel(1, "Digitech Whammy DT"), new SettingValueLabel(2, "Digitech Whammy Bass")],
            setting.ValueLabels);
    }

    [Fact]
    public void AnIntWithoutValueLabelsStaysANumberBox()
    {
        var coordinator = new SettingsCoordinator(new ManifestService(Manifest));

        Assert.IsType<NumericSettingFieldViewModel>(coordinator.Find("PedalChannel"));
    }

    [Fact]
    public void LoadsTheStoredNumberAsItsLabelAndSavesTheNumber()
    {
        using var directory = new TemporaryDirectory();
        IniManager ini = Ini(directory, "[Mod Settings]\nTuningPedal=1\n");
        var (coordinator, field) = Create();

        coordinator.Load(ini);
        Assert.Equal("Digitech Whammy DT", field.SelectedChoice?.Label);
        Assert.False(field.IsDirty);

        field.SelectedChoice = field.Choices.Single(c => c.Label == "Digitech Whammy Bass");
        Assert.True(field.IsDirty);
        coordinator.Save(ini);

        Assert.Equal("2", ini.GetString("[Mod Settings]", "TuningPedal", "<missing>"));
        Assert.False(field.IsDirty);
    }

    [Fact]
    public void AStoredNumberWithoutALabelIsListedAndKept()
    {
        using var directory = new TemporaryDirectory();
        IniManager ini = Ini(directory, "[Mod Settings]\nTuningPedal=7\n");
        var (coordinator, field) = Create();

        coordinator.Load(ini);

        Assert.Equal(new SettingValueLabel(7, "7"), field.SelectedChoice);
        Assert.Equal(4, field.Choices.Count);
        Assert.False(field.IsDirty);

        coordinator.Save(ini);
        Assert.Equal("7", ini.GetString("[Mod Settings]", "TuningPedal", "<missing>"));
    }

    [Fact]
    public void VisibleWhenComparesTheNumber()
    {
        using var directory = new TemporaryDirectory();
        IniManager ini = Ini(directory, "[Mod Settings]\nTuningPedal=0\n");
        var (coordinator, field) = Create();
        coordinator.Load(ini);
        SettingFieldViewModel channel = coordinator.Find("PedalChannel")!;

        Assert.Equal("0", field.GetCurrentStringValue());
        Assert.False(channel.IsEnabled);

        field.SelectedChoice = field.Choices.Single(c => c.Value == 2);

        Assert.Equal("2", field.GetCurrentStringValue());
        Assert.True(channel.IsEnabled);
    }
}
