namespace RSMods.Core.Tests;

public sealed class ProfileCodecTests
{
    private const string RecordedJson = "{\"PlayerName\":\"J\u00f6rg \U0001F3B8\",\"CustomTones\":[]}";
    private const ulong RecordedProfileId = 0x0110000078563412;

    // Written by RSMods' own codec before profiles moved to DLC Builder's, at the game's zlib level (78 DA).
    private const string RecordedAtBestCompression =
        "RVZBUwEAAAASNFZ4AAAQASwAAADWB5cqdxpmvTjcjS5mHAv/CeuJES71Vj6F5dZcsVN/oX48uAJSGw14RjrLMYIU7CKwQvM4a/IU" +
        "3RWQn6YSToRFP9BStNr3OVWURIUP25xmJD/QUrTa9zlVlESFD9ucZiQ/0FK02vc5VZREhQ/bnGYkP9BStNr3OVWURIUP25xmJD/Q" +
        "UrTa9zlVlESFD9ucZiQ/0FK02vc5VZREhQ/bnGYkP9BStNr3OVWURIUP25xmJD/QUrTa9zlVlESFD9ucZiQ/0FK02vc5VZREhQ/b" +
        "nGYkP9BStNr3OVWURIUP25xmJD/QUrTa9zlVlESFD9ucZiQ/0FK02vc5VZREhQ/bnGYkP9BStNr3OVWURIUP25xmJD/QUrTa9zlV" +
        "lESFD9ucZiQ/0FK02vc5VZREhQ/bnGYkP9BStNr3OVWURIUP25xmJD/QUrTa9zlVlESFD9ucZiQ/0FK02vc5VZREhQ/bnGYkP9BS" +
        "tNr3OVWURIUP25xmJD/QUrTa9zlVlESFD9ucZiQ/0FK02vc5VZREhQ/bnGYkP9BStNr3OVWURIUP25xmJD/QUrTa9zlVlESFD9uc" +
        "ZiQ/0FK02vc5VZREhQ/bnGYkP9BStNr3OVWURIUP25xmJD/QUrTa9zlVlESFD9ucZiQ/0FK02vc5VZREhQ/bnGYkP9BStNr3OVWU" +
        "RIUP25xmJA==";

    // The same profile at zlib's default level (78 9C), as other tools save it.
    private const string RecordedAtDefaultCompression =
        "RVZBUwEAAAASNFZ4AAAQASwAAABnbJb3ZiioINOB4qAlwMwQCeuJES71Vj6F5dZcsVN/oX48uAJSGw14RjrLMYIU7CKwQvM4a/IU" +
        "3RWQn6YSToRFP9BStNr3OVWURIUP25xmJD/QUrTa9zlVlESFD9ucZiQ/0FK02vc5VZREhQ/bnGYkP9BStNr3OVWURIUP25xmJD/Q" +
        "UrTa9zlVlESFD9ucZiQ/0FK02vc5VZREhQ/bnGYkP9BStNr3OVWURIUP25xmJD/QUrTa9zlVlESFD9ucZiQ/0FK02vc5VZREhQ/b" +
        "nGYkP9BStNr3OVWURIUP25xmJD/QUrTa9zlVlESFD9ucZiQ/0FK02vc5VZREhQ/bnGYkP9BStNr3OVWURIUP25xmJD/QUrTa9zlV" +
        "lESFD9ucZiQ/0FK02vc5VZREhQ/bnGYkP9BStNr3OVWURIUP25xmJD/QUrTa9zlVlESFD9ucZiQ/0FK02vc5VZREhQ/bnGYkP9BS" +
        "tNr3OVWURIUP25xmJD/QUrTa9zlVlESFD9ucZiQ/0FK02vc5VZREhQ/bnGYkP9BStNr3OVWURIUP25xmJD/QUrTa9zlVlESFD9uc" +
        "ZiQ/0FK02vc5VZREhQ/bnGYkP9BStNr3OVWURIUP25xmJD/QUrTa9zlVlESFD9ucZiQ/0FK02vc5VZREhQ/bnGYkP9BStNr3OVWU" +
        "RIUP25xmJA==";

