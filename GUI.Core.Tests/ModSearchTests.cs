#nullable enable
using System;
using System.Collections.Generic;
using System.Linq;
using RSMods.Core.Settings;
using Xunit;

namespace RSMods.Core.Tests;

public sealed class ModSearchTests : IDisposable
{
    private readonly TemporaryDirectory _dir = new();
    private readonly IReadOnlyList<ModCard> _cards;

    public ModSearchTests()
    {
        var manifest = new ManifestService();
        var coordinator = new SettingsCoordinator(manifest);
        coordinator.Load(new IniManager(_dir.File("RSMods.ini")));
        _cards = ModCardCatalog.Build(manifest.AllSettings, coordinator.Mods);
    }

    public void Dispose() => _dir.Dispose();

    [Theory]
    [InlineData("Rewind", "Rewind song", 0)]
    [InlineData("rew", "Rewind song", 0)]
    [InlineData("song", "Rewind song", 1)]
    [InlineData("wind", "Rewind song", 2)]
    [InlineData("rewind  SONG", "Rewind song", 0)]
    public void RankSaysHowWellTheTitleMatches(string query, string title, int rank) =>
        Assert.Equal(rank, SearchMatch.Rank(query, title));

    [Fact]
    public void AWordOnlyTheOtherTextsHoldRanksLast()
    {
        Assert.Equal(3, SearchMatch.Rank("loop", "Riff Repeater", "Changes speed, rewind and loop settings."));
        Assert.Equal(SearchMatch.NoMatch, SearchMatch.Rank("loop", "Riff Repeater", "Changes speed."));
    }

    [Fact]
    public void EveryWordOfTheQueryHasToMatch()
    {
        Assert.Equal(SearchMatch.NoMatch, SearchMatch.Rank("rewind xylophone", "Rewind song", "Rewinds the song."));
        Assert.True(SearchMatch.Rank("song rewinds", "Rewind song", "Rewinds the song.") >= 0);
    }

    [Theory]
    [InlineData("")]
    [InlineData("   ")]
    [InlineData(null)]
    public void NothingMatchesAnEmptyQuery(string? query)
    {
        Assert.Equal(SearchMatch.NoMatch, SearchMatch.Rank(query, "Rewind"));
        Assert.Empty(ModSearch.Find(_cards, query));
    }

    [Fact]
    public void ANameFindsItsMod()
    {
        IReadOnlyList<ModSearchHit> hits = ModSearch.Find(_cards, "Riff Repeater");

        ModSearchHit hit = Assert.Single(hits, h => h.Kind == ModSearchKind.Mod && h.Card.ModId == "RiffRepeaterMod");
        Assert.Equal(0, hit.Rank);
    }

    [Fact]
    public void AnEntryOfAMultiEntryCardIsASettingOnThatCard()
    {
        IReadOnlyList<ModSearchHit> hits = ModSearch.Find(_cards, "Rewind");

        ModSearchHit entry = Assert.Single(hits, h => h.Kind == ModSearchKind.Setting && h.Entry?.Key == "AllowRewind" && h.Field is null);
        Assert.Equal("RiffRepeaterMod", entry.Card.ModId);
        Assert.Equal("Rewind", entry.Title);
    }

    [Fact]
    public void AValueIsFoundByItsLabelAndNamesTheFieldAndTheCardsMod()
    {
        IReadOnlyList<ModSearchHit> hits = ModSearch.Find(_cards, "Rewind by");

        ModSearchHit value = Assert.Single(hits, h => h.Field?.Key == "RewindBy");
        Assert.Equal(ModSearchKind.Setting, value.Kind);
        Assert.Equal("RiffRepeaterMod", value.Card.ModId);
        Assert.Equal("Riff Repeater", value.Hint);
    }

    [Fact]
    public void AKeyIsFoundByItsLabelWithItsPositionInTheEntry()
    {
        IReadOnlyList<ModSearchHit> hits = ModSearch.Find(_cards, "Rewind song");

        ModSearchHit key = Assert.Single(hits, h => h.Kind == ModSearchKind.Hotkey && h.Entry?.Key == "AllowRewind");
        Assert.Equal(0, key.KeybindIndex);
        Assert.Equal(key.Entry!.Keybinds[0].Label, key.Title);
    }

    [Fact]
    public void TheOnlyEntryOfACardIsNotListedAsASettingOfItself()
    {
        foreach (ModCard card in _cards.Where(c => c.Entries.Count == 1))
        {
            IEnumerable<ModSearchHit> hits = ModSearch.Find(_cards, card.Name)
                .Where(h => h.Card == card && h.Kind == ModSearchKind.Setting && h.Entry == card.Entries[0] && h.Field is null);

            Assert.Empty(hits);
        }
    }

    [Fact]
    public void HiddenSupportSettingsAreNotFound() =>
        Assert.DoesNotContain(ModSearch.Find(_cards, "DetectedHost"), h => h.Field?.Key == "DetectedHost");
}
