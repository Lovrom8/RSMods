using System;
using RSMods.Core.Update;

namespace RSMods.Core.Tests;

public class InstalledBuildTests
{
    private static readonly Version Running = new(1, 2, 8, 4);

    [Theory]
    [InlineData(null, null)]
    [InlineData("", "")]
    [InlineData("Something else", "Releases: someone/Fork 9.0")]
    public void OfficialBuild_IsUpdatedFromRSModsReleases(string? specialBuild, string? privateBuild)
    {
        ReleaseSource? source = InstalledBuild.Classify(specialBuild, privateBuild, Running);

        Assert.Equal(new ReleaseSource(InstalledBuild.OfficialRepo, Running), source);
    }

    [Fact]
    public void CustomBuild_IsUpdatedFromTheRepoItDeclares()
    {
        ReleaseSource? source = InstalledBuild.Classify("External mods: AudioBridge", "Releases: someone/RocksmithAudioBridge 0.3.0", Running);

        Assert.Equal(new ReleaseSource("someone/RocksmithAudioBridge", new Version(0, 3, 0)), source);
    }

    [Theory]
    [InlineData(null)]
    [InlineData("")]
    [InlineData("Releases: someone/RocksmithAudioBridge")]
    [InlineData("Releases: someone/../../evil 0.3.0")]
    [InlineData("Releases: someone/RocksmithAudioBridge v0.3")]
    public void CustomBuild_WithoutAValidDeclaration_ChecksNoReleases(string? privateBuild)
    {
        Assert.Null(InstalledBuild.Classify("External mods: AudioBridge", privateBuild, Running));
    }

    [Fact]
    public void MissingDll_IsTreatedAsOfficial()
    {
        using var folder = new TemporaryDirectory();

        Assert.Equal(new ReleaseSource(InstalledBuild.OfficialRepo, Running), InstalledBuild.Releases(folder.Path, Running));
        Assert.Equal(new ReleaseSource(InstalledBuild.OfficialRepo, Running), InstalledBuild.Releases(null, Running));
    }
}
