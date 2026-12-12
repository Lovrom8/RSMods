namespace RSMods.Core.Tests;

public sealed class ProfileIdsTests
{
    // One profile's UniqueID from LocalProfiles.json and the AutoProfile value the DLL wrote for it.
    private const string UniqueId = "97CCE6AD412B447DAC28C9DA3A0CAEB1";
    private const string Remembered = "97cce6ad447d412bdac928acb1ae0c3a";

    [Fact]
    public void TheDllsWordOrderMatchesTheUniqueId()
    {
        Assert.Equal(Remembered, ProfileIds.ToRemembered(UniqueId));
        Assert.True(ProfileIds.Matches(UniqueId, Remembered));
    }

    [Fact]
    public void TheSameStringStillMatches() =>
        Assert.True(ProfileIds.Matches(UniqueId, UniqueId.ToLowerInvariant()));

    [Theory]
    [InlineData("97CCE6AD412B447DAC28C9DA3A0CAEB1", "0cbfc9290d8b4af7be9a5d82b36ec6d7")]
    [InlineData("97CCE6AD412B447DAC28C9DA3A0CAEB1", "")]
    [InlineData("", "97cce6ad447d412bdac928acb1ae0c3a")]
    [InlineData("not an id", "97cce6ad447d412bdac928acb1ae0c3a")]
    public void OtherIdsDoNotMatch(string uniqueId, string remembered) =>
        Assert.False(ProfileIds.Matches(uniqueId, remembered));

    [Fact]
    public void TheRememberedProfileIsChosenByItsDllId()
    {
        const string json = """
            {"Profiles":[
              {"PlayerName":"Borbs","UniqueID":"97CCE6AD412B447DAC28C9DA3A0CAEB1","LastModified":100.0},
              {"PlayerName":"Other","UniqueID":"0CBFC9290D8B4AF7BE9A5D82B36EC6D7","LastModified":300.0}]}
            """;
        using var temporary = new TemporaryDirectory();
        ProfileCodec.Encode(json, temporary.File("LocalProfiles.json"), [1, 2, 3, 4]);

        string? chosen = new ProfileService(() => temporary.Path).ChooseDefaultProfile(true, "", Remembered);

        Assert.Equal("Borbs", chosen);
    }
}
