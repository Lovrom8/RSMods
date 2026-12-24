#nullable enable
using System;
using System.IO;
using System.Net.Http;
using System.Threading;
using System.Threading.Tasks;
using RSMods.Core.Settings;

namespace RSMods.Core.Update;

/// <summary>Downloads a plugin's package from its release, for <see cref="PluginPackage"/> to check and install.</summary>
public sealed class PluginDownloader(HttpClient httpClient)
{
    // Far more than a plugin needs, so a wrong file can't fill the disk.
    internal const long MaxBytes = 256 * 1024 * 1024;

    // The client's own timeout ends with the response's headers.
    private static readonly TimeSpan Timeout = TimeSpan.FromMinutes(10);

    /// <exception cref="PluginPackageException">It couldn't be downloaded, worded for the player.</exception>
    public async Task DownloadAsync(ReleaseAsset package, string path, CancellationToken cancellationToken = default)
    {
        using var timeout = CancellationTokenSource.CreateLinkedTokenSource(cancellationToken);
        timeout.CancelAfter(Timeout);
        try
        {
            using HttpResponseMessage response = await httpClient
                .GetAsync(package.DownloadUrl, HttpCompletionOption.ResponseHeadersRead, timeout.Token).ConfigureAwait(false);
            response.EnsureSuccessStatusCode();

            await using Stream body = await response.Content.ReadAsStreamAsync(timeout.Token).ConfigureAwait(false);
            await using FileStream file = File.Create(path);
            await CopyAsync(body, file, package.Name, timeout.Token).ConfigureAwait(false);
        }
        catch (Exception ex) when (ex is HttpRequestException or HttpIOException
            || (ex is OperationCanceledException && !cancellationToken.IsCancellationRequested))
        {
            throw new PluginPackageException($"{package.Name} couldn't be downloaded from GitHub. Check your connection and try again.", ex);
        }
    }

    private static async Task CopyAsync(Stream body, Stream file, string name, CancellationToken cancellationToken)
    {
        byte[] buffer = new byte[81920];
        long total = 0;
        int read;
        while ((read = await body.ReadAsync(buffer, cancellationToken).ConfigureAwait(false)) > 0)
        {
            total += read;
            if (total > MaxBytes)
                throw new PluginPackageException($"{name} is too large to be a plugin, so the download was stopped.");

            await file.WriteAsync(buffer.AsMemory(0, read), cancellationToken).ConfigureAwait(false);
        }
    }
}
