#nullable enable
using RS2014_Mod_Installer.Core;
using RSMods.Core;
using Xunit;

namespace RSMods.Core.Tests;

public sealed class GameBuildPresentationTests
{
    [Fact]
    public void SupportedBuild_ProducesSupportedBadgeWithoutUnknownHash()
    {
        GameBuildInfo info = GameBuilds.IdentifyByHash("0D42E2FF3C7AF6843ECB81259CC64F1DDEFA1397B7CE53FDCF0A05D0B61A0DC3");
        GameBuildBadge badge = GameBuildPresentation.Describe(info);

        Assert.Equal("supported", badge.StatusKey);
        Assert.Equal("Supported", badge.BadgeText);
        Assert.Equal("Remastered (September 2022)", badge.BuildName);
        Assert.Equal("Released 2022-09-10", badge.ReleaseDateText);
        Assert.False(badge.ShowUnknownHash);
        Assert.Equal(string.Empty, badge.UnknownHash);
    }

    [Fact]
    public void OlderRemasteredBuild_ProducesUnsupportedBadgeWithGuidance()
    {
        GameBuildInfo info = GameBuilds.IdentifyByHash("A7258461101DA0201707F5C272BAAA62A3D3D10B3D2213C0D0F21CC83B4588DA");
        GameBuildBadge badge = GameBuildPresentation.Describe(info);

        Assert.Equal("unsupported", badge.StatusKey);
        Assert.Equal("Unsupported build", badge.BadgeText);
        Assert.Contains("Steam public branch", badge.Guidance);
        Assert.False(badge.ShowUnknownHash);
    }

    [Fact]
    public void UnknownBuild_ExposesHashForCopying()
    {
        const string hash = "0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF0123456789ABCDEF";
        GameBuildInfo info = GameBuilds.IdentifyByHash(hash);
        GameBuildBadge badge = GameBuildPresentation.Describe(info);

        Assert.Equal("unknown", badge.StatusKey);
        Assert.Equal("Unknown build", badge.BadgeText);
        Assert.True(badge.ShowUnknownHash);
        Assert.Equal(hash, badge.UnknownHash);
    }

    [Fact]
    public void UnreadableBuild_ProducesNotCheckedBadgeWithoutHash()
    {
        var info = new GameBuildInfo
        {
            Build = GameBuild.Unreadable,
            Name = "Rocksmith is running",
            Status = GameBuildStatus.Unknown,
            Guidance = "Close Rocksmith 2014 so RSMods can check the game build."
        };
        GameBuildBadge badge = GameBuildPresentation.Describe(info);

        Assert.Equal("unknown", badge.StatusKey);
        Assert.Equal("Build not checked", badge.BadgeText);
        Assert.False(badge.ShowUnknownHash);
    }
}
