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

    // A setting that records its own undo, the way the settings pages do.
    private sealed class Setting(ChangeTracker tracker)
    {
        private int _value;

        public int Value
        {
            get => _value;
            set
            {
                int old = _value;
                _value = value;
                tracker.Record(() => Value = old);
            }
        }
    }

    [Fact]
    public void RedoReappliesWhatUndoTookBack()
    {
        var tracker = new ChangeTracker();
        var setting = new Setting(tracker);

        setting.Value = 1;
        setting.Value = 2;
        Assert.False(tracker.CanRedo);

        Assert.True(tracker.Undo());
        Assert.Equal(1, setting.Value);
        Assert.True(tracker.CanRedo);

        Assert.True(tracker.Redo());
        Assert.Equal(2, setting.Value);
        Assert.False(tracker.CanRedo);

        Assert.True(tracker.Undo());
        Assert.True(tracker.Undo());
        Assert.Equal(0, setting.Value);
        Assert.True(tracker.Redo());
        Assert.True(tracker.Redo());
        Assert.Equal(2, setting.Value);
        Assert.Equal(2, tracker.ChangeCount);
    }

    [Fact]
    public void NewEditForgetsTheRedo()
    {
        var tracker = new ChangeTracker();
        var setting = new Setting(tracker);

        setting.Value = 1;
        tracker.Undo();
        Assert.True(tracker.CanRedo);

        setting.Value = 5;
        Assert.False(tracker.CanRedo);
        Assert.False(tracker.Redo());
        Assert.Equal(5, setting.Value);
    }
}
