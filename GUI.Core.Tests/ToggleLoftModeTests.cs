#nullable enable
using System.IO;
using System.Linq;
using RSMods.Core.Settings;
using Xunit;

namespace RSMods.Core.Tests;

public sealed class ToggleLoftModeTests
{
    // Reported: the Toggle Loft mode never changed from "manual" in the saved ini.
    [Theory]
    [InlineData("song")]
    [InlineData("startup")]
    public void ChangingTheLoftModeSavesIt(string mode)
    {
        using var dir = new TemporaryDirectory();
        string path = dir.File("RSMods.ini");
        File.WriteAllLines(path, ["[Toggle Switches]", "ToggleLoft = on", "ToggleLoftWhen = manual"]);

        var manifest = new ManifestService();
        var ini = new IniManager(path);
        ini.Load();
        var coordinator = new SettingsCoordinator(manifest);
        coordinator.Load(ini);

        var cards = ModCardCatalog.Build(manifest.AllSettings, coordinator.Mods);
        var entry = cards.Single(c => c.ModId == "LoftMod").Entries.Single(e => e.Key == "ToggleLoftEnabled");
        var when = entry.Values.OfType<EnumSettingFieldViewModel>().Single(f => f.Key == "ToggleLoftWhen");

        Assert.True(when.IsEnabled);
        Assert.Equal("manual", when.SelectedValue);

        when.SelectedValue = mode;
        Assert.True(coordinator.IsDirty);
        coordinator.Save(ini);
        ini.Save();

        var reloaded = new IniManager(path);
        reloaded.Load();
        Assert.Equal(mode, reloaded.GetString("[Toggle Switches]", "ToggleLoftWhen", "missing"));
        Assert.Equal("on", reloaded.GetString("[Toggle Switches]", "ToggleLoft", "missing"));
    }
}
