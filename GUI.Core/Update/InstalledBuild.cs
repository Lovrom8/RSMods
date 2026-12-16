#nullable enable

using System;
using System.Diagnostics;
using System.IO;
using System.Text.RegularExpressions;

namespace RSMods.Core.Update
{
    /// <summary>The GitHub repo whose releases update the installed DLL, and the version they are compared with.</summary>
    public sealed record ReleaseSource(string Repo, Version Version);

    /// <summary>Reads which releases update the RSMods DLL installed in the Rocksmith folder, from its version info.</summary>
    public static class InstalledBuild
    {
        public const string OfficialRepo = "Lovrom8/RSMods";
        private const string NativeModFileName = "xinput1_3.dll";

        // DLL/Version.rc: "SpecialBuild" names the external mods, "PrivateBuild" the repo a custom build is released from.
        private const string ExternalModsPrefix = "External mods: ";
        private static readonly Regex DeclaredReleases =
            new(@"^Releases: (?<repo>[A-Za-z0-9-]+/[A-Za-z0-9._-]+) (?<version>\d+(?:\.\d+){1,3})$", RegexOptions.Compiled);

        /// <summary>
        /// The releases for the DLL in <paramref name="rocksmithFolder"/>. An official build, or a DLL that is missing or
        /// unreadable, is updated by RSMods releases against <paramref name="officialVersion"/>. Null for a custom build
        /// that names no repo of its own: an official release would replace it and drop its mods.
        /// </summary>
        public static ReleaseSource? Releases(string? rocksmithFolder, Version officialVersion)
        {
            string? path = string.IsNullOrEmpty(rocksmithFolder) ? null : Path.Combine(rocksmithFolder, NativeModFileName);
            if (path is null || !File.Exists(path))
                return new ReleaseSource(OfficialRepo, officialVersion);

            FileVersionInfo info;
            try
            {
                info = FileVersionInfo.GetVersionInfo(path);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                return new ReleaseSource(OfficialRepo, officialVersion);
            }

            return Classify(info.SpecialBuild, info.PrivateBuild, officialVersion);
        }

        public static ReleaseSource? Classify(string? specialBuild, string? privateBuild, Version officialVersion)
        {
            bool custom = specialBuild is not null && specialBuild.StartsWith(ExternalModsPrefix, StringComparison.Ordinal);
            if (!custom)
                return new ReleaseSource(OfficialRepo, officialVersion);

            return DeclaredRelease(privateBuild);
        }

        /// <summary>The repo and version a version resource's PrivateBuild declares ("Releases: owner/repo 1.2.3"), or null.</summary>
        public static ReleaseSource? DeclaredRelease(string? privateBuild)
        {
            Match declared = DeclaredReleases.Match(privateBuild ?? string.Empty);
            if (!declared.Success)
                return null;

            return new ReleaseSource(declared.Groups["repo"].Value, Version.Parse(declared.Groups["version"].Value));
        }
    }
}
