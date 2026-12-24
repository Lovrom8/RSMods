using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading;
using System.Threading.Tasks;
using RSMods.Core.Update;

namespace RSMods.Core.Tests;

public class ModUpdatesTests
{
    private static readonly Version Running = new(1, 2, 8, 4);

    private sealed class FakeReleases : IGitHubReleaseService
    {
        public Dictionary<string, string> Tags { get; } = new(StringComparer.OrdinalIgnoreCase);
        public Dictionary<string, ReleaseAsset[]> Assets { get; } = new(StringComparer.OrdinalIgnoreCase);
        public HashSet<string> Failing { get; } = new(StringComparer.OrdinalIgnoreCase);
        public List<string> Requests { get; } = [];

        public Task<ReleaseInfo> GetLatestReleaseAsync(string repo, CancellationToken cancellationToken = default)
        {
            lock (Requests)
                Requests.Add(repo);
            if (Failing.Contains(repo) || !Tags.TryGetValue(repo, out string? tag))
                throw new HttpRequestExceptionLike();
            return Task.FromResult(new ReleaseInfo { TagName = tag, Title = tag, HtmlUrl = $"https://github.com/{repo}/releases/tag/{tag}", Assets = Assets.GetValueOrDefault(repo, []) });
        }
    }

    private sealed class HttpRequestExceptionLike : Exception;

    [Theory]
    [InlineData("RSModsInstaller-v1.2.9.0_OnCommit", "1.2.8.4", true)]
    [InlineData("RSModsInstaller-v1.2.8.4_OnCommit", "1.2.8.4", false)]
    [InlineData("v0.7.5", "0.7.5", false)]
    [InlineData("v0.7.6", "0.7.5", true)]
    [InlineData("v0.7", "0.7.0", false)]
    [InlineData("1.2.8.4-abc1234", "1.2.8.4", false)]
    [InlineData("v7-beta 2.1", "2.0", true)]
    [InlineData("v1.2.3.4.5", "1.2.3.4", false)]
    [InlineData("v1.2.7", "1.2.8.4", false)]
    public void IsNewer_AgreesWithTheInGameNotice(string tag, string installed, bool newer)
    {
        Assert.True(ReleaseVersioning.TryExtractVersion(tag, out Version latest));
        Assert.Equal(newer, ReleaseVersioning.IsNewer(latest, Version.Parse(installed)));
    }

    [Theory]
    [InlineData("latest")]
    [InlineData("v7")]
    [InlineData("")]
    public void TagsWithoutAVersion_CountAsNoVersion(string tag) =>
        Assert.False(ReleaseVersioning.TryExtractVersion(tag, out _));

    [Theory]
    [InlineData("1.2.9.0", "1.2.9")]
    [InlineData("0.7.0.0", "0.7")]
    [InlineData("1.2.8.4", "1.2.8.4")]
    [InlineData("0.3", "0.3")]
    public void Format_DropsTrailingZerosPastTwoParts(string version, string text) =>
        Assert.Equal(text, ReleaseVersioning.Format(Version.Parse(version)));

    private static ModUpdateRow Row(string name, Version? installed, string? tag, bool failed = false) =>
        new(name, "o/r", installed is null ? InstalledKind.FoundUnreadable : InstalledKind.Version, installed,
            tag is null ? null : new ReleaseInfo { TagName = tag }, failed);

    [Fact]
    public void Newer_ListsOnlyRowsWithAKnownOlderVersion()
    {
        ModUpdateRow[] rows =
        [
            Row("RSMods", Running, "v1.2.9.0"),
            Row("RS_ASIO", new Version(0, 7, 5), "v0.7.5"),
            Row("Extended Range", null, "v9.9"),
            Row("Audio bridge", new Version(0, 3), null, failed: true),
            Row("Other", new Version(1, 0), "nightly"),
        ];

        IReadOnlyList<ModUpdateRow> newer = ModUpdateChecker.Newer(rows);

        Assert.Equal(["RSMods"], newer.Select(r => r.Name));
    }

