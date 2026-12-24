#nullable enable

using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using RSMods.Core.Settings;

namespace RSMods.Core.Update
{
    /// <summary>What the GUI can tell about a mod's installed copy.</summary>
    public enum InstalledKind
    {
        /// <summary>Its version is known.</summary>
        Version,
        /// <summary>Its file is in the game folder but carries no version to compare.</summary>
        FoundUnreadable,
        NotInstalled,
        /// <summary>No file identifies this mod's install, so nothing is checked.</summary>
        NoSource,
    }

    /// <summary>
    /// A mod whose releases are tracked. <see cref="Repo"/> is null where no release repo is established;
    /// <see cref="InstalledFile"/> is the file in the game folder that shows it is installed, null where none identifies it.
    /// <see cref="ProductName"/>, when set, must match the file's product name before its version is trusted: the file
    /// name alone may belong to another mod.
    /// </summary>
    public sealed record TrackedMod(string Name, string? Repo, string? InstalledFile, bool FileCarriesVersion, string? ProductName = null);

    /// <summary>One line of the updates list.</summary>
    public sealed record ModUpdateRow(
        string Name, string? Repo, InstalledKind Installed, Version? InstalledVersion, ReleaseInfo? Latest, bool CheckFailed)
    {
        public Version? LatestVersion =>
            Latest is not null && ReleaseVersioning.TryExtractVersion(Latest.TagName, out Version v) ? v : null;

        /// <summary>The release is strictly newer than a known installed version; anything unknown stays quiet.</summary>
        public bool UpdateAvailable =>
            InstalledVersion is { } installed && LatestVersion is { } latest && ReleaseVersioning.IsNewer(latest, installed);

        /// <summary>Set on a plugin's row.</summary>
        public string? PluginId { get; init; }

        /// <summary>The newer release's &lt;Id&gt;.rsmod, which the Plugins page can install; null without an update or such a file.</summary>
        public ReleaseAsset? Package => PluginId is null || !UpdateAvailable
            ? null
            : Latest!.Assets.FirstOrDefault(asset => string.Equals(asset.Name, $"{PluginId}.rsmod", StringComparison.OrdinalIgnoreCase));
    }

    /// <summary>Builds the updates list from the installed files and the latest releases, through one cached fetch per repo.</summary>
    public sealed class ModUpdateChecker
    {
        public const string RsAsioRepo = "mdias/rs_asio";
        public const string ExtendedRangeRepo = "SomeeName/rs-extended-range";
        public const string AudioBridgeRepo = "Cheesewizard/RocksmithAudioBridge";

        // The peers of RSMods. RS_ASIO and the CDLC patch (D3DX9_42.dll) are named by the DLL and the roadmap; RSXR
        // installs dinput8.dll, a name other mods use too, so its version is read only when the file says it is RSXR
        // (version resource since 1.0.0-beta.8). The audio bridge
        // shares xinput1_3.dll with RSMods, so no file tells it apart. The CDLC patch has no release repo on record.
        public static readonly IReadOnlyList<TrackedMod> Peers =
        [
            new("RS_ASIO", RsAsioRepo, "RS_ASIO.dll", true),
            new("Extended Range", ExtendedRangeRepo, "dinput8.dll", true, "RS Extended Range"),
            new("CDLC patch", null, "D3DX9_42.dll", false),
            new("Audio bridge", AudioBridgeRepo, null, false),
        ];

        private readonly IGitHubReleaseService _releases;
        private readonly object _lock = new();
        private Dictionary<string, Task<ReleaseInfo>> _fetches = new(StringComparer.OrdinalIgnoreCase);

        public ModUpdateChecker(IGitHubReleaseService releases) =>
            _releases = releases ?? throw new ArgumentNullException(nameof(releases));

        /// <summary>Reads a DLL's PrivateBuild; the tests' DLLs have no version resource.</summary>
        internal Func<string, string?> PrivateBuildOf { get; init; } = ReadPrivateBuild;

        /// <summary>The latest release of a repo; asked once, so the page and the list share one request. A failure is not kept.</summary>
        public Task<ReleaseInfo> GetReleaseAsync(string repo)
        {
            lock (_lock)
            {
                if (_fetches.TryGetValue(repo, out Task<ReleaseInfo>? known))
                    return known;

                Dictionary<string, Task<ReleaseInfo>> fetches = _fetches;
                Task<ReleaseInfo> fetch = Task.Run(() => _releases.GetLatestReleaseAsync(repo));
                fetches[repo] = fetch;
                _ = fetch.ContinueWith(
                    _ =>
                    {
                        lock (_lock)
                        {
                            if (fetches.TryGetValue(repo, out Task<ReleaseInfo>? current) && current == fetch)
                                fetches.Remove(repo);
                        }
                    },
                    TaskContinuationOptions.OnlyOnFaulted);
                return fetch;
            }
        }

        /// <summary>Forgets what was fetched, so the next check asks GitHub again.</summary>
        public void Reset()
        {
            lock (_lock)
                _fetches = new Dictionary<string, Task<ReleaseInfo>>(StringComparer.OrdinalIgnoreCase);
        }

