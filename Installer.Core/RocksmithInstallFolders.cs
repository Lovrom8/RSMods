using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;
using Microsoft.Win32;

namespace RS2014_Mod_Installer.Core
{
    /// <summary>
    /// The folders Steam and the registry give for Rocksmith 2014. The installer and the configurator each check for
    /// themselves whether a folder really holds the game.
    /// </summary>
    public static class RocksmithInstallFolders
    {
        private static readonly (string Key, string Value)[] InstallRegistryValues =
        [
            (@"HKEY_LOCAL_MACHINE\SOFTWARE\Wow6432Node\Ubisoft\Rocksmith2014", "installdir"),
            (@"HKEY_LOCAL_MACHINE\SOFTWARE\Wow6432Node\Microsoft\Windows\CurrentVersion\Uninstall\Steam App 221680", "InstallLocation"),
            (@"HKEY_LOCAL_MACHINE\SOFTWARE\Ubisoft\Rocksmith2014", "InstallLocation"),
            (@"HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Steam App 221680", "InstallLocation")
        ];

        private static readonly Regex NestedLibraryPath = new(@"^\s*""path""\s+""((?:[^""\\]|\\.)*)""", RegexOptions.IgnoreCase);

        // Only at the top level (one tab in): deeper numeric keys are the app lists of the current format.
        private static readonly Regex OneLineLibraryPath = new(@"^\t""\d+""\s+""((?:[^""\\]|\\.)*)""");

        /// <summary>Steam's own folder, or an empty string when Steam isn't installed.</summary>
        public static string SteamFolder()
            => RegistryString(@"HKEY_CURRENT_USER\SOFTWARE\Valve\Steam", "SteamPath").Replace('/', '\\');

        /// <summary>Where a Steam library keeps the game. Steam's own folder is a library too.</summary>
        public static string InLibrary(string libraryFolder)
            => Path.Combine(libraryFolder, "steamapps", "common", "Rocksmith2014");

        /// <summary>Install folders recorded in the registry, which may be out of date.</summary>
        public static IEnumerable<string> FromRegistry()
            => InstallRegistryValues.Select(entry => RegistryString(entry.Key, entry.Value)).Where(folder => folder.Length > 0);

        /// <summary>The game's folder in each Steam library that Steam says has it installed.</summary>
        public static IEnumerable<string> FromSteamLibraries(string steamFolder)
            => LibraryFolders(steamFolder).Where(HasAppManifest).Select(InLibrary);

        private static bool HasAppManifest(string libraryFolder)
            => File.Exists(Path.Combine(libraryFolder, "steamapps", "appmanifest_221680.acf"));

        private static List<string> LibraryFolders(string steamFolder)
        {
            string libraryList = Path.Combine(steamFolder, "steamapps", "libraryfolders.vdf");

            try
            {
                return File.Exists(libraryList) ? ParseLibraryFolders(File.ReadAllLines(libraryList)) : [];
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                // An unreadable list just means not found, so the user can still pick the folder.
                return [];
            }
        }

        // Steam library roots from libraryfolders.vdf. Current Steam nests each library as "<n>" { "path" "<dir>" ... };
        // before 2021 it was a one-line "<n>" "<dir>". Values escape backslashes as \\.
        internal static List<string> ParseLibraryFolders(IEnumerable<string> lines)
        {
            var libraries = new List<string>();
            foreach (string line in lines)
            {
                Match match = NestedLibraryPath.Match(line);
                if (!match.Success)
                    match = OneLineLibraryPath.Match(line);

                if (match.Success && match.Groups[1].Value.Length > 0)
                    libraries.Add(Regex.Replace(match.Groups[1].Value, @"\\(.)", "$1"));
            }

            return libraries;
        }

        private static string RegistryString(string keyName, string valueName)
        {
            if (!OperatingSystem.IsWindows())
                return string.Empty;

            try
            {
                return Registry.GetValue(keyName, valueName, "") as string ?? string.Empty;
            }
            catch (Exception)
            {
                return string.Empty;
            }
        }
    }
}
