#nullable enable
using RSMods.Core.Settings;

namespace RSMods.Core.Tests;

/// <summary>
/// A plugin's settings come from the &lt;Id&gt;.manifest.json beside its DLL, and only while the player has it switched
/// on, as the DLL loads it.
/// </summary>
public sealed class PluginManifestTests
{
    private const string Core = """
        [
          { "key": "CoreEnabled", "ini": { "section": "Toggle Switches", "name": "CoreEnabled" }, "type": "Bool",
            "default": "off", "label": "Core", "category": "Toggle Switches", "mod": "CoreMod" }
        ]
        """;

    private static string Setting(string key, string extra = "") => $$"""
        { "key": "{{key}}", "ini": { "section": "Plugin.{{key}}", "name": "Enabled" }, "type": "Bool",
          "default": "off", "label": "{{key}}", "category": "Plugins", "mod": "{{key}}Mod"{{extra}} }
        """;

    private static void AddPlugin(TemporaryDirectory game, string id, params string[] settings)
    {
        string folder = Path.Combine(game.Path, "RSMods", "Plugins", id);
        Directory.CreateDirectory(folder);
        File.WriteAllText(Path.Combine(folder, $"{id}.manifest.json"), $"[{string.Join(",", settings)}]");
    }

    private static void SwitchOn(TemporaryDirectory game, params string[] ids) =>
        File.WriteAllText(game.File("RSMods.ini"), "[Plugins]\n" + string.Concat(ids.Select(id => $"{id}=on\n")));

