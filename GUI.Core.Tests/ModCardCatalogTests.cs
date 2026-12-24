#nullable enable
using System;
using System.Collections.Generic;
using System.Linq;
using RSMods.Core.Settings;
using Xunit;

namespace RSMods.Core.Tests;

public sealed class ModCardCatalogTests : IDisposable
{
    private readonly TemporaryDirectory _dir = new();
    private readonly IniManager _ini;
    private readonly SettingsCoordinator _coordinator;
    private readonly IReadOnlyList<ModCard> _cards;

    public ModCardCatalogTests()
    {
        var manifest = new ManifestService();
        _ini = new IniManager(_dir.File("RSMods.ini"));
        _coordinator = new SettingsCoordinator(manifest);
        _coordinator.Load(_ini);
        _cards = ModCardCatalog.Build(manifest.AllSettings, _coordinator.Mods);
    }

    public void Dispose() => _dir.Dispose();

    private ModCard Card(string modId) => _cards.Single(c => c.ModId == modId);

    private ModCardEntry Entry(string modId, string key) => Card(modId).Entries.Single(e => e.Key == key);

    private static void Unbound(ModCardEntry entry) => entry.SetKeyValues(entry.Keybinds.Select(_ => "").ToList());

    private static void Bound(ModCardEntry entry) => entry.SetKeyValues(entry.Keybinds.Select(k => k.Default).ToList());

    [Fact]
    public void EveryManifestModGetsOneCard()
    {
        var mods = new ManifestService().AllSettings.Select(d => d.Mod).OfType<string>().Distinct().OrderBy(m => m);

        Assert.Equal(mods, _cards.Select(c => c.ModId).OrderBy(m => m));
    }

    [Fact]
    public void ACardWithSeveralEntriesDescribesItselfNotItsFirstEntry()
    {
        var repeating = _cards
            .Where(c => c.Entries.Count > 1 && c.Entries.Any(e => e.Description == c.Description))
            .Select(c => c.ModId);

        Assert.Empty(repeating);
    }

    [Fact]
    public void EveryManifestSettingIsOnOneCardOnce()
    {
        // Left out on purpose: values a bespoke editor owns, buttons that only said where to go, support-only values.
        var skipped = new HashSet<string>(["TwitchSettings", "MidiCustomEditor", "MidiCustomEditorP2", "GuitarSpeakCustomEditor"], StringComparer.OrdinalIgnoreCase);
        var expected = new ManifestService().AllSettings
            .Where(d => d.Mod is not null && string.IsNullOrEmpty(d.EditedBy) && !skipped.Contains(d.Key) && !ModPresentation.HiddenSettings.Contains(d.Key))
            .Select(d => d.Key)
            .OrderBy(k => k, StringComparer.OrdinalIgnoreCase)
            .ToList();

        var shown = _cards
            .SelectMany(c => c.Entries)
            .SelectMany(e => e.Values.Select(v => v.Key).Concat(e.Keybinds.Select(k => k.Key)).Concat(e.Toggle is { } t ? [t.Key] : []))
            .OrderBy(k => k, StringComparer.OrdinalIgnoreCase)
            .ToList();

        Assert.Equal(expected, shown);
    }

    [Fact]
    public void FpsCounterIsOneOnScreenCardWhoseOptionsFollowItsSwitch()
    {
        ModCard fps = Card("FpsCounterMod");
        Assert.False(fps.HasOwnPage);
        Assert.Equal("On-Screen Info", fps.Category);

        ModCardEntry counter = Entry("FpsCounterMod", "FpsCounterEnabled");
        string[] readouts = ["FpsCounterFrameTime", "FpsCounterLongestFrame", "FpsCounterBootTime", "FpsCounterUptime"];
        var values = readouts.Select(key => counter.Values.Single(v => v.Key == key)).ToList();

        counter.IsOn = false;
        Assert.All(values, v => Assert.False(v.IsEnabled));

        counter.IsOn = true;
        Assert.All(values, v => Assert.True(v.IsEnabled));
    }

    [Fact]
    public void RiffRepeaterIsOneCardWithItsEntriesInOrder()
    {
        ModCard rr = Card("RiffRepeaterMod");

        Assert.True(rr.IsGroup);
        Assert.Equal(["AllowRewind", "AllowLooping", "RRSpeedAboveOneHundred", "LinearRiffRepeater"], rr.Entries.Select(e => e.Key));
        Assert.Equal("Rewind", rr.Entries[0].Title);
        Assert.Contains(rr.Entries[0].Values, v => v.Key == "RewindBy");
        Assert.Equal(["RewindKey"], rr.Entries[0].Keybinds.Select(k => k.Key));
    }

    [Fact]
    public void SupportOnlyHostIsNotAnEntry()
    {
        ModCard menu = Card("SettingsMenuMod");

        Assert.DoesNotContain(menu.Entries, e => e.Key == "DetectedHost");
        Assert.Contains(menu.Entries, e => e.Key == "HostOverride");
        Assert.Equal("SettingsMenuEnabled", menu.SingleSwitch?.Key);
    }