        public async Task<IReadOnlyList<ModUpdateRow>> CheckAsync(string? rocksmithFolder, Version officialVersion)
        {
            var lines = new List<(string Name, string? Repo, InstalledKind Kind, Version? Version)>();

            ReleaseSource? own = InstalledBuild.Releases(rocksmithFolder, officialVersion);
            lines.Add(own is null
                ? ("RSMods (custom build)", null, InstalledKind.NoSource, null)
                : ("RSMods", own.Repo, InstalledKind.Version, own.Version));

            foreach (TrackedMod peer in Peers)
            {
                (InstalledKind kind, Version? version) = Inspect(rocksmithFolder, peer);
                lines.Add((peer.Name, peer.Repo, kind, version));
            }

            Task<IReadOnlyList<ModUpdateRow>> plugins = CheckPluginsAsync(rocksmithFolder);
            ModUpdateRow[] rows = await Task.WhenAll(lines.Select(l => RowAsync(l.Name, l.Repo, l.Kind, l.Version))).ConfigureAwait(false);
            return [.. rows, .. await plugins.ConfigureAwait(false)];
        }

        /// <summary>The rows of the installed plugins that declare their releases.</summary>
        public async Task<IReadOnlyList<ModUpdateRow>> CheckPluginsAsync(string? rocksmithFolder) =>
            await Task.WhenAll(PluginReleases(rocksmithFolder, PrivateBuildOf).Select(p => PluginRowAsync(p.Id, p.Release))).ConfigureAwait(false);

        private async Task<ModUpdateRow> PluginRowAsync(string id, ReleaseSource release)
        {
            ModUpdateRow row = await RowAsync($"{id} (plugin)", release.Repo, InstalledKind.Version, release.Version).ConfigureAwait(false);
            return row with { PluginId = id };
        }

        private async Task<ModUpdateRow> RowAsync(string name, string? repo, InstalledKind kind, Version? version)
        {
            if (repo is null)
                return new ModUpdateRow(name, null, kind, version, null, false);

            try
            {
                ReleaseInfo latest = await GetReleaseAsync(repo).ConfigureAwait(false);
                return new ModUpdateRow(name, repo, kind, version, latest, false);
            }
            catch (Exception)
            {
                // Offline, rate-limited or a changed schema: the row says so and the list keeps working.
                return new ModUpdateRow(name, repo, kind, version, null, true);
            }
        }

        /// <summary>
        /// The plugins whose DLL declares its releases as a custom RSMods build does: "Releases: owner/repo 1.2.3" in
        /// its version resource's PrivateBuild. A plugin that declares none gets no row, since nothing could be checked.
        /// </summary>
        internal static IReadOnlyList<(string Id, ReleaseSource Release)> PluginReleases(
            string? rocksmithFolder, Func<string, string?> privateBuildOf)
        {
            if (string.IsNullOrEmpty(rocksmithFolder))
                return [];

            string pluginsFolder = PluginCatalog.PluginsFolder(rocksmithFolder);
            if (!Directory.Exists(pluginsFolder))
                return [];

            var releases = new List<(string, ReleaseSource)>();
            foreach (string id in PluginCatalog.Ids(pluginsFolder))
            {
                string dll = PluginCatalog.DllPath(pluginsFolder, id);
                ReleaseSource? release = File.Exists(dll) ? InstalledBuild.DeclaredRelease(privateBuildOf(dll)) : null;
                if (release is not null)
                    releases.Add((id, release));
            }

            return releases;
        }

        private static string? ReadPrivateBuild(string path)
        {
            try
            {
                return FileVersionInfo.GetVersionInfo(path).PrivateBuild;
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                return null;
            }
        }

        private static (InstalledKind, Version?) Inspect(string? rocksmithFolder, TrackedMod mod)
        {
            if (mod.InstalledFile is null)
                return (InstalledKind.NoSource, null);
            if (string.IsNullOrEmpty(rocksmithFolder))
                return (InstalledKind.NotInstalled, null);

            string path = Path.Combine(rocksmithFolder, mod.InstalledFile);
            if (!File.Exists(path))
                return (InstalledKind.NotInstalled, null);

            if (mod.FileCarriesVersion)
            {
                try
                {
                    FileVersionInfo info = FileVersionInfo.GetVersionInfo(path);
                    if (mod.ProductName is not null && !string.Equals(info.ProductName, mod.ProductName, StringComparison.Ordinal))
                        return (InstalledKind.FoundUnreadable, null);

                    // ProductVersion carries the full release name (1.0.0-beta.8); FileVersion may hold only numbers.
                    string text = mod.ProductName is not null ? info.ProductVersion ?? string.Empty : info.FileVersion ?? info.ProductVersion ?? string.Empty;
                    if (ReleaseVersioning.TryExtractVersion(text, out Version version))
                        return (InstalledKind.Version, version);
                }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
                {
                    // Unreadable counts as no version.
                }
            }

            return (InstalledKind.FoundUnreadable, null);
        }

        /// <summary>The rows with a newer release, in list order.</summary>
        public static IReadOnlyList<ModUpdateRow> Newer(IEnumerable<ModUpdateRow> rows) =>
            rows.Where(r => r.UpdateAvailable).ToList();
    }
}
