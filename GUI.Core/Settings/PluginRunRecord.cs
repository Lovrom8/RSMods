#nullable enable
using System;
using System.IO;
using System.Text;

namespace RSMods.Core.Settings;

/// <summary>What a plugin was doing. Framework::PluginStage in DLL/Framework/PluginRun.hpp, number for number.</summary>
public enum PluginStage : byte
{
    None = 0,
    Loading = 1,
    Starting = 2,
    Running = 3,
    Drawing = 4,
}

/// <summary>
/// RSMods\Plugins\&lt;Id&gt;.run, where the DLL keeps what a plugin is doing while the game runs. When the game stops in
/// the middle of it, the DLL leaves that build out from then on, until the record is gone or another build is installed.
/// </summary>
public static class PluginRunRecord
{
    // Framework::PluginRun: the format, the build's SHA-256 in hex, whether the game was closing, and what the plugin was
    // doing on the DLL's main thread and on the render thread.
    private const string Format = "RSMRUN01";
    private const int HashOffset = 8;
    private const int ClosedOffset = 72;
    private const int MainThreadOffset = 73;
    private const int RenderThreadOffset = 74;
    private const int Size = 75;

    /// <summary>"loading", for "Rocksmith stopped while it was loading".</summary>
    public static string Describe(PluginStage stage) => stage switch
    {
        PluginStage.Loading => "loading",
        PluginStage.Starting => "starting up",
        PluginStage.Drawing => "drawing its windows",
        _ => "running",
    };

    /// <summary>Lets the game load the plugin again. Throws while the game has it loaded.</summary>
    public static void Forget(string gameFolder, string id) => File.Delete(FilePath(PluginCatalog.PluginsFolder(gameFolder), id));

    internal static string FilePath(string pluginsFolder, string id) => Path.Combine(pluginsFolder, $"{id}.run");

    /// <summary>What the build was doing when the game stopped under it, or None.</summary>
    internal static PluginStage StageOfCrash(string pluginsFolder, string id, string sha256)
    {
        byte[]? record = Read(FilePath(pluginsFolder, id));
        if (record is null || Encoding.ASCII.GetString(record, 0, HashOffset) != Format)
            return PluginStage.None;

        bool sameBuild = Encoding.ASCII.GetString(record, HashOffset, ClosedOffset - HashOffset) == sha256;
        if (!sameBuild || record[ClosedOffset] != 0)
            return PluginStage.None;

        byte stage = record[MainThreadOffset] != 0 ? record[MainThreadOffset] : record[RenderThreadOffset];
        return (PluginStage)stage;
    }

    // Null without a whole record. Asks to write as well, which the game refuses while it runs the plugin: what the
    // record says then is what the plugin is doing now, not a crash.
    private static byte[]? Read(string path)
    {
        try
        {
            using var stream = new FileStream(path, FileMode.Open, FileAccess.ReadWrite, FileShare.ReadWrite | FileShare.Delete);
            byte[] record = new byte[Size];
            return stream.ReadAtLeast(record, Size, throwOnEndOfStream: false) == Size ? record : null;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return null;
        }
    }
}
