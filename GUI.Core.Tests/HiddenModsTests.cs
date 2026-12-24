#nullable enable
using System;
using System.Collections.Generic;
using System.Linq;
using RSMods.Core.Settings;
using Xunit;

namespace RSMods.Core.Tests;

public sealed class HiddenModsTests : IDisposable
{
    private readonly TemporaryDirectory _dir = new();
    private readonly IniManager _ini;
    private readonly SettingsCoordinator _coordinator;
    private readonly IReadOnlyList<ModCard> _cards;
    private readonly HiddenMods _hidden;

    public HiddenModsTests()
    {
        var manifest = new ManifestService();
        _ini = new IniManager(_dir.File("RSMods.ini"));
        _coordinator = new SettingsCoordinator(manifest);
        _coordinator.Load(_ini);
        _cards = ModCardCatalog.Build(manifest.AllSettings, _coordinator.Mods);

        Fretless.IsOn = false;
        Inlays.IsOn = false;
        _hidden = new HiddenMods(_cards);
    }

    private ModCard Fretless => Card("FretlessMod");

    private ModCard Inlays => Card("RemoveInlaysMod");

    public void Dispose() => _dir.Dispose();

    private ModCard Card(string modId) => _cards.Single(c => c.ModId == modId);

    [Fact]
    public void HidingTakesAModOffTheListAndUnhidingPutsItBack()
    {
        _hidden.Hide(Fretless);
        Assert.True(_hidden.IsHidden(Fretless));
        Assert.False(_hidden.IsListed(Fretless));
        Assert.True(_hidden.IsListed(Inlays));
        Assert.Equal(1, _hidden.Count);

        _hidden.Unhide(Fretless);
        Assert.True(_hidden.IsListed(Fretless));
        Assert.Equal(0, _hidden.Count);
    }

    [Fact]
    public void HidingChangesNoSetting()
    {
        _coordinator.Save(_ini);
        Assert.False(_coordinator.IsDirty);

        _hidden.Hide(Fretless);
        _hidden.Unhide(Fretless);

        Assert.False(_coordinator.IsDirty);
    }

    [Fact]
    public void AModThatIsOnCannotBeHidden()
    {
        Fretless.IsOn = true;

        _hidden.Hide(Fretless);

        Assert.False(_hidden.IsHidden(Fretless));
    }

    [Fact]
    public void SwitchingAHiddenModOnBringsItBackForGood()
    {
        _hidden.Hide(Fretless);
        int changes = 0;
        _hidden.Changed += (_, _) => changes++;

        Fretless.IsOn = true;
        Assert.True(_hidden.IsListed(Fretless));
        Assert.Equal(1, changes);

        Fretless.IsOn = false;
        Assert.True(_hidden.IsListed(Fretless));
        Assert.Equal("", _hidden.Stored);
    }

    [Fact]
    public void TheChoiceSurvivesARestart()
    {
        _hidden.Hide(Inlays);
        _hidden.Hide(Fretless);

        var restarted = new HiddenMods(_cards);
        restarted.Load(_hidden.Stored);

        Assert.Equal("FretlessMod,RemoveInlaysMod", restarted.Stored);
        Assert.False(restarted.IsListed(Fretless));
        Assert.False(restarted.IsListed(Inlays));
    }

    [Fact]
    public void AModSwitchedOnWhileRSModsWasClosedIsNoLongerHidden()
    {
        Fretless.IsOn = true;

        _hidden.Load("FretlessMod, RemoveInlaysMod");

        Assert.True(_hidden.IsListed(Fretless));
        Assert.Equal("RemoveInlaysMod", _hidden.Stored);
    }

    [Fact]
    public void AModWithoutACardStaysStoredButIsNotCounted()
    {
        _hidden.Load("FretlessMod,ModFromAnotherBuild");

        Assert.Equal(1, _hidden.Count);
        Assert.Equal("FretlessMod,ModFromAnotherBuild", _hidden.Stored);
    }

