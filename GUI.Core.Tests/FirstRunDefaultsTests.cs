#nullable enable
using RSMods.Core.Settings;
using RSMods.Data;
using RSMods.Util;

namespace RSMods.Core.Tests;

/// <summary>
/// The configurator's first run seeds RSMods.ini from two places: the static store classes and the manifest.
/// These tests hold it to the manifest's defaults, for a new install and for one upgraded from 1.x.
/// </summary>
[Collection(ConstantsCollection.Name)]
public sealed class FirstRunDefaultsTests : IDisposable
{
    private readonly TemporaryDirectory _rsFolder = new();
    private readonly ManifestService _manifest = new(File.ReadAllText(CommittedManifestPath()));

    public FirstRunDefaultsTests()
    {
        // A folder with the game and its cache.psarc is what GenUtil.GetRSDirectory accepts as a Rocksmith install.
        _rsFolder.AddGame();
        File.WriteAllText(_rsFolder.File("cache.psarc"), string.Empty);
        Constants.RSFolder = _rsFolder.Path;
    }

    public void Dispose() => _rsFolder.Dispose();

    [Fact]
    public void ANewInstallStartsEveryToggleAtItsManifestDefault()
    {
        RsModsSettings.LoadSettingsFromINI(_manifest);

        var seededWrong = _manifest.AllSettings
            .Where(IsSeededToggle)
            .Where(setting => !string.Equals(StoredValue(setting), setting.Default, StringComparison.OrdinalIgnoreCase))
            .Select(setting => $"  [{setting.Ini.Section}] {setting.Ini.Name} = {StoredValue(setting)}, declared {setting.Default}")
            .ToList();

        Assert.True(seededWrong.Count == 0,
            "First-run seeding stored other values than the manifest declares:" + Environment.NewLine +
            string.Join(Environment.NewLine, seededWrong));
    }

    [Theory]
    [InlineData("FixBrokenTones")]
    [InlineData("PreventMidSongPause")]
    public void AnInstallUpgradedFrom1xTurnsTheGameFixesOn(string key)
    {
        // 1.x seeded both as off in every install.
        File.WriteAllText(_rsFolder.File("RSMods.ini"),
            "[Toggle Switches]\nFixBrokenTones = off\nPreventMidSongPause = off\n");

        RsModsSettings.LoadSettingsFromINI(_manifest);

        SettingDescriptor? setting = _manifest.Find(key);
        Assert.NotNull(setting);
        Assert.Equal("on", StoredValue(setting));
    }

    [Theory]
    [InlineData(1, "X")]
    [InlineData(2, "C")]
    public void InSongMuteRequiresANewAudioBinding(int player, string legacyKey)
    {
        string path = _rsFolder.File("RSMods.ini");
        string oldName = $"MutePlayer{player}Key";
        File.WriteAllText(path, $"[Audio Keybindings]\n{oldName}={legacyKey}\n");
        var ini = new IniManager(path);
        ini.Load();

        var keys = ManifestKeybinds.Audio(_manifest, ini);
        var mute = keys.Single(k => k.DisplayName == $"Mute / Unmute Player {player} (in song)");
        Assert.Empty(mute.GetKey());
        Assert.False(ini.TryGetString("[Audio Keybindings]", $"MutePlayer{player}InSongKey", out _));
        mute.SetKey("VK_F5");
        Assert.Equal("VK_F5", ini.GetString("[Audio Keybindings]", $"MutePlayer{player}InSongKey"));
        Assert.Equal(legacyKey, ini.GetString("[Audio Keybindings]", oldName));
    }

    private static bool IsSeededToggle(SettingDescriptor setting) =>
        setting.Type == SettingType.Bool && string.IsNullOrEmpty(setting.Editor) && setting.MigratesFrom is null;

    private static string StoredValue(SettingDescriptor setting) =>
        RsModsSettings.Ini.TryGetString($"[{setting.Ini.Section}]", setting.Ini.Name, out string value) ? value : "<missing>";

    private static string CommittedManifestPath()
    {
        var directory = new DirectoryInfo(AppContext.BaseDirectory);
        while (directory is not null && !File.Exists(Path.Combine(directory.FullName, "RSMods.sln")))
            directory = directory.Parent;

        Assert.True(directory is not null, $"Could not find RSMods.sln above {AppContext.BaseDirectory}.");
        return Path.Combine(directory!.FullName, "mods.manifest.json");
    }
}
