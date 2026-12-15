using RSMods.SetAndForget;

namespace RSMods.Core.Tests;

public sealed class FrameRateCacheServiceTests : IDisposable
{
    private readonly TemporaryDirectory directory = new();
    private string Cache => directory.File("cache.psarc");

    public void Dispose() => directory.Dispose();

    [Fact]
    public void AMissingCacheIsReportedAndNothingCanChange()
    {
        FrameRateCacheStatus status = new FrameRateCacheService(() => false).Inspect(directory.Path);

        Assert.False(status.CanApply);
        Assert.False(status.CanRestore);
        Assert.Contains("not found", status.Message);
    }

    [Fact]
    public void AnUnreadableCacheIsUnknownAndLeftAlone()
    {
        byte[] garbage = [1, 2, 3, 4];
        File.WriteAllBytes(Cache, garbage);

        FrameRateCacheStatus status = new FrameRateCacheService(() => false).Inspect(directory.Path);

        Assert.False(status.CanApply);
        Assert.False(status.CanRestore);
        Assert.Contains("unknown", status.Message);
        Assert.Equal(garbage, File.ReadAllBytes(Cache));
    }

    [Fact]
    public void ARunningGameBlocksAWrite()
    {
        File.WriteAllBytes(Cache, [1, 2, 3, 4]);
        var service = new FrameRateCacheService(() => true);

        Assert.Throws<InvalidOperationException>(() => service.Apply(directory.Path));
        Assert.Equal([1, 2, 3, 4], File.ReadAllBytes(Cache));
    }
}
