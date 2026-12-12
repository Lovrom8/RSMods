#nullable enable
using RSMods.Core.Midi;
using Xunit;

namespace RSMods.Core.Tests;

public sealed class SoftwarePedalSettingsTests
{
    [Fact]
    public void ProgramChangeRoundTrips()
    {
        PedalMessage message = PedalMessage.Parse("24, PC, 4", defaultController: 0);

        Assert.Equal(new PedalMessage(PedalMessageType.ProgramChange, 5, 0, 24), message);
        Assert.Equal("24, PC, 4", message.Serialize());
    }

    [Fact]
    public void ControlChangeRoundTrips()
    {
        PedalMessage message = PedalMessage.Parse("45, CC, 12, 15", defaultController: 0);

        Assert.Equal(new PedalMessage(PedalMessageType.ControlChange, 13, 15, 45), message);
        Assert.Equal("45, CC, 12, 15", message.Serialize());
    }

    [Fact]
    public void EmptyIsOff()
    {
        PedalMessage message = PedalMessage.Parse("", defaultController: 1);

        Assert.Equal(PedalMessageType.Off, message.Type);
        Assert.Equal(1, message.Channel);
        Assert.Equal(1, message.Controller);
        Assert.Equal("", message.Serialize());
    }

    [Fact]
    public void HandTypedValuesAreReadAsMeant()
    {
        PedalMessage message = PedalMessage.Parse("0,cc,25", defaultController: 1);

        Assert.Equal(PedalMessageType.ControlChange, message.Type);
        Assert.Equal(10, message.Channel); // 25 % 16 = 9, counted from 0
        Assert.Equal(1, message.Controller);
        Assert.Equal("0, CC, 9, 1", message.Serialize());
    }

    [Fact]
    public void OutOfRangeValuesAreClamped()
    {
        PedalMessage message = PedalMessage.Parse("300, CC, 0, -5", defaultController: 0);

        Assert.Equal(127, message.EndValue);
        Assert.Equal(0, message.Controller);
    }

    [Fact]
    public void TriggersRoundTripSorted()
    {
        var triggers = PedalTriggers.Parse("-1 40, -2 30, 0 64", out bool problems);

        Assert.False(problems);
        Assert.Equal("-2 30, -1 40, 0 64", PedalTriggers.Serialize(triggers));
    }

    [Fact]
    public void BadTriggerEntriesAreDroppedAndFlagged()
    {
        var triggers = PedalTriggers.Parse("-1 40, 5, x 3, -1 99, ", out bool problems);

        Assert.True(problems);
        Assert.Equal([new PedalTrigger(-1, 40)], triggers);
    }

    [Fact]
    public void NoTriggersIsEmpty()
    {
        Assert.Empty(PedalTriggers.Parse("", out bool problems));
        Assert.False(problems);
        Assert.Equal("", PedalTriggers.Serialize([]));
    }

    [Theory]
    [InlineData(0, "No shift")]
    [InlineData(-1, "1 semitone down")]
    [InlineData(-2, "2 semitones down")]
    [InlineData(3, "3 semitones up")]
    public void ShiftsAreDescribed(int shift, string text) => Assert.Equal(text, PedalTriggers.DescribeShift(shift));
}
