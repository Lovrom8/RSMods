using RSMods.SetAndForget;

namespace RSMods.Core.Tests;

public sealed class ProfileToneServiceTests
{
    [Fact]
    public void LoadProfileTones_ReadsEveryProfileAndSkipsOnesThatCantBeRead()
    {
        using var folder = new TemporaryDirectory();
        ProfileCodec.Encode(
            """{"CustomTones":[{"Name":"Clean","Key":"Clean"},{"Name":"Thrashy","Key":"Thrashy"}],"Tones":[null]}""",
            folder.File("A_PRFLDB"), 1);
        ProfileCodec.Encode(
            """{"CustomTones":[{"Name":"Clean","Key":"Clean"},{"Name":"Solo","Key":"Solo"}]}""",
            folder.File("B_PRFLDB"), 1);
        File.WriteAllText(folder.File("C_PRFLDB"), "not a profile");

        ProfileToneScan scan = new ProfileToneService(new CachePsarcService()).LoadProfileTones(folder.Path);

        Assert.Equal(["Clean", "Thrashy", "Solo"], scan.ToneNames);
        Assert.Equal(["C_PRFLDB"], scan.UnreadableProfiles);
    }
}
