using System.Net;
using System.Net.Http;
using RSMods.Core.Settings;
using RSMods.Core.Update;

namespace RSMods.Core.Tests;

public sealed class PluginDownloaderTests
{
    private static readonly ReleaseAsset Package = new("Pedal.rsmod", "https://github.com/someone/Pedal/releases/download/v1.3.0/Pedal.rsmod");

    private static async Task<string> FailedDownloadAsync(Func<HttpRequestMessage, HttpResponseMessage> response)
    {
        using var folder = new TemporaryDirectory();
        var handler = new QueueHttpMessageHandler();
        handler.Enqueue(response);

        var failure = await Assert.ThrowsAsync<PluginPackageException>(
            () => new PluginDownloader(new HttpClient(handler)).DownloadAsync(Package, folder.File("Pedal.rsmod")));
        return failure.Message;
    }

    [Fact]
    public async Task ThePackageIsSavedAsItWasSent()
    {
        using var folder = new TemporaryDirectory();
        byte[] contents = [.. Enumerable.Range(0, 200_000).Select(i => (byte)i)];
        var handler = new QueueHttpMessageHandler();
        handler.Enqueue(_ => new HttpResponseMessage(HttpStatusCode.OK) { Content = new ByteArrayContent(contents) });

        await new PluginDownloader(new HttpClient(handler)).DownloadAsync(Package, folder.File("Pedal.rsmod"));

        Assert.Equal(contents, File.ReadAllBytes(folder.File("Pedal.rsmod")));
        Assert.Equal(Package.DownloadUrl, Assert.Single(handler.Requests).Uri.AbsoluteUri);
    }

    [Fact]
    public async Task AFailedDownloadIsWordedForThePlayer()
    {
        const string expected = "Pedal.rsmod couldn't be downloaded from GitHub. Check your connection and try again.";

        Assert.Equal(expected, await FailedDownloadAsync(_ => new HttpResponseMessage(HttpStatusCode.NotFound)));
        Assert.Equal(expected, await FailedDownloadAsync(_ => throw new HttpRequestException("no network")));
        Assert.Equal(expected, await FailedDownloadAsync(_ => throw new TaskCanceledException("The client's own timeout.")));
    }

    [Fact]
    public async Task AFileTooLargeForAPluginIsStopped()
    {
        string message = await FailedDownloadAsync(
            _ => new HttpResponseMessage(HttpStatusCode.OK) { Content = new StreamContent(new Zeros(PluginDownloader.MaxBytes + 1)) });

        Assert.Contains("too large", message);
    }

    [Fact]
    public async Task ACancelledDownloadIsNotAFailure()
    {
        using var folder = new TemporaryDirectory();
        var handler = new QueueHttpMessageHandler();
        handler.Enqueue(_ => throw new TaskCanceledException());

        await Assert.ThrowsAnyAsync<OperationCanceledException>(() => new PluginDownloader(new HttpClient(handler))
            .DownloadAsync(Package, folder.File("Pedal.rsmod"), new CancellationToken(canceled: true)));
    }

    [Fact]
    public async Task AReleasesFilesAreReadFromGitHub()
    {
        var handler = new QueueHttpMessageHandler();
        handler.Enqueue(HttpStatusCode.OK, """
            { "tag_name": "v1.3.0", "name": "Pedal 1.3", "html_url": "https://github.com/someone/Pedal/releases/tag/v1.3.0",
              "assets": [{ "name": "Pedal.rsmod", "size": 10, "browser_download_url": "https://github.com/someone/Pedal/releases/download/v1.3.0/Pedal.rsmod" }] }
            """);
        handler.Enqueue(HttpStatusCode.OK, """{ "tag_name": "v1.2.0" }""");
        var service = new GitHubReleaseService(new HttpClient(handler));

        Assert.Equal([Package], (await service.GetLatestReleaseAsync("someone/Pedal")).Assets);
        Assert.Empty((await service.GetLatestReleaseAsync("someone/Pedal")).Assets);
    }

    // So many zero bytes, without holding them.
    private sealed class Zeros(long length) : Stream
    {
        private long _left = length;

        public override int Read(byte[] buffer, int offset, int count)
        {
            int read = (int)Math.Min(count, _left);
            _left -= read;
            return read;
        }

        public override bool CanRead => true;
        public override bool CanSeek => false;
        public override bool CanWrite => false;
        public override long Length => throw new NotSupportedException();
        public override long Position { get => throw new NotSupportedException(); set => throw new NotSupportedException(); }
        public override void Flush() { }
        public override long Seek(long offset, SeekOrigin origin) => throw new NotSupportedException();
        public override void SetLength(long value) => throw new NotSupportedException();
        public override void Write(byte[] buffer, int offset, int count) => throw new NotSupportedException();
    }
}