    [Fact]
    public void OwnPageModsKeepTheirSwitchUnlessLinkOnly()
    {
        Assert.True(Card("GuitarSpeakMod").ShowsSwitchOnList);
        Assert.True(Card("ProfileAutoLoadMod").ShowsSwitchOnList);
        Assert.False(Card("MidiMod").ShowsSwitchOnList);
        Assert.False(Card("ExtendedRangeMod").ShowsSwitchOnList);
        Assert.False(Card("UplayLoginMod").ShowsSwitchOnList);
        Assert.False(Card("TwitchMod").ShowsSwitchOnList);
        Assert.False(Card("TwitchMod").HasSwitch);
        Assert.True(Card("LoftMod").ShowsSwitchOnList);
        Assert.False(Card("LoftMod").HasOwnPage);
    }

    [Fact]
    public void MidiPlayersHaveIndependentSwitchesAndKeybinds()
    {
        _ini.SetString("[Toggle Switches]", "AutoTuneForSong", "on");
        _coordinator.Load(_ini);
        var card = Card("MidiMod");

        Assert.Equal(ModPage.Midi, card.Placement.Page);
        Assert.Equal(["AutoTuneForSong", "AutoTuneForSongP2"], card.Entries.Select(e => e.Key));

        var playerOne = card.Entries[0];
        var playerTwo = card.Entries[1];
        Assert.True(playerOne.IsOn);
        Assert.False(playerTwo.IsOn);
        Assert.Equal(["TuningOffsetKey", "ManualMidiAutoTuneKey"], playerOne.Keybinds.Select(k => k.Key));
        Assert.Equal(["TuningOffsetKeyP2", "ManualMidiAutoTuneKeyP2"], playerTwo.Keybinds.Select(k => k.Key));

        playerTwo.IsOn = true;
        playerTwo.SetKeyValues(["", ""]);
        Assert.False(playerTwo.NeedsKey);
        _coordinator.Save(_ini);
        Assert.Equal("on", _ini.GetString("[Toggle Switches]", "AutoTuneForSongP2"));
        Assert.Equal("on", _ini.GetString("[Toggle Switches]", "AutoTuneForSong"));
    }

    [Fact]
    public void GroupIsOnWhileAnyPartIsOn()
    {
        ModCard rr = Card("RiffRepeaterMod");
        Assert.False(rr.IsOn);

        Entry("RiffRepeaterMod", "AllowLooping").IsOn = true;

        Assert.True(rr.IsOn);
    }

    [Fact]
    public void GroupOffRemembersItsPartsAndOnRestoresThem()
    {
        ModCard rr = Card("RiffRepeaterMod");
        Entry("RiffRepeaterMod", "AllowLooping").IsOn = true;
        Entry("RiffRepeaterMod", "LinearRiffRepeater").IsOn = true;

        rr.IsOn = false;
        Assert.All(rr.Entries, e => Assert.False(e.IsOn));

        rr.IsOn = true;
        Assert.Equal(["AllowLooping", "LinearRiffRepeater"], rr.Entries.Where(e => e.IsOn).Select(e => e.Key));
    }

    [Fact]
    public void GroupOnWithNothingRememberedTurnsEveryPartOn()
    {
        ModCard rr = Card("RiffRepeaterMod");

        rr.IsOn = true;

        Assert.All(rr.Entries, e => Assert.True(e.IsOn));
    }

    [Fact]
    public void GroupSwitchOverCardsWorksTheSameWay()
    {
        var cleanup = new ModSwitchGroup(ModPresentation.SceneCleanupMods.Select(id => (IModSwitch)Card(id)).ToList());
        Card("FretlessMod").IsOn = true;

        cleanup.IsOn = false;
        Assert.False(Card("FretlessMod").IsOn);

        cleanup.IsOn = true;
        Assert.True(Card("FretlessMod").IsOn);
        Assert.False(Card("LoftMod").IsOn);
    }

    [Fact]
    public void CardSwitchWritesTheSameIniKey()
    {
        Card("RemoveInlaysMod").IsOn = true;
        Card("RiffRepeaterMod").IsOn = true;

        _coordinator.Save(_ini);

        Assert.Equal("on", _ini.GetString("[Toggle Switches]", "Inlays"));
        Assert.Equal("on", _ini.GetString("[Toggle Switches]", "AllowRewind"));
        Assert.Equal("on", _ini.GetString("[Toggle Switches]", "LinearRiffRepeater"));
    }

    [Fact]
    public void OnKeyEntryWithEveryKeyEmptyNeedsAKey()
    {
        ModCardEntry loft = Entry("LoftMod", "ToggleLoftEnabled");
        loft.IsOn = true;
        Assert.Equal("manual", loft.Mode?.SelectedValue);

        Unbound(loft);
        Assert.True(loft.NeedsKey);
        Assert.True(Card("LoftMod").NeedsKey);

        Bound(loft);
        Assert.False(loft.NeedsKey);
    }

