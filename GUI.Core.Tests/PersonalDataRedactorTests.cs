using RSMods.Core.Util;

namespace RSMods.Core.Tests;

public sealed class PersonalDataRedactorTests
{
    [Theory]
    [InlineData(@"C:\Users\alice\AppData\Rocksmith", @"C:\Users\<user>\AppData\Rocksmith")]
    [InlineData("/Users/alice/Library/Logs", "/Users/<user>/Library/Logs")]
    [InlineData("/home/alice/.local/share", "/home/<user>/.local/share")]
    public void User_names_in_paths_are_removed(string input, string expected)
    {
        PersonalDataRedactionResult result = PersonalDataRedactor.Redact(input, "workstation");

        Assert.Equal(expected, result.Text);
        Assert.Equal(1, result.Counts.UserPaths);
    }

    [Theory]
    [InlineData(@"C:\Program Files\Rocksmith", @"C:\Program Files\Rocksmith")]
    [InlineData("/var/home/alice/log.txt", "/var/home/alice/log.txt")]
    [InlineData("/Users/", "/Users/")]
    public void Ordinary_paths_are_not_changed(string input, string expected)
    {
        PersonalDataRedactionResult result = PersonalDataRedactor.Redact(input, "workstation");

        Assert.Equal(expected, result.Text);
        Assert.Equal(0, result.Counts.UserPaths);
    }

    [Fact]
    public void Machine_name_is_removed_as_a_whole_token()
    {
        PersonalDataRedactionResult positive = PersonalDataRedactor.Redact("Host=Rig-01;", "Rig-01");
        PersonalDataRedactionResult negative = PersonalDataRedactor.Redact("Host=Rig-01-backup;", "Rig-01");
        PersonalDataRedactionResult qualified = PersonalDataRedactor.Redact("Host=Rig-01.local;", "Rig-01");

        Assert.Equal("Host=<machine>;", positive.Text);
        Assert.Equal(1, positive.Counts.MachineNames);
        Assert.Equal("Host=Rig-01-backup;", negative.Text);
        Assert.Equal(0, negative.Counts.MachineNames);
        Assert.Equal("Host=<machine>.local;", qualified.Text);
        Assert.Equal(1, qualified.Counts.MachineNames);
    }

    [Fact]
    public void Steam_ids_are_removed_without_changing_other_numbers()
    {
        PersonalDataRedactionResult positive = PersonalDataRedactor.Redact("steam=76561198012345678", null);
        PersonalDataRedactionResult negative = PersonalDataRedactor.Redact("build=765611980123456789", null);

        Assert.Equal("steam=<steamid>", positive.Text);
        Assert.Equal(1, positive.Counts.SteamIds);
        Assert.Equal("build=765611980123456789", negative.Text);
        Assert.Equal(0, negative.Counts.SteamIds);
    }

    [Fact]
    public void Steam_account_ids_are_removed_only_after_userdata()
    {
        PersonalDataRedactionResult positive = PersonalDataRedactor.Redact(
            @"steamapps\userdata\123456789\221680", null);
        PersonalDataRedactionResult negative = PersonalDataRedactor.Redact(
            @"steamapps\common\123456789\Rocksmith", null);

        Assert.Equal(@"steamapps\userdata\<steamid>\221680", positive.Text);
        Assert.Equal(1, positive.Counts.SteamIds);
        Assert.Equal(@"steamapps\common\123456789\Rocksmith", negative.Text);
        Assert.Equal(0, negative.Counts.SteamIds);
    }

    [Fact]
    public void Profile_names_and_ids_are_removed_as_whole_tokens()
    {
        PersonalDataRedactionResult positive = PersonalDataRedactor.Redact(
            "Loaded Alice Smith with id abc123.",
            null,
            ["Alice Smith"],
            ["abc123"]);
        PersonalDataRedactionResult negative = PersonalDataRedactor.Redact(
            "Loaded Alice Smithers with id abc1234.",
            null,
            ["Alice Smith"],
            ["abc123"]);

        Assert.Equal("Loaded <profile> with id <profile>.", positive.Text);
        Assert.Equal(2, positive.Counts.ProfileNames);
        Assert.Equal("Loaded Alice Smithers with id abc1234.", negative.Text);
        Assert.Equal(0, negative.Counts.ProfileNames);
    }

    [Fact]
    public void Rsmods_profile_keys_are_removed_only_when_requested()
    {
        const string settings = "[Mod Settings]\r\nProfileToLoad=Alice\r\nAutoProfile=abc123\r\nOtherProfile=Keep\r\n";
        PersonalDataRedactionResult positive = PersonalDataRedactor.Redact(settings, null, isRsModsIni: true);
        PersonalDataRedactionResult negative = PersonalDataRedactor.Redact(settings, null);

        Assert.Equal("[Mod Settings]\r\nProfileToLoad=<profile>\r\nAutoProfile=<profile>\r\nOtherProfile=Keep\r\n", positive.Text);
        Assert.Equal(2, positive.Counts.ProfileSettings);
        Assert.Equal(settings, negative.Text);
        Assert.Equal(0, negative.Counts.ProfileSettings);
    }

    [Fact]
    public void Twitch_channels_and_credentials_are_removed_only_in_twitch_settings()
    {
        const string settings = "[Twitch]\r\nChannelName=mychannel\r\nOAuthToken=oauth-value\r\n[Audio]\r\nOutputChannel=2\r\n";
        PersonalDataRedactionResult positive = PersonalDataRedactor.Redact(settings, null, isRsModsIni: true);
        PersonalDataRedactionResult negative = PersonalDataRedactor.Redact(settings, null);

        Assert.Equal("[Twitch]\r\nChannelName=<redacted>\r\nOAuthToken=<redacted>\r\n[Audio]\r\nOutputChannel=2\r\n", positive.Text);
        Assert.Equal(2, positive.Counts.TwitchSettings);
        Assert.Equal(settings, negative.Text);
        Assert.Equal(0, negative.Counts.TwitchSettings);
    }

    [Fact]
    public void E_mail_addresses_are_removed_without_matching_incomplete_addresses()
    {
        PersonalDataRedactionResult positive = PersonalDataRedactor.Redact("Contact alex@example.com", null);
        PersonalDataRedactionResult negative = PersonalDataRedactor.Redact("Contact alex@localhost", null);

        Assert.Equal("Contact <email>", positive.Text);
        Assert.Equal(1, positive.Counts.EmailAddresses);
        Assert.Equal("Contact alex@localhost", negative.Text);
        Assert.Equal(0, negative.Counts.EmailAddresses);
    }
}
