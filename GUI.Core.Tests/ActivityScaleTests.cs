namespace RSMods.Core.Tests;

public sealed class ActivityScaleTests
{
    [Fact]
    public void TheBusiestPathFillsTheTrack() => Assert.Equal(ActivityScale.TrackSweep, ActivityScale.Sweep(1161, 1161), 9);

    [Fact]
    public void NoPlaysDrawNoArc()
    {
        Assert.Equal(0, ActivityScale.Sweep(0, 1161));
        Assert.Equal(0, ActivityScale.Sweep(0, 0));
    }

    [Fact]
    public void ArcsUseTheCompressedScale()
    {
        // 270 * ln(71) / ln(1162): a linear scale would draw 16 degrees.
        Assert.Equal(163.07, ActivityScale.Sweep(70, 1161), 2);
        Assert.Equal(Math.Log(561) / Math.Log(1162) * 270, ActivityScale.Sweep(560, 1161), 9);
    }

    [Fact]
    public void ASinglePlayStillShowsWhenNothingElseIsPlayed() => Assert.Equal(ActivityScale.TrackSweep, ActivityScale.Sweep(1, 1), 9);

    [Fact]
    public void MoreThanTheBusiestNeverShrinksTheArc() => Assert.True(ActivityScale.Sweep(500, 100) > ActivityScale.TrackSweep);

    [Theory]
    [InlineData(1161, 1791, 64.8)]
    [InlineData(0, 1791, 0)]
    [InlineData(5, 0, 0)]
    public void PercentIsOfAllPlays(long plays, long total, double expected) =>
        Assert.Equal(expected, ActivityScale.Percent(plays, total), 1);

    [Fact]
    public void ReadoutNamesThePathItsCountAndShare() =>
        Assert.Equal("Lead: 1,161 plays · 64.8% of plays", ActivityScale.Describe("Lead", 1161, 1791));

    [Fact]
    public void ReadoutOfAProfileWithNoPlaysIsZero() =>
        Assert.Equal("Bass: 0 plays · 0.0% of plays", ActivityScale.Describe("Bass", 0, 0));
}
