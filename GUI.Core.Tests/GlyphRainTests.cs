namespace RSMods.Core.Tests;

public sealed class GlyphRainTests
{
    [Fact]
    public void TheGlyphSetHoldsFretsNotesAndTabSymbols()
    {
        string[] glyphs = GlyphRainField.Glyphs;
        for (int fret = 0; fret <= 24; fret++)
            Assert.Contains(fret.ToString(), glyphs);
        foreach (string note in new[] { "E", "A", "D", "G", "B", "C", "F", "C#", "F#" })
            Assert.Contains(note, glyphs);
        foreach (string symbol in new[] { "h", "p", "/", "\\", "~", "x", "b", "r" })
            Assert.Contains(symbol, glyphs);
        Assert.Equal(glyphs.Length, glyphs.Distinct().Count());
    }

    [Fact]
    public void FadeIsNothingAtTheTopOfTheBandAndFullAtTheBottom()
    {
        Assert.Equal(0, GlyphRainField.Fade(0));
        Assert.Equal(1, GlyphRainField.Fade(1));
        Assert.Equal(0, GlyphRainField.Fade(-3));
        Assert.Equal(1, GlyphRainField.Fade(7));
    }

    [Fact]
    public void FadeOnlyGrowsDownTheBand()
    {
        double last = -1;
        for (int i = 0; i <= 100; i++)
        {
            double fade = GlyphRainField.Fade(i / 100.0);
            Assert.True(fade >= last);
            last = fade;
        }

        Assert.True(GlyphRainField.Fade(0.25) < GlyphRainField.Fade(0.75));
    }

    [Fact]
    public void TheTrailFadesFromTheLeadingGlyph()
    {
        Assert.Equal(1, GlyphRainField.TrailStrength(0, 6));
        Assert.True(GlyphRainField.TrailStrength(5, 6) > 0);
        Assert.True(GlyphRainField.TrailStrength(3, 6) < GlyphRainField.TrailStrength(1, 6));
        Assert.Equal(0, GlyphRainField.TrailStrength(6, 6));
        Assert.Equal(0, GlyphRainField.TrailStrength(-1, 6));
    }

    [Fact]
    public void AGlyphIsStableForARowAndAlwaysInTheSet()
    {
        for (int row = 0; row < 200; row++)
        {
            int glyph = GlyphRainField.GlyphIndex(7, 3, row);
            Assert.InRange(glyph, 0, GlyphRainField.Glyphs.Length - 1);
            Assert.Equal(glyph, GlyphRainField.GlyphIndex(7, 3, row));
        }
    }

    [Fact]
    public void ANewStreamInTheSameColumnDoesNotRepeatTheOldOne()
    {
        int same = 0;
        for (int row = 0; row < 100; row++)
        {
            if (GlyphRainField.GlyphIndex(7, 3, row) == GlyphRainField.GlyphIndex(7, 4, row))
                same++;
        }

        Assert.True(same < 20);
    }

    [Fact]
    public void QuarterTurnsAreFewAndNeverMoreThanAHalfTurn()
    {
        int turned = 0;
        for (int glyph = 0; glyph < GlyphRainField.Glyphs.Length; glyph++)
        {
            int turns = GlyphRainField.QuarterTurns(glyph);
            Assert.InRange(turns, 0, 2);
            if (turns > 0)
                turned++;
        }

        Assert.InRange(turned, 1, GlyphRainField.Glyphs.Length / 2);
    }

    [Fact]
    public void ResizeSizesTheGridAndKeepsStreamsOfColumnsThatStay()
    {
        var field = new GlyphRainField(1);
        field.Resize(10, 12);
        Assert.Equal(10, field.Columns);
        Assert.Equal(12, field.Rows);

        double head = field.Head(3);
        int length = field.Length(3);
        field.Resize(20, 15);
        Assert.Equal(20, field.Columns);
        Assert.Equal(head, field.Head(3));
        Assert.Equal(length, field.Length(3));

        field.Resize(5, 15);
        Assert.Equal(5, field.Columns);
    }

    [Fact]
    public void StepMovesFallingStreamsDown()
    {
        var field = new GlyphRainField(2);
        field.Resize(30, 40);
        var before = Enumerable.Range(0, 30).Select(field.Head).ToArray();
        var falling = Enumerable.Range(0, 30).Where(field.IsFalling).ToArray();
        Assert.NotEmpty(falling);

        field.Step(0.05);
        foreach (int c in falling.Where(field.IsFalling))
            Assert.True(field.Head(c) > before[c]);
    }

    [Fact]
    public void AStreamThatLeavesTheBandRestsThenStartsAgainAtTheTop()
    {
        var field = new GlyphRainField(3);
        field.Resize(1, 8);
        bool rested = false;
        bool restarted = false;
        double previous = field.Head(0);
        for (int i = 0; i < 4000; i++)
        {
            field.Step(0.05);
            if (!field.IsFalling(0))
                rested = true;
            else if (rested && field.Head(0) < previous)
                restarted = true;
            previous = field.Head(0);
            if (restarted)
                break;
        }

        Assert.True(rested);
        Assert.True(restarted);
        Assert.InRange(field.Length(0), GlyphRainField.MinLength, GlyphRainField.MaxLength);
    }

    [Theory]
    [InlineData(400, 300, 860, 560)]
    [InlineData(859.5, 560, 860, 560)]
    [InlineData(1360, 860, 1360, 860)]
    [InlineData(double.NaN, double.PositiveInfinity, 860, 560)]
    public void ASmallerSizeIsRaisedToTheMinimum(double width, double height, double expectedWidth, double expectedHeight)
    {
        Assert.Equal(expectedWidth, WindowLimits.ClampWidth(width));
        Assert.Equal(expectedHeight, WindowLimits.ClampHeight(height));
    }
}
