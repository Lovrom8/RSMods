using RS2014_Mod_Installer.Core;
using RSMods.Core;

namespace RSMods.Core.Tests;

public sealed class SetupReadinessTests
{
    private static readonly AsioSetupFacts NoAsio = new(false, true, null, null, null, null);
    private static readonly WwiseCheckResult NoWwise = new(WwiseStatus.NotInstalled, null, []);

    private static IReadOnlyList<ReadinessRow> Build(string? folder = @"C:\Game", bool gameFound = true, bool iniFound = true, GameBuild build = GameBuild.September2022,
        AsioSetupFacts? asio = null, WwiseCheckResult? wwise = null) =>
        SetupReadiness.Build(folder, gameFound, build, iniFound, asio ?? NoAsio, wwise ?? NoWwise);

    private static ReadinessRow Row(IReadOnlyList<ReadinessRow> rows, string label) => rows.Single(r => r.Label == label);

    [Fact]
    public void ListsTheFiveRowsInOrder() =>
        Assert.Equal(
            ["Game build detected", "Rocksmith folder", "Rocksmith.ini", "RS_ASIO", "Wwise (optional)"],
            Build().Select(r => r.Label));

    [Fact]
    public void AFoundGameShowsItsFolderAndBuild()
    {
        IReadOnlyList<ReadinessRow> rows = Build();

        Assert.Equal(new ReadinessRow(ReadyState.Ok, "Rocksmith folder", @"C:\Game", SetupTarget.Folders), Row(rows, "Rocksmith folder"));
        Assert.Equal(new ReadinessRow(ReadyState.Ok, "Game build detected", "Remastered (September 2022)", SetupTarget.Folders), Row(rows, "Game build detected"));
        Assert.Equal(ReadyState.Ok, Row(rows, "Rocksmith.ini").State);
        Assert.EndsWith("Rocksmith.ini", Row(rows, "Rocksmith.ini").Detail);
    }

    [Theory]
    [InlineData(null, false)]
    [InlineData("", false)]
    [InlineData(@"C:\Elsewhere", false)]
    public void WithoutAGameTheFolderAndIniAreNotDetected(string? folder, bool gameFound)
    {
        IReadOnlyList<ReadinessRow> rows = Build(folder, gameFound, iniFound: true);

        Assert.Equal(new ReadinessRow(ReadyState.Warn, "Rocksmith folder", "Not found", SetupTarget.Folders), Row(rows, "Rocksmith folder"));
        Assert.Equal("No bought copy of Rocksmith 2014 detected", Row(rows, "Game build detected").Detail);
        Assert.Equal(new ReadinessRow(ReadyState.Unknown, "Rocksmith.ini", "Path not detected", SetupTarget.RocksmithIni), Row(rows, "Rocksmith.ini"));
    }

    [Theory]
    [InlineData(GameBuild.September2022, ReadyState.Ok, "Remastered (September 2022)")]
    [InlineData(GameBuild.LearnAndPlayDecember2024, ReadyState.Ok, "Learn & Play (December 2024)")]
    [InlineData(GameBuild.OlderRemastered, ReadyState.Warn, "Older Remastered build. Update the game through Steam")]
    [InlineData(GameBuild.Unreadable, ReadyState.Warn, "Rocksmith is running. Close it to check the build")]
    [InlineData(GameBuild.Unknown, ReadyState.Warn, "Unknown build. Mods may not apply")]
    [InlineData(GameBuild.NotFound, ReadyState.Warn, "Unknown build. Mods may not apply")]
    public void TheBuildRowNamesTheInstalledBuild(GameBuild build, ReadyState state, string detail) =>
        Assert.Equal(new ReadinessRow(state, "Game build detected", detail, SetupTarget.Folders), Row(Build(build: build), "Game build detected"));

    [Fact]
    public void AMissingIniIsNotDetected() =>
        Assert.Equal(ReadyState.Unknown, Row(Build(iniFound: false), "Rocksmith.ini").State);

    [Fact]
    public void RsAsioIsOptional() =>
        Assert.Equal(new ReadinessRow(ReadyState.Unknown, "RS_ASIO", "Not set up · optional", SetupTarget.RsAsio), Row(Build(), "RS_ASIO"));

    [Fact]
    public void AnInstalledRsAsioNamesItsDriverAndBuffer()
    {
        var asio = new AsioSetupFacts(true, true, "Focusrite USB ASIO", "custom", 96, "0");

        Assert.Equal(new ReadinessRow(ReadyState.Ok, "RS_ASIO", "Focusrite USB ASIO · 96 samples", SetupTarget.RsAsio), Row(Build(asio: asio), "RS_ASIO"));
    }

    [Fact]
    public void RsAsioShowsHostBufferAndWasapi()
    {
        Assert.Equal("Dev · Buffer matches the game · WASAPI output enabled",
            Row(Build(asio: new AsioSetupFacts(true, true, "Dev", "host", null, "1")), "RS_ASIO").Detail);
        Assert.Equal("WASAPI output: ask each launch",
            Row(Build(asio: new AsioSetupFacts(true, true, null, "driver", null, "-1")), "RS_ASIO").Detail);
    }

    [Fact]
    public void RsAsioWithAsioOffLeavesTheDriverOut()
    {
        ReadinessRow row = Row(Build(asio: new AsioSetupFacts(true, false, "Dev", "custom", 96, "0")), "RS_ASIO");

        Assert.Equal(ReadyState.Ok, row.State);
        Assert.Equal("Installed", row.Detail);
    }

    [Fact]
    public void AReadyWwiseShowsItsFolderAndVersion()
    {
        var install = new WwiseInstall(@"C:\Wwise 2021.1.0", "2021.1.0", 2021, true);
        var wwise = new WwiseCheckResult(WwiseStatus.Ready, install, [install]);

        Assert.Equal(new ReadinessRow(ReadyState.Ok, "Wwise (optional)", @"C:\Wwise 2021.1.0 · Version 2021.1.0", SetupTarget.Folders), Row(Build(wwise: wwise), "Wwise (optional)"));
    }

    [Fact]
    public void AnUnsupportedWwiseSaysSo()
    {
        var install = new WwiseInstall(@"C:\Wwise 2018.1.0", "2018.1.0", 2018, true);
        var wwise = new WwiseCheckResult(WwiseStatus.Incompatible, null, [install]);

        Assert.Equal(new ReadinessRow(ReadyState.Warn, "Wwise (optional)", @"C:\Wwise 2018.1.0 · Version 2018.1.0 · Unsupported by the existing audio converter", SetupTarget.Folders),
            Row(Build(wwise: wwise), "Wwise (optional)"));
    }

    [Fact]
    public void NoWwiseIsNotDetected() =>
        Assert.Equal(new ReadinessRow(ReadyState.Warn, "Wwise (optional)", "Not detected", SetupTarget.Folders), Row(Build(), "Wwise (optional)"));
}
