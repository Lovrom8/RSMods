#nullable enable
using System.IO;
using RSMods.Rocksmith;
using Xunit;

namespace RSMods.Core.Tests;

public sealed class RocksmithSettingsTests
{
    // The game accepts MSAA 2 and 8 (and keys the screen doesn't know); saving the screen unchanged mustn't reset them.
    [Fact]
    public void GameValuesTheScreenCantShowAreKept()
    {
        using var dir = new TemporaryDirectory();
        string path = dir.File(RocksmithSettings.DefaultFileName);
        string[] game = ["[Renderer.Win32]", "MsaaSamples=8", "Fullscreen=2", "[Audio]", "ExclusiveMode=1"];
        File.WriteAllLines(path, game);

        var settings = new RocksmithSettings(path);
        IniValidationWarning? warning = null;
        settings.ValidationWarning += w => warning = w;

        MsaaMode shown = settings.RendererWin32.MsaaSamples;
        Assert.Equal(MsaaMode.X4, shown);
        Assert.True(warning!.ValueKept);

        using (settings.SuspendSave())
        {
            settings.RendererWin32.MsaaSamples = shown;
            settings.Audio.LatencyBuffer = settings.Audio.LatencyBuffer; // Missing: the game's default stays implicit.
            settings.RendererWin32.Fullscreen = FullscreenMode.Windowed;
        }

        Assert.Equal<string[]>(["[Renderer.Win32]", "MsaaSamples=8", "Fullscreen=0", "[Audio]", "ExclusiveMode=1"], File.ReadAllLines(path));
    }

    // The DLL reads MonoToStereoChannel as the game loaded it: 1 takes the right channel, 0 the left.
    [Fact]
    public void MonoToStereoChannelIsWrittenAsZeroOrOne()
    {
        using var dir = new TemporaryDirectory();
        string path = dir.File(RocksmithSettings.DefaultFileName);
        File.WriteAllLines(path, ["[Audio]", "RealToneCableOnly=0"]);

        var settings = new RocksmithSettings(path);
        Assert.False(settings.Audio.MonoToStereoChannel);

        settings.Audio.MonoToStereoChannel = true;
        Assert.Contains("MonoToStereoChannel=1", File.ReadAllLines(path));
        Assert.True(new RocksmithSettings(path).Audio.MonoToStereoChannel);

        settings.Audio.MonoToStereoChannel = false;
        Assert.Contains("MonoToStereoChannel=0", File.ReadAllLines(path));
    }

    [Fact]
    public void AMissingFileIsCreatedWhole()
    {
        using var dir = new TemporaryDirectory();
        string path = dir.File(RocksmithSettings.DefaultFileName);

        var settings = new RocksmithSettings(path);
        settings.Audio.LatencyBuffer = settings.Audio.LatencyBuffer;
        _ = settings.RendererWin32.MsaaSamples;
        settings.Save();

        string[] lines = File.ReadAllLines(path);
        Assert.Contains("LatencyBuffer=4", lines);
        Assert.Contains("MsaaSamples=4", lines);
    }

    [Fact]
    public void PlaybackDeviceValueIsStoredInTheForceDefaultPlaybackDeviceKey()
    {
        using var dir = new TemporaryDirectory();
        string path = dir.File(RocksmithSettings.DefaultFileName);
        const string endpointId = "{0.0.0.00000000}.{11111111-2222-3333-4444-555555555555}";

        var settings = new RocksmithSettings(path);
        settings.Audio.ForceDefaultPlaybackDevice = endpointId;

        Assert.Equal(endpointId, settings.Audio.ForceDefaultPlaybackDevice);
        Assert.Contains($"ForceDefaultPlaybackDevice={endpointId}", File.ReadAllLines(path));
    }
}