    [Theory]
    [InlineData("")]
    [InlineData(" , ,")]
    public void AnEmptyStoredListHidesNothing(string stored)
    {
        _hidden.Hide(Fretless);

        _hidden.Load(stored);

        Assert.Equal(0, _hidden.Count);
        Assert.Equal("", _hidden.Stored);
    }

    [Fact]
    public void ShowAllListsHiddenModsWithoutUnhidingThem()
    {
        _hidden.Hide(Fretless);

        _hidden.ShowAll = true;
        Assert.True(_hidden.IsListed(Fretless));
        Assert.True(_hidden.IsHidden(Fretless));
        Assert.Equal(1, _hidden.Count);

        _hidden.ShowAll = false;
        Assert.False(_hidden.IsListed(Fretless));
    }

    [Fact]
    public void UnhidingTheLastModEndsShowAllSoTheNextOneLeavesThePage()
    {
        _hidden.Hide(Fretless);
        _hidden.ShowAll = true;

        _hidden.Unhide(Fretless);
        _hidden.Hide(Inlays);

        Assert.False(_hidden.ShowAll);
        Assert.False(_hidden.IsListed(Inlays));
    }

    [Fact]
    public void ARevealedModIsListedAloneUntilTheRevealEnds()
    {
        _hidden.Hide(Fretless);
        _hidden.Hide(Inlays);

        _hidden.Reveal(Fretless);
        Assert.True(_hidden.IsListed(Fretless));
        Assert.False(_hidden.IsListed(Inlays));
        Assert.Equal(2, _hidden.Count);

        _hidden.EndReveal();
        Assert.False(_hidden.IsListed(Fretless));
    }

    [Fact]
    public void ARevealedModCanBeUnhiddenAndHiddenAgain()
    {
        _hidden.Hide(Fretless);
        _hidden.Reveal(Fretless);

        _hidden.Unhide(Fretless);
        _hidden.EndReveal();
        Assert.True(_hidden.IsListed(Fretless));

        _hidden.Hide(Fretless);
        _hidden.Reveal(Fretless);
        _hidden.Unhide(Fretless);
        _hidden.Hide(Fretless);
        Assert.False(_hidden.IsListed(Fretless));
    }

    [Fact]
    public void AGroupSwitchLeavesHiddenModsOff()
    {
        ModSwitchGroup cleanup = SceneCleanup();
        _hidden.Hide(Fretless);

        cleanup.IsOn = true;

        Assert.False(Fretless.IsOn);
        Assert.True(Inlays.IsOn);
    }

    [Fact]
    public void AGroupSwitchDoesNotRestoreAModHiddenSinceItWasOn()
    {
        ModSwitchGroup cleanup = SceneCleanup();
        Fretless.IsOn = true;
        Inlays.IsOn = true;
        cleanup.IsOn = false;
        _hidden.Hide(Fretless);

        cleanup.IsOn = true;

        Assert.Equal(["RemoveInlaysMod"], SceneCleanupCards().Where(c => c.IsOn).Select(c => c.ModId));
    }

    [Fact]
    public void AGroupSwitchWithEveryModHiddenStillSwitchesThemOn()
    {
        ModSwitchGroup cleanup = SceneCleanup();
        foreach (ModCard card in SceneCleanupCards())
            _hidden.Hide(card);
        _hidden.ShowAll = true;

        cleanup.IsOn = true;

        Assert.True(cleanup.IsOn);
        Assert.Equal(0, _hidden.Count);
    }

    private IReadOnlyList<ModCard> SceneCleanupCards() => ModPresentation.SceneCleanupMods.Select(Card).ToList();

    private ModSwitchGroup SceneCleanup()
    {
        IReadOnlyList<ModCard> cards = SceneCleanupCards();
        foreach (ModCard card in cards)
            card.IsOn = false;

        return new ModSwitchGroup(cards, part => _hidden.IsHidden((ModCard)part));
    }
}
