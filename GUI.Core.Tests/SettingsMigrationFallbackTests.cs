#nullable enable
using RSMods.Core.Settings;
using RSMods.Util;

namespace RSMods.Core.Tests;

public sealed class SettingsMigrationFallbackTests
{
    private const string Manifest = """
        [
          { "key": "ProfileAutoLoad", "ini": { "section": "Mod Settings", "name": "ProfileAutoLoad" }, "type": "Bool",
            "default": "on", "label": "Boolean", "category": "Settings",
            "migratesFrom": { "section": "Toggle Switches", "name": "ForceProfileLoad" } },
          { "key": "NewInt", "ini": { "section": "New", "name": "Int" }, "type": "Int",
            "default": "7", "label": "Integer", "category": "Settings",
            "migratesFrom": { "section": "Old", "name": "Int" } },
          { "key": "NewEnum", "ini": { "section": "New", "name": "Enum" }, "type": "Enum",
            "default": "manual", "label": "Enumeration", "category": "Settings", "choices": ["manual", "song"],
            "migratesFrom": { "section": "Old", "name": "Enum" } },
          { "key": "NewString", "ini": { "section": "New", "name": "String" }, "type": "String",
            "default": "default", "label": "Text", "category": "Settings",
            "migratesFrom": { "section": "Old", "name": "String" } },
          { "key": "NewColor", "ini": { "section": "New", "name": "Color" }, "type": "Color",
            "default": "ffffff", "label": "Color", "category": "Settings",
            "migratesFrom": { "section": "Old", "name": "Color" } },
          { "key": "NewKey", "ini": { "section": "Keybinds", "name": "NewKey" }, "type": "Key",
            "default": "T", "label": "Key", "category": "Keybinds",
            "migratesFrom": { "section": "Old", "name": "Key" } },
          { "key": "Unrelated", "ini": { "section": "Settings", "name": "Unrelated" }, "type": "Bool",
            "default": "on", "label": "Unrelated", "category": "Settings" }
        ]
        """;

    [Fact]
    public void ReadsLegacyValuesWithoutWritingThemOnLoadOrAnUnrelatedSave()
    {
        using var directory = new TemporaryDirectory();
        string path = directory.File("RSMods.ini");
        File.WriteAllText(path,
            "[Toggle Switches]\nForceProfileLoad=off\n" +
            "[Old]\nInt=23\nEnum=song\nString=old\nColor=abc123\nKey=VK_F5\n");

        var manifest = new ManifestService(Manifest);
        var ini = new IniManager(path);
        ini.Load();
        RsModsSettings.SeedManifestDefaults(ini, manifest);
        ini.Save();

        var coordinator = new SettingsCoordinator(manifest);
        coordinator.Load(ini);

        Assert.False(coordinator.Find<BoolSettingFieldViewModel>("ProfileAutoLoad")!.Value);
        Assert.Equal(23m, coordinator.Find<NumericSettingFieldViewModel>("NewInt")!.Value);
        Assert.Equal("song", coordinator.Find<EnumSettingFieldViewModel>("NewEnum")!.SelectedValue);
        Assert.Equal("old", coordinator.Find<StringSettingFieldViewModel>("NewString")!.Value);
        Assert.Equal("abc123", coordinator.Find<StringSettingFieldViewModel>("NewColor")!.Value);
        Assert.All(coordinator.AllFields.Where(f => f.Key != "Unrelated"), field => Assert.False(field.IsDirty));

        KeybindItem key = ManifestKeybinds.Mod(manifest, ini).Single();
        Assert.Equal(KeyConversion.VirtualKey("VK_F5"), key.GetKey());
        Assert.False(coordinator.IsDirty);

        coordinator.Find<BoolSettingFieldViewModel>("Unrelated")!.Value = false;
        coordinator.Save(ini);
        ini.Save();

        AssertOldValuesRemain(ini);
        AssertNewValuesAbsent(ini);
        Assert.Contains("ForceProfileLoad=off", File.ReadAllText(path));

        coordinator.Find<BoolSettingFieldViewModel>("ProfileAutoLoad")!.Value = true;
        coordinator.Save(ini);
        ini.Save();

        Assert.Equal("on", ini.GetString("[Mod Settings]", "ProfileAutoLoad"));
        Assert.Equal("off", ini.GetString("[Toggle Switches]", "ForceProfileLoad"));
    }