    [Fact]
    public void ModeOtherThanOnKeyNeedsNoKey()
    {
        ModCardEntry loft = Entry("LoftMod", "ToggleLoftEnabled");
        loft.IsOn = true;
        Unbound(loft);

        loft.Mode!.SelectedValue = "startup";

        Assert.False(loft.NeedsKey);
    }

    [Fact]
    public void OffEntryNeedsNoKey()
    {
        ModCardEntry rewind = Entry("RiffRepeaterMod", "AllowRewind");
        Unbound(rewind);

        Assert.False(rewind.NeedsKey);

        rewind.IsOn = true;
        Assert.True(rewind.NeedsKey);
    }

    [Fact]
    public void KeyOptionalEntriesNeverNeedAKey()
    {
        ModCardEntry metronome = Entry("MetronomeMod", "MetronomeEnabled");
        metronome.IsOn = true;
        Unbound(metronome);

        Assert.False(metronome.NeedsKey);
    }

    [Fact]
    public void ChoiceRootNeedsAKeyOnlyOnKey()
    {
        ModCardEntry scan = Entry("EnumerationMod", "ForceReEnumerationEnabled");
        Unbound(scan);
        var choice = (EnumSettingFieldViewModel)scan.Source.Root;

        choice.SelectedValue = "manual";
        Assert.True(scan.IsOn);
        Assert.True(scan.NeedsKey);

        choice.SelectedValue = "automatic";
        Assert.False(scan.NeedsKey);

        choice.SelectedValue = "off";
        Assert.False(scan.IsOn);
        Assert.False(scan.NeedsKey);
    }

    [Fact]
    public void ModWaitingForAKeyIsNotCountedAsApplied()
    {
        ModCardEntry loft = Entry("LoftMod", "ToggleLoftEnabled");
        loft.IsOn = true;
        Unbound(loft);
        Card("FretlessMod").IsOn = true;
        int before = ModCardCatalog.CountApplied(_cards);

        Assert.False(Card("LoftMod").IsApplied);
        Assert.Equal(1, ModCardCatalog.CountNeedingKey(_cards));

        Bound(loft);
        Assert.True(Card("LoftMod").IsApplied);
        Assert.Equal(before + 1, ModCardCatalog.CountApplied(_cards));
        Assert.Equal(0, ModCardCatalog.CountNeedingKey(_cards));
    }

    [Fact]
    public void GroupWithOneWorkingPartIsApplied()
    {
        ModCardEntry rewind = Entry("RiffRepeaterMod", "AllowRewind");
        rewind.IsOn = true;
        Unbound(rewind);
        Assert.False(Card("RiffRepeaterMod").IsApplied);

        Entry("RiffRepeaterMod", "LinearRiffRepeater").IsOn = true;

        Assert.True(Card("RiffRepeaterMod").IsApplied);
        Assert.True(Card("RiffRepeaterMod").NeedsKey);
    }

    [Fact]
    public void CategorySortPutsModsListCategoriesFirstThenOwnPages()
    {
        var sorted = ModCardCatalog.Sort(_cards, ModCardSort.Category);

        int firstOwnPage = sorted.ToList().FindIndex(c => c.HasOwnPage);
        Assert.All(sorted.Take(firstOwnPage), c => Assert.False(c.HasOwnPage));
        Assert.All(sorted.Skip(firstOwnPage), c => Assert.True(c.HasOwnPage));
        Assert.Equal("RiffRepeaterMod", sorted[0].ModId);
        var orders = sorted.Take(firstOwnPage).Select(c => c.Placement.CategoryOrder).ToList();
        Assert.Equal(orders.OrderBy(o => o), orders);
    }

    [Fact]
    public void EnabledSortUsesTheSnapshotTakenWhenPicked()
    {
        Card("FretlessMod").IsOn = true;
        var snapshot = ModCardCatalog.EnabledSnapshot(_cards);

        Card("FretlessMod").IsOn = false;
        Card("RemoveInlaysMod").IsOn = true;
        var sorted = ModCardCatalog.Sort(_cards, ModCardSort.Enabled, snapshot);

        Assert.True(sorted.ToList().FindIndex(c => c.ModId == "FretlessMod") < sorted.ToList().FindIndex(c => c.ModId == "RemoveInlaysMod"));
    }

    [Fact]
    public void SearchMatchesEntriesValuesAndKeys()
    {
        Assert.True(Card("RiffRepeaterMod").Matches("loop"));
        Assert.True(Card("RiffRepeaterMod").Matches("Rewind Song"));
        Assert.False(Card("FretlessMod").Matches("loop"));
        Assert.True(Card("FretlessMod").Matches(""));
    }
}
