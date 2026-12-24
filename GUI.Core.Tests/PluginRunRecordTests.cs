#nullable enable
using System.Text;
using RSMods.Core.Settings;

namespace RSMods.Core.Tests;

/// <summary>What the configurator makes of the record the DLL keeps of a running plugin (DLL/Framework/PluginRun.hpp).</summary>
public sealed class PluginRunRecordTests
{
    private const string Id = "DropPedal";

    private static readonly string s_build = new('a', 64);

    // As the DLL lays it out: format, SHA-256, closed, MainThread's stage, the render thread's.
    private static byte[] Record(string sha256, byte closed, byte mainThread, byte renderThread, string format = "RSMRUN01") =>
        [.. Encoding.ASCII.GetBytes(format), .. Encoding.ASCII.GetBytes(sha256), closed, mainThread, renderThread];

    private static PluginStage StageOf(byte[] record)
    {
        using var plugins = new TemporaryDirectory();
        File.WriteAllBytes(plugins.File($"{Id}.run"), record);
        return PluginRunRecord.StageOfCrash(plugins.Path, Id, s_build);
    }

    [Theory]
    [InlineData(1, 0, PluginStage.Loading)]
    [InlineData(2, 0, PluginStage.Starting)]
    [InlineData(3, 0, PluginStage.Running)]
    [InlineData(0, 4, PluginStage.Drawing)]
    [InlineData(3, 4, PluginStage.Running)]
    public void AStageLeftBehindIsACrash(byte mainThread, byte renderThread, PluginStage expected)
    {
        Assert.Equal(expected, StageOf(Record(s_build, 0, mainThread, renderThread)));
    }

    [Fact]
    public void EverythingElseIsNot()
    {
        Assert.Equal(PluginStage.None, StageOf(Record(s_build, 0, 0, 0)));
        Assert.Equal(PluginStage.None, StageOf(Record(s_build, 1, 3, 4)));
        Assert.Equal(PluginStage.None, StageOf(Record(new string('b', 64), 0, 3, 0)));
        Assert.Equal(PluginStage.None, StageOf(Record(s_build, 0, 3, 0, format: "RSMRUN02")));
        Assert.Equal(PluginStage.None, StageOf([1, 2, 3]));
    }

    [Fact]
    public void WithoutARecordNothingCrashed()
    {
        using var plugins = new TemporaryDirectory();

        Assert.Equal(PluginStage.None, PluginRunRecord.StageOfCrash(plugins.Path, Id, s_build));
    }

    // The DLL keeps the file open, and lets others only read it, for as long as the game runs the plugin.
    [WindowsFact]
    public void ARecordTheGameHasOpenIsNoCrash()
    {
        using var plugins = new TemporaryDirectory();
        string path = plugins.File($"{Id}.run");
        File.WriteAllBytes(path, Record(s_build, 0, 3, 0));

        using (new FileStream(path, FileMode.Open, FileAccess.ReadWrite, FileShare.Read))
            Assert.Equal(PluginStage.None, PluginRunRecord.StageOfCrash(plugins.Path, Id, s_build));

        Assert.Equal(PluginStage.Running, PluginRunRecord.StageOfCrash(plugins.Path, Id, s_build));
    }

    [Fact]
    public void ACrashIsListedUntilItIsForgotten()
    {
        using var game = new TemporaryDirectory();
        string pluginsFolder = PluginCatalog.PluginsFolder(game.Path);
        Directory.CreateDirectory(Path.Combine(pluginsFolder, Id));
        File.WriteAllText(PluginCatalog.DllPath(pluginsFolder, Id), "not really a DLL");
        string sha256 = Assert.Single(PluginCatalog.List(game.Path)).Sha256;
        File.WriteAllBytes(PluginRunRecord.FilePath(pluginsFolder, Id), Record(sha256, 0, 1, 0));

        var crashed = Assert.Single(PluginCatalog.List(game.Path));
        Assert.Equal(PluginStage.Loading, crashed.StoppedWhile);
        Assert.EndsWith(", left out because Rocksmith stopped while it was loading", PluginCatalog.Describe(crashed));

        PluginRunRecord.Forget(game.Path, Id);

        var forgotten = Assert.Single(PluginCatalog.List(game.Path));
        Assert.Equal(PluginStage.None, forgotten.StoppedWhile);
        Assert.DoesNotContain("left out", PluginCatalog.Describe(forgotten));
    }

    [Fact]
    public void RemovingAPluginRemovesItsRecord()
    {
        using var game = new TemporaryDirectory();
        string pluginsFolder = PluginCatalog.PluginsFolder(game.Path);
        Directory.CreateDirectory(Path.Combine(pluginsFolder, Id));
        File.WriteAllText(PluginCatalog.DllPath(pluginsFolder, Id), "not really a DLL");
        string record = PluginRunRecord.FilePath(pluginsFolder, Id);
        File.WriteAllBytes(record, Record(s_build, 0, 1, 0));

        PluginCatalog.Remove(game.Path, Id);

        Assert.False(File.Exists(record));
    }
}
