using System.Globalization;

namespace RSMods.Core.Tests;

public sealed class PlayTimeFormatTests
{
    [Theory]
    [InlineData(0, "0.0 h")]
    [InlineData(40.5, "40.5 h")]
    [InlineData(92.5, "92.5 h (3.9 days)")]
    [InlineData(47.94, "47.9 h")]
    [InlineData(48, "48.0 h (2.0 days)")]
    [InlineData(590.8, "590.8 h (24.6 days)")]
    [InlineData(1439.9, "1439.9 h (60.0 days)")]
    [InlineData(1440, "1440.0 h (2.0 months)")]
    [InlineData(8759.9, "8759.9 h (12.0 months)")]
    [InlineData(8760, "8760.0 h (1.0 years)")]
    [InlineData(10000, "10000.0 h (1.1 years)")]
    [InlineData(-5, "0.0 h")]
    [InlineData(double.NaN, "0.0 h")]
    public void FormatsHoursWithOneLargerUnit(double hours, string expected) =>
        Assert.Equal(expected, PlayTimeFormat.FromHours(hours));

    [Fact]
    public void SecondsConvertToHours() =>
        Assert.Equal("161.2 h (6.7 days)", PlayTimeFormat.FromSeconds(580380.25));

    [Fact]
    public void IgnoresTheCurrentCulture()
    {
        CultureInfo old = CultureInfo.CurrentCulture;
        try
        {
            CultureInfo.CurrentCulture = new CultureInfo("de-DE");
            Assert.Equal("590.8 h (24.6 days)", PlayTimeFormat.FromHours(590.8));
        }
        finally
        {
            CultureInfo.CurrentCulture = old;
        }
    }
}
