using System.Security.Cryptography;
using RSMods.SetAndForget;

namespace RSMods.Core.Tests;

public sealed class FrameRateCacheServiceTests : IDisposable
{
    private readonly TemporaryDirectory directory = new();
    private static readonly byte[] Stock = Convert.FromBase64String("UlNNb2RzIHN5bnRoZXRpYyBzdG9jayBjYWNoZSBmaXh0dXJlLgpSU01vZHMgc3ludGhldGljIHN0b2NrIGNhY2hlIGZpeHR1cmUuClJTTW9kcyBzeW50aGV0aWMgc3RvY2sgY2FjaGUgZml4dHVyZS4K");
    private static readonly byte[] Uncapped = Convert.FromBase64String("UlNNb2RzIHN5bnRoZXRpYyBWU3luYy1vZmYgY2FjaGUgZml4dHVyZS4KUlNNb2RzIHN5bnRoZXRpYyBWU3luYy1vZmYgY2FjaGUgZml4dHVyZS4KUlNNb2RzIHN5bnRoZXRpYyBWU3luYy1vZmYgY2FjaGUgZml4dHVyZS4K");
    private static readonly byte[] Delta = Convert.FromBase64String("UEEzMAAAAAAAAAAAGCPoFwIBH7MDpDrVB9ct1Lg+fQ9KBw==");
    private static FrameRateCacheDefinition Definition => new(Hash(Stock), Stock.Length,
        Hash(Uncapped), Uncapped.Length, Hash(Delta), Delta);
    private string Cache => directory.File("cache.psarc");
    private string Backup => directory.File(FrameRateCacheService.BackupFileName);
    private static string Hash(byte[] bytes) => Convert.ToHexString(SHA256.HashData(bytes));
    private FrameRateCacheService Service(Func<bool>? running = null, Action<string, string>? replace = null,
        FrameRateCacheDefinition? definition = null) => new(definition ?? Definition, running ?? (() => false), replace);

    public FrameRateCacheServiceTests() => File.WriteAllBytes(Cache, Stock);
    public void Dispose() => directory.Dispose();

    [WindowsFact]
    public void RealDeltaApiRoundTripsAndKeepsTheStockBackup()
    {
        var service = Service();
        Assert.True(service.Inspect(directory.Path).CanApply);
        service.Apply(directory.Path);
        Assert.Equal(Uncapped, File.ReadAllBytes(Cache));
        Assert.Equal(Stock, File.ReadAllBytes(Backup));
        Assert.True(service.Inspect(directory.Path).IsUncapped);
        Assert.True(service.Inspect(directory.Path).CanRestore);
        service.Restore(directory.Path);
        Assert.Equal(Stock, File.ReadAllBytes(Cache));
        Assert.Equal(Stock, File.ReadAllBytes(Backup));
        Assert.True(service.Inspect(directory.Path).CanApply);
        AssertNoTemporaryFiles();
    }