    [Fact]
    public void ASwitchedOnPluginsSettingsFollowTheCoreOnes()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "DropPedal", Setting("DropPedalEnabled"));
        SwitchOn(game, "DropPedal");

        var manifest = new ManifestService(Core, game.Path);

        Assert.Equal(["CoreEnabled", "DropPedalEnabled"], manifest.AllSettings.Select(d => d.Key));
        Assert.Equal("DropPedalEnabledMod", manifest.Find("DropPedalEnabled")?.Mod);
        Assert.Empty(manifest.PluginProblems);
    }

    [Theory]
    [InlineData("[Plugins]\nDropPedal=off\n")]
    [InlineData("[Plugins]\nDropPedal=On\n")]
    [InlineData("")]
    public void APluginThatIsNotSwitchedOnAddsNothing(string ini)
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "DropPedal", Setting("DropPedalEnabled"));
        File.WriteAllText(game.File("RSMods.ini"), ini);

        var manifest = new ManifestService(Core, game.Path);

        Assert.Null(manifest.Find("DropPedalEnabled"));
        Assert.Empty(manifest.PluginProblems);
    }

    [Fact]
    public void SwitchingAPluginOnOrOffChangesTheSettingsUntilItIsSwitchedBack()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "DropPedal", Setting("DropPedalEnabled", """, "choices": ["a", "b"]"""));
        AddPlugin(game, "Tuner", Setting("TunerEnabled"));
        SwitchOn(game, "DropPedal");
        var manifest = new ManifestService(Core, game.Path);
        Assert.False(manifest.PluginSettingsChanged(game.Path));

        SwitchOn(game, "DropPedal", "Tuner");
        Assert.True(manifest.PluginSettingsChanged(game.Path));

        SwitchOn(game);
        Assert.True(manifest.PluginSettingsChanged(game.Path));

        SwitchOn(game, "DropPedal");
        Assert.False(manifest.PluginSettingsChanged(game.Path));
    }

    [Fact]
    public void AnUpdateChangesTheSettingsOnlyWhenItDeclaresOthers()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "DropPedal", Setting("DropPedalEnabled"));
        SwitchOn(game, "DropPedal");
        var manifest = new ManifestService(Core, game.Path);

        AddPlugin(game, "DropPedal", Setting("DropPedalEnabled"));
        Assert.False(manifest.PluginSettingsChanged(game.Path));

        AddPlugin(game, "DropPedal", Setting("DropPedalEnabled"), Setting("DropPedalVolume"));
        Assert.True(manifest.PluginSettingsChanged(game.Path));
    }

    [Fact]
    public void APluginWithoutSettingsChangesNothingButOneThatCannotShowItsOwnDoes()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "Quiet");
        var manifest = new ManifestService(Core, game.Path);

        SwitchOn(game, "Quiet");
        Assert.False(manifest.PluginSettingsChanged(game.Path));

        File.Delete(Path.Combine(game.Path, "RSMods", "Plugins", "Quiet", "Quiet.manifest.json"));
        Assert.True(manifest.PluginSettingsChanged(game.Path));
    }

    [Fact]
    public void AFolderWhoseNameIsNotAnIdIsIgnored()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "Drop Pedal", Setting("DropPedalEnabled"));
        SwitchOn(game, "Drop Pedal");

        Assert.Null(new ManifestService(Core, game.Path).Find("DropPedalEnabled"));
    }

    [Fact]
    public void AFragmentRepeatingACoreKeyIsLeftOutWhole()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "Clash", Setting("ClashEnabled"), Setting("coreenabled"));
        SwitchOn(game, "Clash");

        var manifest = new ManifestService(Core, game.Path);

        Assert.Null(manifest.Find("ClashEnabled"));
        Assert.Single(manifest.AllSettings);
        Assert.Contains("Clash", Assert.Single(manifest.PluginProblems));
    }

    [Fact]
    public void BetweenTwoPluginsWithOneKeyTheFirstByIdKeepsIt()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "Alpha", Setting("SharedEnabled"));
        AddPlugin(game, "Beta", Setting("SharedEnabled"), Setting("BetaEnabled"));
        SwitchOn(game, "Beta", "Alpha");

        var manifest = new ManifestService(Core, game.Path);

        Assert.Equal(["CoreEnabled", "SharedEnabled"], manifest.AllSettings.Select(d => d.Key));
        Assert.Contains("Beta", Assert.Single(manifest.PluginProblems));
    }

    [Fact]
    public void AFragmentUsingABuiltInModsIdIsLeftOut()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "Clash", """
            { "key": "ClashEnabled", "ini": { "section": "Plugin.Clash", "name": "Enabled" }, "type": "Bool",
              "default": "off", "label": "Clash", "category": "Plugins", "mod": "CoreMod" }
            """);
        SwitchOn(game, "Clash");

        var manifest = new ManifestService(Core, game.Path);

        Assert.Null(manifest.Find("ClashEnabled"));
        Assert.Contains("CoreMod", Assert.Single(manifest.PluginProblems));
    }

    [Fact]
    public void APluginsModIsListedApartFromRsModsOwn()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "DropPedal", Setting("DropPedalEnabled"));
        SwitchOn(game, "DropPedal");
        var manifest = new ManifestService(Core, game.Path);

        var cards = ModCardCatalog.Build(manifest.AllSettings, new SettingsCoordinator(manifest).Mods);
        var sorted = ModCardCatalog.Sort(cards, ModCardSort.Category);

        Assert.Equal([null, "DropPedal"], sorted.Select(c => c.PluginId));
        Assert.Equal([ModPresentation.OtherCategory, ModPresentation.CommunityCategory], sorted.Select(c => c.Category));
    }

    [Fact]
    public void AKeyRepeatedInsideOneFragmentLeavesItOut()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "Twice", Setting("TwiceEnabled"), Setting("TwiceEnabled"));
        SwitchOn(game, "Twice");

        var manifest = new ManifestService(Core, game.Path);

        Assert.Null(manifest.Find("TwiceEnabled"));
        Assert.Single(manifest.PluginProblems);
    }

    [Fact]
    public void APluginsSetupProgramIsStartedFromItsFolder()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "Pedal", Setting("PedalEnabled"), Setting("PedalSetup", """, "editor": "exe:PedalSetup.exe" """));
        SwitchOn(game, "Pedal");

        var manifest = new ManifestService(Core, game.Path);

        Assert.Empty(manifest.PluginProblems);
        SettingDescriptor setup = manifest.Find("PedalSetup")!;
        string folder = Path.Combine(game.Path, "RSMods", "Plugins", "Pedal");
        Assert.Equal(folder, setup.SetupFolder);
        Assert.Equal(Path.Combine(folder, "PedalSetup.exe"), SetupApp.Resolve(setup.Editor!, setup.SetupFolder!));
        Assert.Null(manifest.Find("PedalEnabled")!.SetupFolder);
    }

    [Theory]
    [InlineData(""", "editor": "HighwayColors" """)]
    [InlineData(""", "editor": "exe:..\\Setup.exe" """)]
    [InlineData(""", "editor": "exe:Setup.bat" """)]
    [InlineData(""", "editedBy": "GuitarSpeak" """)]
    public void AFragmentNamingAnEditorIsLeftOut(string editor)
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "Editor", Setting("EditorEnabled", editor));
        SwitchOn(game, "Editor");

        var manifest = new ManifestService(Core, game.Path);

        Assert.Null(manifest.Find("EditorEnabled"));
        Assert.Contains("editor", Assert.Single(manifest.PluginProblems));
    }

    [Theory]
    [InlineData(""" "ini": {} """)]
    [InlineData(""" "ini": { "section": null, "name": "Enabled" } """)]
    [InlineData(""" "ini": { "section": "Plugin.Broken" } """)]
    [InlineData(""" "default": null """)]
    [InlineData(""" "label": null """)]
    [InlineData(""" "migratesFrom": {} """)]
    [InlineData(""" "visibleWhen": { "key": "BrokenEnabled" } """)]
    [InlineData(""" "visibleWhen": { "equals": "on" } """)]
    [InlineData(""" "choices": ["a", null] """)]
    [InlineData(""" "valueLabels": [null] """)]
    [InlineData(""" "valueLabels": [{ "value": 1 }] """)]
    public void AFragmentWithAnUnfinishedSettingIsLeftOut(string field)
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "Broken", Setting("BrokenEnabled", $", {field}"));
        SwitchOn(game, "Broken");

        var manifest = new ManifestService(Core, game.Path);

        Assert.Null(manifest.Find("BrokenEnabled"));
        Assert.Contains("BrokenEnabled", Assert.Single(manifest.PluginProblems));
    }

    [Theory]
    [InlineData(null)]
    [InlineData("not json")]
    [InlineData("[{}]")]
    [InlineData("[null]")]
    public void AMissingOrBrokenFragmentIsReported(string? content)
    {
        using var game = new TemporaryDirectory();
        string folder = Path.Combine(game.Path, "RSMods", "Plugins", "Broken");
        Directory.CreateDirectory(folder);
        if (content is not null)
            File.WriteAllText(Path.Combine(folder, "Broken.manifest.json"), content);
        SwitchOn(game, "Broken");

        var manifest = new ManifestService(Core, game.Path);

        Assert.Single(manifest.AllSettings);
        Assert.Contains("Broken", Assert.Single(manifest.PluginProblems));
    }

    [Fact]
    public void WithoutAPluginsFolderNothingChanges()
    {
        using var game = new TemporaryDirectory();

        var manifest = new ManifestService(Core, game.Path);

        Assert.Single(manifest.AllSettings);
        Assert.Empty(manifest.PluginProblems);
    }
}
