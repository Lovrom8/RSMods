#nullable enable
using System;
using System.Collections.Generic;
using System.Linq;
using RSMods.Core.Settings;
using Xunit;

namespace RSMods.Core.Tests;

public sealed class ModCatalogTests
{
    private static readonly SettingsCoordinator Coordinator = new(new ManifestService());

    private static ModEntryViewModel Mod(string rootKey) => Coordinator.Mods.Single(m => m.Key == rootKey);

    [Fact]
    public void SubSettingsAndKeyBindsLandUnderTheirMod()
    {
        ModEntryViewModel volume = Mod("VolumeControlEnabled");
        Assert.NotNull(volume.Toggle);
        Assert.Contains(volume.Fields, f => f.Key == "VolumeControlInterval");
        Assert.Contains(volume.Keybinds, k => k.Key == "MasterVolumeKey");

        ModEntryViewModel looping = Mod("AllowLooping");
        Assert.Equal(["LoopStartKey", "LoopEndKey"], looping.Keybinds.Select(k => k.Key));
        Assert.Equal(["RewindKey"], Mod("AllowRewind").Keybinds.Select(k => k.Key));
        Assert.Equal(["RRSpeedKey"], Mod("RRSpeedAboveOneHundred").Keybinds.Select(k => k.Key));
    }

    [Fact]
    public void FontSettingsAreOneEntry()
    {
        ModEntryViewModel text = Mod("OnScreenFont");

        Assert.Equal("On-Screen Text", text.Title);
        Assert.Null(text.Toggle);
        Assert.Equal(["OnScreenFont", "OnScreenFontSize"], text.Fields.Select(f => f.Key));
    }

    [Fact]
    public void EveryKeyBindBelongsToExactlyOneMod()
    {
        var keybinds = new ManifestService().AllSettings.Where(d => d.Type == SettingType.Key).Select(d => d.Key);
        var listed = Coordinator.Mods.SelectMany(m => m.Keybinds).Select(k => k.Key).ToList();

        Assert.Equal(keybinds.OrderBy(k => k), listed.OrderBy(k => k));
    }

    [Fact]
    public void AHeadingThisReleaseDoesNotKnowIsListedUnderOther()
    {
        var manifest = new ManifestService("""
            [{ "key": "LightsEnabled", "ini": { "section": "Plugin.Lights", "name": "Enabled" }, "type": "Bool",
               "default": "off", "label": "Lights", "category": "Plugins", "heading": "Stage Lights" }]
            """);

        var entry = Assert.Single(new SettingsCoordinator(manifest).Mods);

        Assert.Equal("Other", entry.Category);
    }

    [Fact]
    public void NoFieldIsListedTwice()
    {
        var listed = Coordinator.Mods
            .SelectMany(m => m.Toggle is null ? m.Fields : m.Fields.Prepend(m.Toggle))
            .Select(f => f.Key)
            .ToList();

        Assert.Equal(listed.Count, listed.Distinct(StringComparer.OrdinalIgnoreCase).Count());
    }

    [Fact]
    public void SettingsOwnedByOtherScreensAreNotListed()
    {
        var listed = Coordinator.Mods.SelectMany(m => m.Fields.Append(m.Root)).Select(f => f.Key).ToHashSet();

        Assert.DoesNotContain("TwitchSettings", listed);
        Assert.DoesNotContain("MidiCustomEditor", listed);
        Assert.DoesNotContain("MidiCustomEditorP2", listed);
        Assert.DoesNotContain("GuitarSpeakCustomEditor", listed);
        Assert.DoesNotContain("SeparateNoteColors", listed);
    }

    [Fact]
    public void ModsAreGroupedByCategoryThenSortedByTitle()
    {
        var categories = Coordinator.Mods.Select(m => m.Category).Distinct().ToList();
        Assert.Equal(ModCatalog.Categories.Where(categories.Contains), categories);

        foreach (var group in Coordinator.Mods.GroupBy(m => m.Category))
        {
            var titles = group.Select(m => m.Title).ToList();
            Assert.Equal(titles.OrderBy(t => t, StringComparer.CurrentCultureIgnoreCase), titles);
        }
    }

    [Fact]
    public void EveryHeadingTheDllDeclaresIsListed()
    {
        var headings = new ManifestService().AllSettings.Select(d => d.Heading).OfType<string>().Distinct();

        Assert.All(headings, h => Assert.Contains(h, ModCatalog.Categories));
    }

    [Fact]
    public void EverySettingNamesItsMod()
    {
        Assert.All(new ManifestService().AllSettings, d => Assert.False(string.IsNullOrEmpty(d.Mod), d.Key));
    }

    [Fact]
    public void EveryCurrentModHasItsOwnCategory()
    {
        // "Other" catches mods added to the DLL later; today's mods should each have a real heading.
        Assert.DoesNotContain(Coordinator.Mods, m => m.Category == ModCatalog.Categories[^1]);
    }

    [Fact]
    public void GatedSettingsGreyOutWithTheirModAndTheHintKeepsItsPlace()
    {
        var coordinator = new SettingsCoordinator(new ManifestService());
        ModEntryViewModel looping = coordinator.Mods.Single(m => m.Key == "AllowLooping");
        SettingFieldViewModel leadUp = looping.Fields.Single(f => f.Key == "LoopingLeadUp");

        looping.Toggle!.Value = false;
        Assert.False(looping.IsOn);
        Assert.False(leadUp.IsEnabled);
        Assert.True(looping.HasEnableHint);
        Assert.NotEmpty(looping.EnableHint);

        looping.Toggle.Value = true;
        Assert.True(looping.IsOn);
        Assert.True(leadUp.IsEnabled);
        Assert.True(looping.HasEnableHint);
        Assert.Empty(looping.EnableHint);
    }

    [Fact]
    public void ASetupProgramReplacesTheSettingsList()
    {
        SettingDescriptor[] settings =
        [
            Setting("BridgeEnabled", SettingType.Bool, "BridgeEnabled"),
            Setting("BridgeGain", SettingType.Int, "BridgeEnabled", visibleWhen: new SettingVisibilityCondition("BridgeEnabled", "1")),
            Setting("BridgeSetup", SettingType.String, "BridgeEnabled", editor: "exe:BridgeSetup.exe"),
            Setting("LoopEnabled", SettingType.Bool, "LoopEnabled"),
            Setting("LoopColors", SettingType.String, "LoopEnabled", editor: "HighwayColors"),
        ];
        var coordinator = new SettingsCoordinator(new FixedManifest(settings));

        ModEntryViewModel bridge = coordinator.Mods.Single(m => m.Key == "BridgeEnabled");
        Assert.Equal("BridgeSetup", bridge.SetupProgram?.Key);
        Assert.False(bridge.HasEnableHint);

        ModEntryViewModel loop = coordinator.Mods.Single(m => m.Key == "LoopEnabled");
        Assert.False(loop.HasSetupProgram);
    }

    private static SettingDescriptor Setting(string key, SettingType type, string entry,
        SettingVisibilityCondition? visibleWhen = null, string? editor = null) =>
        new(key, new IniLocation("Mod Settings", key), type, "0", key, null, "Other",
            null, null, null, null, null, visibleWhen, editor, Entry: entry);

    private sealed class FixedManifest(IReadOnlyList<SettingDescriptor> settings) : IManifestService
    {
        public IReadOnlyList<SettingDescriptor> AllSettings => settings;

        public SettingDescriptor? Find(string key) => settings.FirstOrDefault(s => s.Key == key);

        public IEnumerable<IGrouping<string, SettingDescriptor>> GetCategories() => settings.GroupBy(s => s.Category);
    }
}