    private static string GameFolder(Action<string> fill)
    {
        string folder = Path.Combine(Path.GetTempPath(), "rsmods_updates_" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(folder);
        fill(folder);
        return folder;
    }

    [Fact]
    public async Task Check_ReportsEachTrackedItemWithItsInstalledStateAndLatestRelease()
    {
        string folder = GameFolder(f =>
        {
            File.WriteAllText(Path.Combine(f, "D3DX9_42.dll"), "x");
            File.WriteAllText(Path.Combine(f, "RS_ASIO.dll"), "x");
            File.WriteAllText(Path.Combine(f, "dinput8.dll"), "x");
        });
        try
        {
            var releases = new FakeReleases();
            releases.Tags[InstalledBuild.OfficialRepo] = "RSModsInstaller-v1.2.9.0_OnCommit";
            releases.Tags[ModUpdateChecker.RsAsioRepo] = "v0.7.6";
            releases.Tags[ModUpdateChecker.ExtendedRangeRepo] = "v1.0.0";
            releases.Failing.Add(ModUpdateChecker.AudioBridgeRepo);

            IReadOnlyList<ModUpdateRow> rows = await new ModUpdateChecker(releases).CheckAsync(folder, Running);

            Assert.Equal(["RSMods", "RS_ASIO", "Extended Range", "CDLC patch", "Audio bridge"], rows.Select(r => r.Name));
            Assert.True(rows[0].UpdateAvailable);
            Assert.Equal(Running, rows[0].InstalledVersion);

            // A file with no version resource is found but cannot be compared, so it is never called newer.
            Assert.Equal(InstalledKind.FoundUnreadable, rows[1].Installed);
            Assert.False(rows[1].UpdateAvailable);
            Assert.Equal(new Version(0, 7, 6), rows[1].LatestVersion);

            // dinput8.dll is shared by other mods: without RSXR's product name it is found but never read as RSXR.
            Assert.Equal(InstalledKind.FoundUnreadable, rows[2].Installed);
            Assert.False(rows[2].UpdateAvailable);

            // No release repo on record: the row exists, nothing is asked.
            Assert.Null(rows[3].Repo);
            Assert.Equal(InstalledKind.FoundUnreadable, rows[3].Installed);
            Assert.DoesNotContain(releases.Requests, r => r.Contains("CDLC", StringComparison.OrdinalIgnoreCase));

            Assert.True(rows[4].CheckFailed);
            Assert.Equal(InstalledKind.NoSource, rows[4].Installed);
        }
        finally
        {
            Directory.Delete(folder, true);
        }
    }

    [Fact]
    public async Task Check_AsksOncePerRepoAndAgainAfterAReset()
    {
        var releases = new FakeReleases();
        releases.Tags[InstalledBuild.OfficialRepo] = "v1.2.9";
        var checker = new ModUpdateChecker(releases);

        await checker.CheckAsync(null, Running);
        await checker.GetReleaseAsync(InstalledBuild.OfficialRepo);
        Assert.Equal(1, releases.Requests.Count(r => r == InstalledBuild.OfficialRepo));

        checker.Reset();
        await checker.GetReleaseAsync(InstalledBuild.OfficialRepo);
        Assert.Equal(2, releases.Requests.Count(r => r == InstalledBuild.OfficialRepo));
    }

    [Fact]
    public async Task AFailedFetchIsNotKept()
    {
        var releases = new FakeReleases();
        releases.Failing.Add(InstalledBuild.OfficialRepo);
        var checker = new ModUpdateChecker(releases);

        await Assert.ThrowsAsync<HttpRequestExceptionLike>(() => checker.GetReleaseAsync(InstalledBuild.OfficialRepo));
        releases.Failing.Clear();
        releases.Tags[InstalledBuild.OfficialRepo] = "v1.2.9";

        // The eviction runs as a continuation, so give it a moment to land.
        ReleaseInfo? second = null;
        for (int i = 0; i < 50 && second is null; i++)
        {
            try { second = await checker.GetReleaseAsync(InstalledBuild.OfficialRepo); }
            catch (HttpRequestExceptionLike) { await Task.Delay(20); }
        }

        Assert.Equal("v1.2.9", second?.TagName);
    }

    [Fact]
    public async Task NoNativeDll_IsTreatedAsTheOfficialBuild()
    {
        string folder = GameFolder(_ => { });
        try
        {
            // No xinput1_3.dll: the official build is assumed, so RSMods has its repo.
            var releases = new FakeReleases();
            releases.Tags[InstalledBuild.OfficialRepo] = "v1.2.8.4";

            IReadOnlyList<ModUpdateRow> rows = await new ModUpdateChecker(releases).CheckAsync(folder, Running);

            Assert.Equal(InstalledBuild.OfficialRepo, rows[0].Repo);
            Assert.False(rows[0].UpdateAvailable);
        }
        finally
        {
            Directory.Delete(folder, true);
        }
    }

    [Fact]
    public void APluginThatDeclaresItsReleasesGetsARow()
    {
        using var game = new TemporaryDirectory();
        string plugins = Path.Combine(game.Path, "RSMods", "Plugins");
        foreach (string id in new[] { "DropPedal", "Quiet", "Broken" })
        {
            Directory.CreateDirectory(Path.Combine(plugins, id));
            File.WriteAllText(Path.Combine(plugins, id, $"{id}.dll"), "x");
        }
        var privateBuilds = new Dictionary<string, string?>
        {
            ["DropPedal"] = "Releases: Cheesewizard/DropPedal 1.2.0",
            ["Quiet"] = null,
            ["Broken"] = "Releases: Cheesewizard/../evil 1.0",
        };

        var releases = ModUpdateChecker.PluginReleases(
            game.Path, dll => privateBuilds[Path.GetFileNameWithoutExtension(dll)]);

        var row = Assert.Single(releases);
        Assert.Equal("DropPedal", row.Id);
        Assert.Equal(new ReleaseSource("Cheesewizard/DropPedal", new Version(1, 2, 0)), row.Release);
    }

    [Theory]
    [InlineData("v1.3.0", "DropPedal.rsmod", true)]
    [InlineData("v1.3.0", "droppedal.RSMOD", true)]
    [InlineData("v1.3.0", "Source.zip", false)]
    [InlineData("v1.2.0", "DropPedal.rsmod", false)]
    public async Task APluginsPackageIsOfferedOnlyFromANewerRelease(string tag, string file, bool offered)
    {
        using var game = new TemporaryDirectory();
        string folder = Path.Combine(game.Path, "RSMods", "Plugins", "DropPedal");
        Directory.CreateDirectory(folder);
        File.WriteAllText(Path.Combine(folder, "DropPedal.dll"), "x");
        var releases = new FakeReleases();
        releases.Tags["someone/DropPedal"] = tag;
        releases.Assets["someone/DropPedal"] = [new("notes.txt", "https://example.invalid/notes"), new(file, "https://example.invalid/package")];
        var checker = new ModUpdateChecker(releases) { PrivateBuildOf = _ => "Releases: someone/DropPedal 1.2.0" };

        ModUpdateRow plugin = Assert.Single(await checker.CheckPluginsAsync(game.Path));
        IReadOnlyList<ModUpdateRow> all = await checker.CheckAsync(game.Path, Running);

        Assert.Equal("DropPedal (plugin)", plugin.Name);
        Assert.Equal("DropPedal", plugin.PluginId);
        Assert.Equal(offered ? "https://example.invalid/package" : null, plugin.Package?.DownloadUrl);
        Assert.Equal(plugin, all[^1]);
        Assert.All(all.SkipLast(1), row => Assert.Null(row.PluginId));
        Assert.Single(releases.Requests, "someone/DropPedal");
    }

    [Fact]
    public void WithoutAGameFolderNoPluginIsChecked() =>
        Assert.Empty(ModUpdateChecker.PluginReleases(null, _ => "Releases: someone/Plugin 1.0"));
}
