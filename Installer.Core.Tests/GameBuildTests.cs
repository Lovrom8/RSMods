using System;
using System.IO;
using RS2014_Mod_Installer.Core;
using Xunit;

namespace RS2014_Mod_Installer.Tests;

public sealed class GameBuildTests
{
    [Theory]
    [InlineData("0D42E2FF3C7AF6843ECB81259CC64F1DDEFA1397B7CE53FDCF0A05D0B61A0DC3", GameBuild.September2022)]
    [InlineData("BB056959C0C6371D4ECF78F84C5D27E2FAE93A9D0258830C2A36F33E6A2778EB", GameBuild.LearnAndPlayDecember2024)]
    [InlineData("A7258461101DA0201707F5C272BAAA62A3D3D10B3D2213C0D0F21CC83B4588DA", GameBuild.OlderRemastered)]
    [InlineData("0000000000000000000000000000000000000000000000000000000000000000", GameBuild.Unknown)]
    public void FromHash_NamesTheKnownBuilds(string sha256, GameBuild expected) =>
        Assert.Equal(expected, GameBuilds.FromHash(Convert.FromHexString(sha256)));

    [Fact]
    public void Identify_MissingExe_IsNotFound()
    {
        using var temp = new TemporaryDirectory();
        Assert.Equal(GameBuild.NotFound, GameBuilds.Identify(temp.Path));
    }

    [Fact]
    public void Identify_OtherExe_IsUnknown()
    {
        using var temp = new TemporaryDirectory();
        File.WriteAllText(Path.Combine(temp.Path, "Rocksmith2014.exe"), "not the real game");
        Assert.Equal(GameBuild.Unknown, GameBuilds.Identify(temp.Path));
    }

    [Fact]
    public void Identify_LockedByRunningGame_IsUnreadable()
    {
        using var temp = new TemporaryDirectory();
        string exe = Path.Combine(temp.Path, "Rocksmith2014.exe");
        File.WriteAllText(exe, "locked");

        using (new FileStream(exe, FileMode.Open, FileAccess.Read, FileShare.None))
        {
            Assert.Equal(GameBuild.Unreadable, GameBuilds.Identify(temp.Path));
        }
    }

    [Fact]
    public void KnownBuilds_LoadsEmbeddedDatabase()
    {
        Assert.Equal(3, GameBuilds.KnownBuilds.Count);
        Assert.Contains(GameBuilds.KnownBuilds, b => b.Build == GameBuild.September2022 && b.Status == GameBuildStatus.Supported);
        Assert.Contains(GameBuilds.KnownBuilds, b => b.Build == GameBuild.LearnAndPlayDecember2024 && b.Status == GameBuildStatus.Supported);
        Assert.Contains(GameBuilds.KnownBuilds, b => b.Build == GameBuild.OlderRemastered && b.Status == GameBuildStatus.Unsupported);
    }

    [Fact]
    public void IdentifyByHash_KnownHash_IsCaseInsensitiveAndReturnsMetadata()
    {
        GameBuildInfo info = GameBuilds.IdentifyByHash("0d42e2ff3c7af6843ecb81259cc64f1ddefa1397b7ce53fdcf0a05d0b61a0dc3");

        Assert.Equal(GameBuild.September2022, info.Build);
        Assert.Equal(GameBuildStatus.Supported, info.Status);
        Assert.Equal("221681", info.Depot);
        Assert.Equal("win", info.Platform);
        Assert.Equal("public", info.Branch);
        Assert.False(string.IsNullOrWhiteSpace(info.Name));
        Assert.False(string.IsNullOrWhiteSpace(info.Guidance));
    }

    [Fact]
    public void IdentifyByHash_UnknownHash_CarriesRawNormalizedHash()
    {
        const string hash = "deadbeef0123456789abcdef0123456789abcdef0123456789abcdef01234567";
        GameBuildInfo info = GameBuilds.IdentifyByHash(hash);

        Assert.Equal(GameBuild.Unknown, info.Build);
        Assert.Equal(GameBuildStatus.Unknown, info.Status);
        Assert.Equal(hash.ToUpperInvariant(), info.Sha256);
        Assert.False(string.IsNullOrWhiteSpace(info.Guidance));
    }

    [Fact]
    public void IdentifyInfo_UnknownExe_ReturnsUnknownWithComputedHash()
    {
        using var temp = new TemporaryDirectory();
        File.WriteAllText(Path.Combine(temp.Path, "Rocksmith2014.exe"), "not the real game");

        GameBuildInfo info = GameBuilds.IdentifyInfo(temp.Path);

        Assert.Equal(GameBuild.Unknown, info.Build);
        Assert.Equal(64, info.Sha256.Length);
    }
}