    [Fact]
    public void CurrentValuesWinOverLegacyValuesForEverySettingType()
    {
        using var directory = new TemporaryDirectory();
        string path = directory.File("RSMods.ini");
        File.WriteAllText(path,
            "[Toggle Switches]\nForceProfileLoad=off\n" +
            "[Old]\nInt=23\nEnum=song\nString=old\nColor=abc123\nKey=VK_F5\n" +
            "[New]\nInt=31\nEnum=manual\nString=current\nColor=fedcba\n" +
            "[Mod Settings]\nProfileAutoLoad=on\n" +
            "[Keybinds]\nNewKey=VK_F6\n");

        var manifest = new ManifestService(Manifest);
        var ini = new IniManager(path);
        ini.Load();
        RsModsSettings.SeedManifestDefaults(ini, manifest);
        var coordinator = new SettingsCoordinator(manifest);
        coordinator.Load(ini);

        Assert.True(coordinator.Find<BoolSettingFieldViewModel>("ProfileAutoLoad")!.Value);
        Assert.Equal(31m, coordinator.Find<NumericSettingFieldViewModel>("NewInt")!.Value);
        Assert.Equal("manual", coordinator.Find<EnumSettingFieldViewModel>("NewEnum")!.SelectedValue);
        Assert.Equal("current", coordinator.Find<StringSettingFieldViewModel>("NewString")!.Value);
        Assert.Equal("fedcba", coordinator.Find<StringSettingFieldViewModel>("NewColor")!.Value);
        Assert.Equal(KeyConversion.VirtualKey("VK_F6"), ManifestKeybinds.Mod(manifest, ini).Single().GetKey());
    }

    [Fact]
    public void UsesDefaultsWithoutAddingEitherKeyWhenBothLocationsAreMissing()
    {
        using var directory = new TemporaryDirectory();
        string path = directory.File("RSMods.ini");
        File.WriteAllText(path, "[Settings]\nUnrelated=on\n");

        var manifest = new ManifestService(Manifest);
        var ini = new IniManager(path);
        ini.Load();
        RsModsSettings.SeedManifestDefaults(ini, manifest);
        var coordinator = new SettingsCoordinator(manifest);
        coordinator.Load(ini);

        Assert.True(coordinator.Find<BoolSettingFieldViewModel>("ProfileAutoLoad")!.Value);
        Assert.Equal(7m, coordinator.Find<NumericSettingFieldViewModel>("NewInt")!.Value);
        Assert.Equal("manual", coordinator.Find<EnumSettingFieldViewModel>("NewEnum")!.SelectedValue);
        Assert.Equal("default", coordinator.Find<StringSettingFieldViewModel>("NewString")!.Value);
        Assert.Equal("ffffff", coordinator.Find<StringSettingFieldViewModel>("NewColor")!.Value);
        Assert.Equal(KeyConversion.VirtualKey("T"), ManifestKeybinds.Mod(manifest, ini).Single().GetKey());
        Assert.False(coordinator.IsDirty);

        ini.Save();
        AssertNewValuesAbsent(ini);
        AssertOldValuesAbsent(ini);
        Assert.DoesNotContain("NewKey=", File.ReadAllText(path));
    }

    private static void AssertOldValuesRemain(IniManager ini)
    {
        Assert.Equal("off", ini.GetString("[Toggle Switches]", "ForceProfileLoad"));
        Assert.Equal("23", ini.GetString("[Old]", "Int"));
        Assert.Equal("song", ini.GetString("[Old]", "Enum"));
        Assert.Equal("old", ini.GetString("[Old]", "String"));
        Assert.Equal("abc123", ini.GetString("[Old]", "Color"));
        Assert.Equal("VK_F5", ini.GetString("[Old]", "Key"));
    }

    private static void AssertNewValuesAbsent(IniManager ini)
    {
        Assert.False(ini.TryGetString("[Mod Settings]", "ProfileAutoLoad", out _));
        Assert.False(ini.TryGetString("[New]", "Int", out _));
        Assert.False(ini.TryGetString("[New]", "Enum", out _));
        Assert.False(ini.TryGetString("[New]", "String", out _));
        Assert.False(ini.TryGetString("[New]", "Color", out _));
        Assert.False(ini.TryGetString("[Keybinds]", "NewKey", out _));
    }

    private static void AssertOldValuesAbsent(IniManager ini)
    {
        Assert.False(ini.TryGetString("[Toggle Switches]", "ForceProfileLoad", out _));
        Assert.False(ini.TryGetString("[Old]", "Int", out _));
        Assert.False(ini.TryGetString("[Old]", "Enum", out _));
        Assert.False(ini.TryGetString("[Old]", "String", out _));
        Assert.False(ini.TryGetString("[Old]", "Color", out _));
        Assert.False(ini.TryGetString("[Old]", "Key", out _));
    }
}
