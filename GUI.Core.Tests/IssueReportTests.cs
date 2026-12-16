#nullable enable
using System;
using RS2014_Mod_Installer.Core;
using RSMods.Core.Util;

namespace RSMods.Core.Tests;

public sealed class IssueReportTests
{
    private static readonly string[] AllAsio = ["avrt.dll", "RS_ASIO.dll", "RS_ASIO.ini"];

    private static IssueReportInput Input(string[] present, string[] missing) =>
        new("Windows 11 Home 24H2 (build 26100.2894), X64", "1.2.8.4-c556a657", "Remastered (September 2022)", present, missing);

    private static string BodyOf(string url) =>
        Uri.UnescapeDataString(url[(url.IndexOf("?body=", StringComparison.Ordinal) + 6)..]);

    [Fact]
    public void IssueHasTheTemplateAndSetup()
    {
        string url = IssueReport.Url(Input(AllAsio, []));
        string body = BodyOf(url);

        Assert.StartsWith(IssueReport.NewIssueUrl + "?body=", url);
        Assert.Contains("### What happened?", body);
        Assert.Contains("- **OS:** Windows 11 Home 24H2 (build 26100.2894), X64", body);
        Assert.Contains("- **Game Build:** Remastered (September 2022)", body);
        Assert.Contains("- **RSMods:** 1.2.8.4-c556a657", body);
        Assert.Contains("- **RS_ASIO:** Installed", body);
    }

    [Fact]
    public void IssueNamesTheSwitchedOnPlugins()
    {
        string[] plugins =
        [
            "DropPedal 1.2.0.0 by Cheesewizard, not verified, SHA-256 0123456789abcdef",
            "Metronome2, verified, SHA-256 fedcba9876543210",
        ];

        string body = BodyOf(IssueReport.Url(Input(AllAsio, []) with { Plugins = plugins }));

        Assert.Contains($"- **Plugins:** {plugins[0]}; {plugins[1]}", body);
        Assert.Contains("- **Plugins:** None", BodyOf(IssueReport.Url(Input(AllAsio, []))));
    }

    [Fact]
    public void IssueLinkStaysWellUnderGitHubsLimit()
    {
        Assert.True(IssueReport.Url(Input(["RS_ASIO.dll"], ["avrt.dll", "RS_ASIO.ini"])).Length < 4000);
    }

    [Theory]
    [InlineData(GameBuild.September2022, null, "Remastered (September 2022)")]
    [InlineData(GameBuild.LearnAndPlayDecember2024, null, "Learn & Play (December 2024)")]
    [InlineData(GameBuild.Unreadable, null, "Not checked: Rocksmith was running")]
    [InlineData(GameBuild.Unknown, "0123456789ABCDEF0123", "Unknown build (SHA-256 0123456789ABCDEF)")]
    [InlineData(GameBuild.Unknown, null, "Unknown build")]
    public void RocksmithBuildIsNamed(GameBuild build, string? hash, string expected)
    {
        Assert.Equal(expected, IssueReport.RocksmithBuildName(build, hash));
    }

    [Theory]
    [InlineData(new string[0], new[] { "avrt.dll", "RS_ASIO.dll", "RS_ASIO.ini" }, "Not installed")]
    [InlineData(new[] { "RS_ASIO.dll", "RS_ASIO.ini" }, new[] { "avrt.dll" }, "Partly installed (missing avrt.dll)")]
    [InlineData(new[] { "avrt.dll", "RS_ASIO.dll", "RS_ASIO.ini" }, new string[0], "Installed")]
    public void RsAsioStateSaysWhatIsThere(string[] present, string[] missing, string expected)
    {
        Assert.Equal(expected, IssueReport.RsAsioState(present, missing));
    }
}