    [WindowsFact]
    public void AValidExistingBackupIsReusedWithoutBeingWritten()
    {
        File.WriteAllBytes(Backup, Stock);
        File.SetLastWriteTimeUtc(Backup, new DateTime(2020, 1, 1));
        DateTime before = File.GetLastWriteTimeUtc(Backup);
        Service().Apply(directory.Path);
        Assert.Equal(before, File.GetLastWriteTimeUtc(Backup));
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void UnknownCachesAreNeverOverwritten(bool wrongSize)
    {
        byte[] other = wrongSize ? [1, 2, 3] : (byte[])Stock.Clone();
        other[0] ^= 1;
        File.WriteAllBytes(Cache, other);
        var service = Service();
        Assert.False(service.Inspect(directory.Path).CanApply);
        Assert.Throws<InvalidDataException>(() => service.Apply(directory.Path));
        Assert.Equal(other, File.ReadAllBytes(Cache));
        Assert.False(File.Exists(Backup));
        AssertNoTemporaryFiles();
    }

    [WindowsFact]
    public void AConflictingBackupIsPreservedAndBlocksApply()
    {
        File.WriteAllText(Backup, "another backup");
        Assert.False(Service().Inspect(directory.Path).CanApply);
        Assert.Throws<InvalidDataException>(() => Service().Apply(directory.Path));
        Assert.Equal("another backup", File.ReadAllText(Backup));
        Assert.Equal(Stock, File.ReadAllBytes(Cache));
    }

    [WindowsFact]
    public void ARunningGameBlocksApplyBeforeAnyFileIsCreated()
    {
        Assert.False(Service(() => true).Inspect(directory.Path).CanApply);
        Assert.Throws<InvalidOperationException>(() => Service(() => true).Apply(directory.Path));
        Assert.Equal(new[] { Cache }, Directory.GetFiles(directory.Path));
    }

    [WindowsFact]
    public void StartingTheGameDuringPreparationLeavesTheOriginalIntact()
    {
        int checks = 0;
        Assert.Throws<InvalidOperationException>(() => Service(() => ++checks > 1).Apply(directory.Path));
        Assert.Equal(Stock, File.ReadAllBytes(Cache));
        Assert.Equal(Stock, File.ReadAllBytes(Backup));
        AssertNoTemporaryFiles();
    }

    [WindowsFact]
    public void FailedAtomicReplaceLeavesTheOriginalAndBackupIntact()
    {
        Assert.Throws<IOException>(() => Service(replace: (_, _) => throw new IOException("replace failed"))
            .Apply(directory.Path));
        Assert.Equal(Stock, File.ReadAllBytes(Cache));
        Assert.Equal(Stock, File.ReadAllBytes(Backup));
        AssertNoTemporaryFiles();
    }

    [WindowsFact]
    public void ExternalChangesBeforeCommitAreDetectedRatherThanOverwritten()
    {
        int checks = 0;
        byte[] external = (byte[])Stock.Clone(); external[0] ^= 1;
        bool Check()
        {
            if (++checks == 2) File.WriteAllBytes(Cache, external);
            return false;
        }
        Assert.Throws<InvalidDataException>(() => Service(Check).Apply(directory.Path));
        Assert.Equal(external, File.ReadAllBytes(Cache));
        AssertNoTemporaryFiles();
    }

    [WindowsFact]
    public void CorruptPresetAndWrongOutputHashAbortBeforeBackup()
    {
        Assert.Throws<InvalidDataException>(() => Service(definition: Definition with { DeltaHash = "wrong" }).Apply(directory.Path));
        Assert.Throws<InvalidDataException>(() => Service(definition: Definition with { UncappedHash = "wrong" }).Apply(directory.Path));
        Assert.Equal(Stock, File.ReadAllBytes(Cache));
        Assert.False(File.Exists(Backup));
        AssertNoTemporaryFiles();
    }

    [WindowsFact]
    public void TheInterprocessLockRefusesASecondWriter()
    {
        using var held = new FileStream(directory.File(".rsmods-vsync.lock"), FileMode.Create,
            FileAccess.ReadWrite, FileShare.None, 1, FileOptions.DeleteOnClose);
        Assert.Throws<IOException>(() => Service().Apply(directory.Path));
        Assert.Equal(Stock, File.ReadAllBytes(Cache));
        Assert.False(File.Exists(Backup));
    }

    [WindowsFact]
    public async Task SeparateServiceInstancesCannotRaceTheBackup()
    {
        bool Apply()
        {
            try { Service().Apply(directory.Path); return true; }
            catch (InvalidDataException) { return false; }
        }
        bool[] results = await Task.WhenAll(Task.Run(Apply), Task.Run(Apply));
        Assert.Single(results.Where(x => x));
        Assert.Equal(Uncapped, File.ReadAllBytes(Cache));
        Assert.Equal(Stock, File.ReadAllBytes(Backup));
        AssertNoTemporaryFiles();
    }

    [WindowsFact]
    public void RestoreRequiresTheKnownPresetAndAValidBackup()
    {
        File.WriteAllBytes(Cache, Uncapped);
        Assert.False(Service().Inspect(directory.Path).CanRestore);
        Assert.Throws<FileNotFoundException>(() => Service().Restore(directory.Path));
        File.WriteAllText(Backup, "not stock");
        Assert.Throws<InvalidDataException>(() => Service().Restore(directory.Path));
        Assert.Equal(Uncapped, File.ReadAllBytes(Cache));
    }

    [WindowsFact]
    public void RestoreNeverOverwritesAnUnknownModifiedCache()
    {
        File.WriteAllBytes(Backup, Stock);
        Assert.Throws<InvalidDataException>(() => Service().Restore(directory.Path));
        Assert.Equal(Stock, File.ReadAllBytes(Cache));
    }

    [WindowsFact]
    public void ARunningGameAlsoBlocksRestore()
    {
        File.WriteAllBytes(Cache, Uncapped); File.WriteAllBytes(Backup, Stock);
        Assert.False(Service(() => true).Inspect(directory.Path).CanRestore);
        Assert.Throws<InvalidOperationException>(() => Service(() => true).Restore(directory.Path));
        Assert.Equal(Uncapped, File.ReadAllBytes(Cache));
    }

    [WindowsFact]
    public void MissingCacheIsReportedWithoutInventingAnAppliedState()
    {
        File.Delete(Cache);
        var status = Service().Inspect(directory.Path);
        Assert.False(status.IsUncapped); Assert.False(status.CanApply); Assert.False(status.CanRestore);
    }

    private void AssertNoTemporaryFiles()
    {
        Assert.Empty(Directory.GetFiles(directory.Path, "*.tmp"));
        Assert.False(File.Exists(directory.File(".rsmods-vsync.lock")));
    }
}
