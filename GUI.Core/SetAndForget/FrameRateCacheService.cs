#nullable enable
using System;
using System.Diagnostics;
using System.IO;
using System.Security.Cryptography;

namespace RSMods.SetAndForget;

public sealed record FrameRateCacheStatus(bool IsUncapped, bool CanApply, bool CanRestore, string Message);

internal sealed record FrameRateCacheDefinition(string StockHash, int StockSize, string UncappedHash,
    int UncappedSize, string DeltaHash, byte[] Delta);

public sealed class FrameRateCacheService
{
    public const string BackupFileName = "cache.psarc.rsmods-stock";
    private readonly FrameRateCacheDefinition definition;
    private readonly Func<bool> isGameRunning;
    private readonly Action<string, string> replace;

    public FrameRateCacheService() : this(LoadDefinition(), GameIsRunning) { }

    internal FrameRateCacheService(Func<bool> isGameRunning) : this(LoadDefinition(), isGameRunning) { }

    internal FrameRateCacheService(FrameRateCacheDefinition definition, Func<bool> isGameRunning,
        Action<string, string>? replace = null)
    {
        this.definition = definition;
        this.isGameRunning = isGameRunning;
        this.replace = replace ?? ((temporary, live) => File.Replace(temporary, live, null));
    }

    public FrameRateCacheStatus Inspect(string gameFolder)
    {
        lock (CachePsarcService.MutationLock)
        {
            string cache = Path.Combine(gameFolder, "cache.psarc");
            string backup = Path.Combine(gameFolder, BackupFileName);
            if (!File.Exists(cache))
                return new(false, false, false, "cache.psarc was not found in the selected game folder.");
            string hash = HashFile(cache);
            bool stock = hash == definition.StockHash;
            bool uncapped = hash == definition.UncappedHash;
            if (!stock && !uncapped)
                return InspectModifiedCache(cache);
            bool hasBackup = File.Exists(backup);
            bool backupValid = hasBackup && HashFile(backup) == definition.StockHash;
            if (hasBackup && !backupValid)
                return new(uncapped, false, false, "The RSMods stock backup does not match the verified stock cache. It will not be overwritten.");
            if (isGameRunning())
                return new(uncapped, false, false, "Close Rocksmith to apply or restore this setting.");
            return uncapped
                ? new(true, false, backupValid, backupValid
                    ? "VSync is off. The verified stock cache is backed up and can be restored."
                    : "VSync is off, but the verified stock backup is missing. Restore is unavailable.")
                : new(false, true, false, "VSync is on. The verified stock cache is ready to update.");
        }
    }

    // Another cache mod changed the cache, so its hash is unknown: read VSync from pkgconfig.ini itself. The prebuilt
    // switch only fits the verified stock cache, so here it reports the state without offering to change it.
    private static FrameRateCacheStatus InspectModifiedCache(string cache)
    {
        bool? vsync;
        try
        {
            vsync = PkgConfig.VSync(PkgConfig.Decrypt(PkgConfig.ExtractFromCache(cache)));
        }
        catch (Exception)
        {
            // Unreadable for any reason: report the state as unknown rather than guess.
            return new(false, false, false, "This cache's pkgconfig.ini could not be read, so the VSync state is unknown.");
        }

        return vsync switch
        {
            true => new(false, false, false, "VSync is on. This cache has other changes, so RSMods can't switch VSync in it yet."),
            false => new(true, false, false, "VSync is off. This cache has other changes, so RSMods can't switch VSync in it yet."),
            null => new(false, false, false, "This cache's pkgconfig.ini has no VSync setting, so the game uses its default."),
        };
    }

    public void Apply(string gameFolder) => Change(gameFolder, restore: false);
    public void Restore(string gameFolder) => Change(gameFolder, restore: true);

