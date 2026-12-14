using RSMods.Core.Settings;

namespace RSMods.Core.Tests;

public sealed class DefaultProfileTests
{
    private const string Json = """
        {"Profiles":[
          {"PlayerName":"Alpha","UniqueID":"AA11","LastModified":100.0},
          {"PlayerName":"Bravo","UniqueID":"BB22","LastModified":300.5},
          {"PlayerName":"Charlie","UniqueID":"CC33","LastModified":200.0},
          {"PlayerName":"Delta","UniqueID":"DD44"}]}
        """;

    private static string? Choose(string json, bool autoLoad, string toLoad = "", string remembered = "")
    {
        using var temporary = new TemporaryDirectory();
        ProfileCodec.Encode(json, temporary.File("LocalProfiles.json"), [1, 2, 3, 4]);
        return new ProfileService(() => temporary.Path).ChooseDefaultProfile(autoLoad, toLoad, remembered);
    }

    [Theory]
    [InlineData(true, "alpha", null, "Alpha")]
    [InlineData(true, "", null, "Charlie")]
    [InlineData(false, "Alpha", null, "Bravo")]
    [InlineData(true, "Alpha", "Bravo", "Bravo")]
    [InlineData(true, "Alpha", "Removed", "Alpha")]
    public void InitialSelectionUsesLiveSettingsUnlessThePageHasAValidPick(
        bool enabled, string wanted, string? previous, string expected)
    {
        using var temporary = new TemporaryDirectory();
        ProfileCodec.Encode(Json, temporary.File("LocalProfiles.json"), [1, 2, 3, 4]);
        var profiles = new ProfileService(() => temporary.Path);
        var settings = new SettingsCoordinator(new ManifestService());
        settings.Find<BoolSettingFieldViewModel>("ProfileAutoLoad")!.Value = enabled;
        settings.Find<StringSettingFieldViewModel>("ProfileToLoad")!.Value = wanted;
        settings.Find<StringSettingFieldViewModel>("AutoProfile")!.Value = "CC33";

        Assert.Equal(expected, profiles.ChooseInitialProfile(settings, profiles.GetAvailableProfiles().Keys, previous));
        Assert.Equal(wanted, settings.Find<StringSettingFieldViewModel>("ProfileToLoad")!.Value);
    }

    [Fact]
    public void AutoLoadNameWinsOverLatestUse()
    {
        Assert.Equal("Alpha", Choose(Json, true, toLoad: "alpha"));
    }

    [Fact]
    public void AutoLoadRememberedIdComesNext()
    {
        Assert.Equal("Charlie", Choose(Json, true, toLoad: "Nobody", remembered: "cc33"));
    }

    [Fact]
    public void WithoutAutoLoadTheLatestLastModifiedWins()
    {
        Assert.Equal("Bravo", Choose(Json, false, toLoad: "Alpha", remembered: "AA11"));
        Assert.Equal("Bravo", Choose(Json, true, toLoad: "Nobody"));
    }

    [Fact]
    public void TiesGoToTheFirstInTheFile()
    {
        string tied = """{"Profiles":[{"PlayerName":"One","UniqueID":"1","LastModified":5.0},{"PlayerName":"Two","UniqueID":"2","LastModified":5.0}]}""";
        Assert.Equal("One", Choose(tied, false));
    }

    [Fact]
    public void MissingOrUnusableTimesGiveNull()
    {
        string none = """{"Profiles":[{"PlayerName":"One","UniqueID":"1"},{"PlayerName":"Two","UniqueID":"2","LastModified":"soon"},{"PlayerName":"Three","UniqueID":"3","LastModified":0}]}""";
        Assert.Null(Choose(none, false));
    }

    [Fact]
    public void AnUnreadableFileGivesNull()
    {
        using var temporary = new TemporaryDirectory();
        File.WriteAllText(temporary.File("LocalProfiles.json"), "not a profile list");
        Assert.Null(new ProfileService(() => temporary.Path).ChooseDefaultProfile(false, "", ""));
        Assert.Null(new ProfileService(() => Path.Combine(temporary.Path, "missing")).ChooseDefaultProfile(true, "A", "B"));
    }
}
