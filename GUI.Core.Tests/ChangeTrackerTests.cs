using System.Collections.Generic;
using RSMods.Core.Settings;
using Xunit;

namespace RSMods.Core.Tests;

public sealed class ChangeTrackerTests
{
    [Fact]
    public void UndoRunsInReverseOrder()
    {
        var tracker = new ChangeTracker();
        var undone = new List<int>();

        tracker.Record(() => undone.Add(1));
        tracker.Record(() => undone.Add(2));

        Assert.True(tracker.Undo());
        Assert.True(tracker.Undo());
        Assert.False(tracker.Undo());
        Assert.Equal([2, 1], undone);
    }

    [Fact]
    public void RevertUndoesEveryChangeInReverseOrder()
    {
        var tracker = new ChangeTracker();
        var undone = new List<int>();

        tracker.Record(() => undone.Add(1));
        tracker.Record(() => undone.Add(2));
        tracker.Record(() => undone.Add(3));
        tracker.Revert();

        Assert.Equal([3, 2, 1], undone);
        Assert.Equal(0, tracker.ChangeCount);
    }

    [Fact]
    public void SaveResetsTheCountAndMakesCurrentValueTheUndoBaseline()
    {
        var tracker = new ChangeTracker();
        int value = 0;
        SetValue(1);
        SetValue(2);

        tracker.MarkSaved();
        Assert.Equal(0, tracker.ChangeCount);

        SetValue(3);
        Assert.True(tracker.Undo());
        Assert.Equal(2, value);
        Assert.Equal(0, tracker.ChangeCount);

        void SetValue(int next)
        {
            int previous = value;
            value = next;
            tracker.Record(() => value = previous);
        }
    }

    [Fact]
    public void AChangeThenUndoCountsAsNone()
    {
        var tracker = new ChangeTracker();
        int value = 0;
        int previous = value;
        value = 1;
        tracker.Record(() => value = previous);

        Assert.True(tracker.Undo());

        Assert.Equal(0, value);
        Assert.Equal(0, tracker.ChangeCount);
    }
}
