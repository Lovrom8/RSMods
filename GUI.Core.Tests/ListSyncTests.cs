#nullable enable
using System.Collections.ObjectModel;
using System.Collections.Specialized;
using System.Linq;
using RSMods.Core.Util;
using Xunit;

namespace RSMods.Core.Tests;

public sealed class ListSyncTests
{
    [Theory]
    [InlineData("a b c", "a c")]
    [InlineData("a c", "a b c d")]
    [InlineData("a b c", "")]
    [InlineData("", "a b")]
    [InlineData("a b", "c d")]
    [InlineData("a b c", "c a b")]
    public void TheShownListEndsUpAsTheWantedOne(string before, string wanted)
    {
        var shown = new ObservableCollection<string>(Items(before));

        ListSync.Update(shown, Items(wanted));

        Assert.Equal(Items(wanted), shown);
    }

    [Fact]
    public void OnlyTheItemThatWentIsRemoved()
    {
        var shown = new ObservableCollection<string>(Items("a b c"));
        var changes = new List<NotifyCollectionChangedEventArgs>();
        shown.CollectionChanged += (_, e) => changes.Add(e);

        ListSync.Update(shown, Items("a c"));

        NotifyCollectionChangedEventArgs change = Assert.Single(changes);
        Assert.Equal(NotifyCollectionChangedAction.Remove, change.Action);
        Assert.Equal(1, change.OldStartingIndex);
    }

    private static string[] Items(string list) => list.Split(' ', StringSplitOptions.RemoveEmptyEntries);
}
