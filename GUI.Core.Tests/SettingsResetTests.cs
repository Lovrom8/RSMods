#nullable enable
using RSMods.Core.Settings;
using RSMods.Data;

namespace RSMods.Core.Tests;

[Collection(ConstantsCollection.Name)]
public sealed class SettingsResetTests : IDisposable
{
    private const string Manifest = """
        [
          { "key": "RewindBy", "ini": { "section": "Mod Settings", "name": "RewindBy" }, "type": "Int",
            "default": "5000", "label": "Rewind By", "category": "Mod Settings" }
        ]
        """;

    private readonly TemporaryDirectory _rsFolder = new();
    private readonly ManifestService _manifest = new(Manifest);

    public SettingsResetTests()
    {
        // A folder with the game and its cache.psarc is what GenUtil.GetRSDirectory accepts as a Rocksmith install.
        _rsFolder.AddGame();
        File.WriteAllText(_rsFolder.File("cache.psarc"), string.Empty);
        File.WriteAllText(_rsFolder.File("RSMods.ini"),
            "; my notes\n[Mod Settings]\nRewindBy=1000\nUnknownKey=1\n[Highway Colors]\nCustomHighwayNumbered=FF0000\n" +
            "[SongListTitles]\nSongListTitle_1=Metal\n");
        Constants.RSFolder = _rsFolder.Path;

        RsModsSettings.LoadSettingsFromINI(_manifest);
    }

    public void Dispose() => _rsFolder.Dispose();

    [Fact]
    public void ResetWritesOnlyTheDefaults()
    {
        RsModsSettings.ResetToDefaults(_manifest);

        string written = File.ReadAllText(_rsFolder.File("RSMods.ini"));
        Assert.Contains("RewindBy=5000", written);
        Assert.Contains("SongListTitle_1=Define Song List 1 Here", written);
        Assert.DoesNotContain("my notes", written);
        Assert.DoesNotContain("UnknownKey", written);
        Assert.DoesNotContain("FF0000", written);
    }

    [Fact]
    public void ResetReplacesTheFileWholeWithoutLeavingATemporaryFile()
    {
        RsModsSettings.ResetToDefaults(_manifest);

        Assert.True(File.Exists(_rsFolder.File("RSMods.ini")));
        Assert.False(File.Exists(_rsFolder.File("RSMods.ini.tmp")));
    }

    [WindowsFact]
    public void AResetThatCantSaveLeavesTheOldFileAndSettings()
    {
        string path = _rsFolder.File("RSMods.ini");
        string before = File.ReadAllText(path);

        // Open without delete sharing, as a reader that blocks replacing the file would.
        using (new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read))
            Assert.ThrowsAny<IOException>(() => RsModsSettings.ResetToDefaults(_manifest));

        Assert.Equal(before, File.ReadAllText(path));
        Assert.False(File.Exists(_rsFolder.File("RSMods.ini.tmp")));
        Assert.Equal("Metal", RsModsSettings.GetSongListTitle(1));
        Assert.Equal("1000", RsModsSettings.Ini.GetString("[Mod Settings]", "RewindBy", "<missing>"));
    }

    [Fact]
    public void ResetSettingsReadAsDefaultsAfterwards()
    {
        RsModsSettings.ResetToDefaults(_manifest);

        Assert.Equal("Define Song List 1 Here", RsModsSettings.GetSongListTitle(1));
        Assert.Equal(string.Empty, RsModsSettings.HighwayColors.CustomHighwayNumbered);
        Assert.Equal("5000", RsModsSettings.Ini.GetString("[Mod Settings]", "RewindBy", "<missing>"));
    }
}