    [Theory]
    [InlineData(RecordedAtBestCompression)]
    [InlineData(RecordedAtDefaultCompression)]
    public void Decode_ReadsProfilesTheEarlierCodecWrote(string recorded)
    {
        using var temporary = new TemporaryDirectory();
        string profilePath = temporary.File("profile_PRFLDB");
        File.WriteAllBytes(profilePath, Convert.FromBase64String(recorded));

        DecodedProfile decoded = ProfileCodec.Decode(profilePath);

        Assert.Equal(RecordedJson, decoded.Json);
        Assert.Equal(RecordedProfileId, decoded.ProfileId);
    }

    [Fact]
    public void Encode_KeepsTheEnvelopeTheEarlierCodecWrote()
    {
        using var temporary = new TemporaryDirectory();
        string profilePath = temporary.File("profile_PRFLDB");

        ProfileCodec.Encode(RecordedJson, profilePath, RecordedProfileId);

        // EVAS, version 1 and the profile id, as the game reads them.
        byte[] recordedHeader = Convert.FromBase64String(RecordedAtBestCompression)[..16];
        Assert.Equal(recordedHeader, File.ReadAllBytes(profilePath)[..16]);
    }

    [Fact]
    public void EncodeAndDecode_RoundTripsLargeUnicodeProfile()
    {
        using var temporary = new TemporaryDirectory();
        string profilePath = temporary.File("profile_PRFLDB");
        string json = "{\"PlayerName\":\"J\u00f6rg \U0001F3B8\",\"Data\":\"" + new string('x', 200_000) + "\"}";

        ProfileCodec.Encode(json, profilePath, RecordedProfileId);
        DecodedProfile decoded = ProfileCodec.Decode(profilePath);

        Assert.Equal(json, decoded.Json);
        Assert.Equal(RecordedProfileId, decoded.ProfileId);
    }

    [Theory]
    [InlineData("not a profile")]
    [InlineData("EVAS\u0001\u0000\u0000\u0000 too short")]
    public void Decode_RejectsADamagedProfileWithAnExceptionCallersCatch(string content)
    {
        using var temporary = new TemporaryDirectory();
        string profilePath = temporary.File("profile_PRFLDB");
        File.WriteAllText(profilePath, content);

        Exception error = Record.Exception(() => ProfileCodec.Decode(profilePath));

        Assert.True(error is InvalidDataException or IOException, $"Unexpected {error?.GetType().Name}: {error?.Message}");
    }

    [Fact]
    public void Encode_ReplacesTheProfileAndLeavesNoTemporaryFile()
    {
        using var temporary = new TemporaryDirectory();
        string profilePath = temporary.File("profile_PRFLDB");

        ProfileCodec.Encode("{\"Old\":1}", profilePath, RecordedProfileId);
        ProfileCodec.Encode("{\"New\":2}", profilePath, RecordedProfileId);

        Assert.Equal("{\"New\":2}", ProfileCodec.Decode(profilePath).Json);
        Assert.Equal(["profile_PRFLDB"], Directory.GetFiles(temporary.Path).Select(Path.GetFileName));
    }

    // The game holds its profile open while it runs; a save that can't replace it mustn't have truncated it first.
    [WindowsFact]
    public void Encode_ThatCantReplaceTheProfileLeavesItWhole()
    {
        using var temporary = new TemporaryDirectory();
        string profilePath = temporary.File("profile_PRFLDB");
        ProfileCodec.Encode("{\"Old\":1}", profilePath, RecordedProfileId);

        using (new FileStream(profilePath, FileMode.Open, FileAccess.Read, FileShare.Read))
            Assert.ThrowsAny<IOException>(() => ProfileCodec.Encode("{\"New\":2}", profilePath, RecordedProfileId));

        Assert.Equal("{\"Old\":1}", ProfileCodec.Decode(profilePath).Json);
        Assert.Equal(["profile_PRFLDB"], Directory.GetFiles(temporary.Path).Select(Path.GetFileName));
    }
}
