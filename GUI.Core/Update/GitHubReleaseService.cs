using System;
using System.Collections.Generic;
using System.Linq;
using System.Net.Http;
using System.Text.RegularExpressions;
using System.Threading;
using System.Threading.Tasks;
using Newtonsoft.Json.Linq;

namespace RSMods.Core.Update
{
    /// <summary>Pulls a comparable version out of a GitHub release tag/name.</summary>
    public static class ReleaseVersioning
    {
        // First dotted run in a tag like "RSModsInstaller-v1.2.8.4_OnCommit" -> "1.2.8.4".
        private static readonly Regex VersionPattern = new(@"\d+(?:\.\d+){1,3}", RegexOptions.Compiled);

        public static bool TryExtractVersion(string text, out Version version)
        {
            version = null;
            if (string.IsNullOrWhiteSpace(text))
                return false;

            Match match = VersionPattern.Match(text);
            return match.Success && Version.TryParse(match.Value, out version);
        }

        /// <summary>True when the release is strictly newer. Missing components count as 0, so 0.3 and 0.3.0 are equal.</summary>
        public static bool IsNewer(Version release, Version installed) =>
            Padded(release) > Padded(installed);

        /// <summary>"1.2.9" for 1.2.9.0 and "0.7" for 0.7.0.0: trailing zeros past two components are dropped, as in the in-game notice.</summary>
        public static string Format(Version version)
        {
            Version padded = Padded(version);
            int[] parts = [padded.Major, padded.Minor, padded.Build, padded.Revision];
            int count = parts.Length;
            while (count > 2 && parts[count - 1] == 0)
                count--;
            return string.Join(".", parts.Take(count));
        }

        private static Version Padded(Version version) =>
            new(version.Major, version.Minor, Math.Max(version.Build, 0), Math.Max(version.Revision, 0));
    }

    /// <summary>A file attached to a release.</summary>
    public sealed record ReleaseAsset(string Name, string DownloadUrl);

    /// <summary>The latest published release as shown on the Home tab.</summary>
    public sealed class ReleaseInfo
    {
        /// <summary>Release title, falling back to the tag when GitHub leaves the name blank.</summary>
        public string Title { get; set; } = string.Empty;
        public string TagName { get; set; } = string.Empty;
        public DateTimeOffset? PublishedAt { get; set; }
        /// <summary>Release body, in GitHub-flavoured Markdown.</summary>
        public string Notes { get; set; } = string.Empty;
        /// <summary>Human-facing release page (not the API URL).</summary>
        public string HtmlUrl { get; set; } = string.Empty;
        public IReadOnlyList<ReleaseAsset> Assets { get; set; } = [];
    }

    public interface IGitHubReleaseService
    {
        /// <param name="repo">The GitHub repo as owner/name.</param>
        Task<ReleaseInfo> GetLatestReleaseAsync(string repo, CancellationToken cancellationToken = default);
    }

    /// <summary>Reads a repo's newest release from the public GitHub API: RSMods', or a custom build's own. No auth:
    /// subject to GitHub's unauthenticated rate limit, which is ample for a once-per-launch check.</summary>
    public sealed class GitHubReleaseService : IGitHubReleaseService
    {
        private readonly HttpClient _httpClient;

        public GitHubReleaseService(HttpClient httpClient) =>
            _httpClient = httpClient ?? throw new ArgumentNullException(nameof(httpClient));

        public async Task<ReleaseInfo> GetLatestReleaseAsync(string repo, CancellationToken cancellationToken = default)
        {
            // "latest" excludes drafts and pre-releases, matching what users actually download.
            string endpoint = $"https://api.github.com/repos/{repo}/releases/latest";
            using var request = new HttpRequestMessage(HttpMethod.Get, endpoint);
            // GitHub rejects requests without a User-Agent; the Accept header pins the v3 JSON schema.
            request.Headers.UserAgent.ParseAdd("RSMods-Configurator");
            request.Headers.Accept.ParseAdd("application/vnd.github+json");

            using HttpResponseMessage response =
                await _httpClient.SendAsync(request, cancellationToken).ConfigureAwait(false);
            response.EnsureSuccessStatusCode();

            string json = await response.Content.ReadAsStringAsync().ConfigureAwait(false);
            JObject body = JObject.Parse(json);

            string tag = (string)body["tag_name"] ?? string.Empty;
            string name = (string)body["name"];

            return new ReleaseInfo
            {
                TagName = tag,
                Title = string.IsNullOrWhiteSpace(name) ? tag : name,
                Notes = (string)body["body"] ?? string.Empty,
                HtmlUrl = (string)body["html_url"] ?? string.Empty,
                PublishedAt = (DateTimeOffset?)body["published_at"],
                Assets = (body["assets"] as JArray ?? []).Select(ReadAsset).ToList(),
            };
        }

        private static ReleaseAsset ReadAsset(JToken asset) =>
            new((string)asset["name"] ?? string.Empty, (string)asset["browser_download_url"] ?? string.Empty);
    }
}
