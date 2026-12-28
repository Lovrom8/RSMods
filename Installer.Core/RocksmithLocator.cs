using System;
using System.IO;
using System.Linq;

namespace RS2014_Mod_Installer.Core
{
    public enum RocksmithLocationStatus
    {
        Found,
        CachePsarcMissing,
        NotFound
    }

    public sealed class RocksmithLocationResult(RocksmithLocationStatus status, string path)
    {
        public RocksmithLocationStatus Status { get; } = status;

        // Best-effort discovered path. Non-empty for Found and CachePsarcMissing; empty for NotFound.
        public string Path { get; } = path ?? string.Empty;
    }

    // Locates the Rocksmith 2014 install folder from Steam and the registry. When automatic discovery
    // fails it reports NotFound/CachePsarcMissing and lets the UI layer prompt the user.
    public static class RocksmithLocator
    {
        public static RocksmithLocationResult Locate()
        {
            string steamRoot = RocksmithInstallFolders.SteamFolder();
            if (string.IsNullOrEmpty(steamRoot))
                return new RocksmithLocationResult(RocksmithLocationStatus.NotFound, string.Empty);

            // A default folder without cache.psarc may be a leftover; another source can still find the real install.
            string cachePsarcMissing = string.Empty;

            string defaultPath = RocksmithInstallFolders.InLibrary(steamRoot);
            if (Directory.Exists(defaultPath))
            {
                if (File.Exists(Path.Combine(defaultPath, "cache.psarc")))
                    return new RocksmithLocationResult(RocksmithLocationStatus.Found, defaultPath);

                cachePsarcMissing = defaultPath;
            }

            // Then each known registry install location, then custom Steam library folders from libraryfolders.vdf.
            // Any candidate must be a real RS folder to count.
            string candidate = FindRSFolderCandidate(steamRoot);
            if (!string.IsNullOrEmpty(candidate))
                return new RocksmithLocationResult(RocksmithLocationStatus.Found, candidate);

            return string.IsNullOrEmpty(cachePsarcMissing)
                ? new RocksmithLocationResult(RocksmithLocationStatus.NotFound, string.Empty)
                : new RocksmithLocationResult(RocksmithLocationStatus.CachePsarcMissing, cachePsarcMissing);
        }

        private static string FindRSFolderCandidate(string steamRoot)
        {
            return RocksmithInstallFolders.FromRegistry()
                .Concat(RocksmithInstallFolders.FromSteamLibraries(steamRoot))
                .FirstOrDefault(IsReadableRocksmithFolder);
        }

        // A folder qualifies as a Rocksmith 2014 install if it has a non-empty dlc/ directory and a
        // cache.psarc. Used both by discovery and to validate a folder the user selects manually.
        public static bool IsRocksmithFolder(string folderPath)
        {
            if (string.IsNullOrEmpty(folderPath) || !Directory.Exists(folderPath)) return false;

            string dlcFolderPath = System.IO.Path.Combine(folderPath, "dlc");
            string cachePsarcPath = System.IO.Path.Combine(folderPath, "cache.psarc");

            return Directory.Exists(dlcFolderPath) && !IsDirectoryEmpty(dlcFolderPath) && File.Exists(cachePsarcPath);
        }

        // For discovery: a candidate that can't be read (access denied on dlc/) just isn't the one.
        private static bool IsReadableRocksmithFolder(string folderPath)
        {
            try
            {
                return IsRocksmithFolder(folderPath);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                return false;
            }
        }

        private static bool IsDirectoryEmpty(string path) => !Directory.EnumerateFileSystemEntries(path).Any();
    }
}
