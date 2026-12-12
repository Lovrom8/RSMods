#nullable enable
using RSMods.Util;

namespace RSMods.Core.Tests;

/// <summary>Finding the game's save among the Steam accounts, and telling "not saved yet" from "Steam not found".</summary>
public sealed class SaveFolderDetectionTests : IDisposable
{
    private readonly TemporaryDirectory _steam = new();

    public void Dispose() => _steam.Dispose();

    private string Accounts => _steam.File("userdata");

    private string AddAccount(string account, bool gameFolder, bool withProfiles)
    {
        string accountFolder = Path.Combine(Accounts, account);
        string remote = Path.Combine(accountFolder, "221680", "remote");
        Directory.CreateDirectory(gameFolder ? remote : accountFolder);
        if (withProfiles)
            File.WriteAllText(Path.Combine(remote, "LocalProfiles.json"), "{}");
        return remote;
    }

    [Fact]
    public void FindsTheAccountWhoseSaveHasProfiles()
    {
        AddAccount("111", gameFolder: true, withProfiles: false);
        string remote = AddAccount("222", gameFolder: true, withProfiles: true);

        Assert.Equal(remote, GenUtil.FindSaveFolder(Accounts));
        Assert.False(GenUtil.NoSaveYet(Accounts));
    }

    [Fact]
    public void SteamWithoutUserdataHasNoSaveYet()
    {
        Assert.Equal(string.Empty, GenUtil.FindSaveFolder(Accounts));
        Assert.True(GenUtil.NoSaveYet(Accounts));
    }

    [Fact]
    public void AnAccountThatNeverRanTheGameHasNoSaveYet()
    {
        AddAccount("111", gameFolder: false, withProfiles: false);

        Assert.True(GenUtil.NoSaveYet(Accounts));
    }

    [Fact]
    public void AGameFolderWithoutProfilesHasNoSaveYet()
    {
        AddAccount("111", gameFolder: true, withProfiles: false);

        Assert.Equal(string.Empty, GenUtil.FindSaveFolder(Accounts));
        Assert.True(GenUtil.NoSaveYet(Accounts));
    }

    [Fact]
    public void WithoutSteamTheSaveIsNotKnownToBeMissing()
    {
        string noSteam = Path.Combine(_steam.File("not installed"), "userdata");

        Assert.False(GenUtil.NoSaveYet(noSteam));
        Assert.False(GenUtil.NoSaveYet(string.Empty));
    }
}