    private void Change(string gameFolder, bool restore)
    {
        lock (CachePsarcService.MutationLock)
        {
            RequireGameClosed();
            string cache = Path.Combine(gameFolder, "cache.psarc");
            string backup = Path.Combine(gameFolder, BackupFileName);
            string expected = restore ? definition.UncappedHash : definition.StockHash;
            // The lock also serializes separate configurator processes; it is removed by the OS on close.
            using var operation = new FileStream(Path.Combine(gameFolder, ".rsmods-vsync.lock"),
                FileMode.OpenOrCreate, FileAccess.ReadWrite, FileShare.None, 1, FileOptions.DeleteOnClose);
            byte[] original = ReadVerified(cache, expected, restore ? definition.UncappedSize : definition.StockSize);
            byte[] stock;
            if (restore)
                stock = ReadVerified(backup, definition.StockHash, definition.StockSize);
            else
            {
                stock = original;
                if (File.Exists(backup))
                    ReadVerified(backup, definition.StockHash, definition.StockSize);
            }
            byte[] result;
            if (restore)
                result = stock;
            else
            {
                if (Hash(definition.Delta) != definition.DeltaHash)
                    throw new InvalidDataException("The bundled cache preset failed its integrity check.");
                result = NativeCacheDelta.Apply(original, definition.Delta, definition.UncappedSize);
                if (Hash(result) != definition.UncappedHash)
                    throw new InvalidDataException("The reconstructed cache did not match the verified VSync-off preset.");
            }
            if (!restore && !File.Exists(backup))
                WriteBackup(backup, stock);
            string temporary = cache + ".rsmods-" + Guid.NewGuid().ToString("N") + ".tmp";
            try
            {
                WriteDurably(temporary, result);
                RequireGameClosed();
                // Other cache tools may have replaced the file while the preset was being prepared.
                ReadVerified(cache, expected, original.Length);
                replace(temporary, cache);
            }
            finally
            {
                if (File.Exists(temporary)) File.Delete(temporary);
            }
        }
    }

    private static void WriteBackup(string backup, byte[] stock)
    {
        string staged = backup + "." + Guid.NewGuid().ToString("N") + ".tmp";
        try
        {
            WriteDurably(staged, stock);
            File.Move(staged, backup); // Never replace a backup, even if another process created one meanwhile.
        }
        finally
        {
            if (File.Exists(staged)) File.Delete(staged);
        }
    }

    private void RequireGameClosed()
    {
        if (isGameRunning())
            throw new InvalidOperationException("Close Rocksmith before applying or restoring the cache preset.");
    }

    private static byte[] ReadVerified(string path, string expectedHash, int size)
    {
        using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read);
        if (stream.Length != size)
            throw new InvalidDataException("The cache or backup is not the supported version. No game file was replaced.");
        var bytes = new byte[size];
        stream.ReadExactly(bytes);
        if (Hash(bytes) != expectedHash)
            throw new InvalidDataException("The cache or backup is already modified or belongs to another build or region. No game file was replaced.");
        return bytes;
    }

    private static void WriteDurably(string path, byte[] bytes)
    {
        using var stream = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None);
        stream.Write(bytes);
        stream.Flush(flushToDisk: true);
    }

    private static bool GameIsRunning()
    {
        Process[] processes = Process.GetProcessesByName("Rocksmith2014");
        try { return processes.Length != 0; }
        finally { foreach (Process process in processes) process.Dispose(); }
    }

    private static string HashFile(string path)
    {
        using var stream = File.OpenRead(path);
        return Convert.ToHexString(SHA256.HashData(stream));
    }

    private static string Hash(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes));

    private static FrameRateCacheDefinition LoadDefinition()
    {
        using var resource = typeof(FrameRateCacheService).Assembly.GetManifestResourceStream(
            "RSMods.Core.Resources.VSyncOff.delta") ?? throw new InvalidDataException("The VSync-off cache preset is missing.");
        using var bytes = new MemoryStream();
        resource.CopyTo(bytes);
        return new("A8354D470228F9311A59CD2161B76ECA0423750F9BB13F11AD2C63A679E6BAE1", 16228326,
            "AC4A3B643549A444883F7B2E6F50DFBE909ECF9E788EEAE6800C89C53EF09D1D", 16228265,
            "4DC84C9090CF2F5BDD0D5A83639DC8A2EED8AAB5ED9CB48614B1D5F82C74CAFE", bytes.ToArray());
    }
}
