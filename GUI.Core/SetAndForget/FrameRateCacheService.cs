#nullable enable
using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using RocksmithToolkitCore.PkgConfig;

namespace RSMods.SetAndForget;

public sealed record FrameRateCacheStatus(bool IsUncapped, bool CanApply, bool CanRestore, string Message);

/// <summary>
/// VSync in the game's pkgconfig.ini, inside cache.psarc, read and written through the toolkit library. Works on any
/// cache, stock or already changed by other mods, and on Windows and Mac caches. Only VSync is ever written.
/// </summary>
public sealed class FrameRateCacheService
{
    public const string BackupFileName = "cache.psarc.rsmods-stock";
    private readonly Func<bool> isGameRunning;

    public FrameRateCacheService() : this(GameIsRunning) { }

    internal FrameRateCacheService(Func<bool> isGameRunning) => this.isGameRunning = isGameRunning;

    public FrameRateCacheStatus Inspect(string gameFolder)
    {
        lock (CachePsarcService.MutationLock)
        {
            string cache = Path.Combine(gameFolder, "cache.psarc");
            if (!File.Exists(cache))
                return new(false, false, false, "cache.psarc was not found in the selected game folder.");

            bool? vsync;
            try
            {
                vsync = CachePkgConfig.ReadVSync(cache);
            }
            catch (Exception)
            {
                // Unreadable for any reason: report the state as unknown rather than guess.
                return new(false, false, false, "This cache's pkgconfig.ini could not be read, so the VSync state is unknown.");
            }

            if (vsync is null)
                return new(false, false, false, "This cache's pkgconfig.ini has no VSync setting, so the game uses its default.");

            bool off = vsync == false;
            if (isGameRunning())
                return new(off, false, false, "Close Rocksmith to change this setting.");

            string state = off ? "VSync is off." : "VSync is on.";
            string dxvk = DxvkForcesPresentInterval(gameFolder)
                ? " dxvk.conf sets d3d9.presentInterval, which overrides this setting while DXVK is used."
                : string.Empty;
            return new(off, !off, off, state + dxvk);
        }
    }

    /// <summary>Turns VSync off. The cache as it was before RSMods first changed it is kept as the backup.</summary>
    public void Apply(string gameFolder) => Write(gameFolder, enabled: false);

    /// <summary>Turns VSync back on, leaving every other setting in the cache as it is.</summary>
    public void Restore(string gameFolder) => Write(gameFolder, enabled: true);

    private void Write(string gameFolder, bool enabled)
    {
        lock (CachePsarcService.MutationLock)
        {
            if (isGameRunning())
                throw new InvalidOperationException("Close Rocksmith before changing VSync.");

            string cache = Path.Combine(gameFolder, "cache.psarc");
            string backup = Path.Combine(gameFolder, BackupFileName);
            // The lock also serializes separate configurator processes; it is removed by the OS on close.
            using var operation = new FileStream(Path.Combine(gameFolder, ".rsmods-vsync.lock"),
                FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None, 1, FileOptions.DeleteOnClose);
            CachePkgConfig.WriteVSync(cache, enabled, File.Exists(backup) ? null : backup);
        }
    }

    // DXVK's d3d9.presentInterval wins over the game's own VSync, so the switch would seem to do nothing.
    private static bool DxvkForcesPresentInterval(string gameFolder)
    {
        string conf = Path.Combine(gameFolder, "dxvk.conf");
        if (!File.Exists(conf))
            return false;

        try
        {
            return File.ReadLines(conf)
                .Select(line => line.Trim())
                .Any(line => !line.StartsWith('#') && line.StartsWith("d3d9.presentInterval", StringComparison.OrdinalIgnoreCase));
        }
        catch (IOException)
        {
            return false;
        }
    }

    private static bool GameIsRunning()
    {
        Process[] processes = Process.GetProcessesByName("Rocksmith2014");
        try { return processes.Length != 0; }
        finally { foreach (Process process in processes) process.Dispose(); }
    }
}
