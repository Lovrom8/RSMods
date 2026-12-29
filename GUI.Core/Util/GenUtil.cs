using Microsoft.Win32;
using RS2014_Mod_Installer.Core;
using RSMods.Core;
using RSMods.Data;
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Reflection;

namespace RSMods.Util
{
    public static class GenUtil
    {
        public static T Clamp<T>(T value, T min, T max) where T : IComparable<T>
            => value.CompareTo(min) < 0 ? min : value.CompareTo(max) > 0 ? max : value;

        public static bool IsDirectoryEmpty(string path) => !Directory.EnumerateFileSystemEntries(path).Any();

        /// <summary>
        /// One spelling for a folder we store and show: backslashes only, no trailing separator, and each part's
        /// casing as it is on disk (the registry hands back paths like "c:/program files (x86)/steam").
        /// </summary>
        public static string NormalizePath(string path)
        {
            if (string.IsNullOrWhiteSpace(path))
                return path;

            string full;
            try
            {
                full = Path.GetFullPath(path.Trim());
            }
            catch (Exception ex) when (ex is ArgumentException or NotSupportedException or PathTooLongException)
            {
                return path;
            }

            string root = Path.GetPathRoot(full) ?? string.Empty;
            full = full.Length > root.Length ? full.TrimEnd(Path.DirectorySeparatorChar) : full;

            try
            {
                var names = new Stack<string>();
                for (var dir = new DirectoryInfo(full); dir.Parent is { } parent; dir = parent)
                    names.Push(parent.EnumerateDirectories(dir.Name).FirstOrDefault()?.Name ?? dir.Name);

                return Path.Combine([root.ToUpperInvariant(), .. names]);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or System.Security.SecurityException)
            {
                return full; // Casing is cosmetic; the separators are already consistent.
            }
        }

        public static void ExtractEmbeddedResource(string outputDir, Assembly resourceAssembly, string resourceLocation, string[] files)
        {
            if (!Directory.Exists(outputDir))
                Directory.CreateDirectory(outputDir);

            foreach (string file in files)
            {
                string resourcePath = Path.Combine(outputDir, file);

                Stream stream = resourceAssembly.GetManifestResourceStream(String.Format("{0}.{1}", resourceLocation, file));

                if (stream == null)
                    return;

                using FileStream fileStream = new FileStream(resourcePath, FileMode.Create);
                stream.CopyTo(fileStream);
            }
        }

        public static string GetDefaultBrowser(string url)
        {
            if (!OperatingSystem.IsWindows())
                return url;

            const string ieFallback = "iexplore.exe";
            const string subKeyPath = @"Software\Microsoft\Windows\Shell\Associations\UrlAssociations\http\UserChoice";

            using (RegistryKey userChoiceKey = Registry.CurrentUser.OpenSubKey(subKeyPath))
            {
                string progId = userChoiceKey?.GetValue("Progid")?.ToString();

                if (string.IsNullOrEmpty(progId))
                {
                    return ieFallback;
                }

                if (progId.Contains("edge", StringComparison.OrdinalIgnoreCase))
                {
                    return $"microsoft-edge:{url}";
                }
            }

            return url;
        }

        public static T Map<T, TU>(this T target, TU source) // Copy properties of base class to its derived class 
        {
            var tprops = target.GetType().GetProperties();

            tprops.Where(x => x.CanWrite).ToList().ForEach(prop =>
            {
                var sp = source.GetType().GetProperty(prop.Name);
                if (sp != null)
                {
                    var value = sp.GetValue(source, null);
                    target.GetType().GetProperty(prop.Name).SetValue(target, value, null);
                }
            });

            return target;
        }

        /// <summary>
        /// A Rocksmith 2014 install has the game itself and its cache.psarc, which it needs to boot. Checking both
        /// rules out Steam's leftovers from an uninstall and folders that only hold a copied cache.psarc.
        /// </summary>
        public static bool IsRSFolder(this string folderPath)
        {
            if (!Directory.Exists(folderPath))
                return false;

            // macOS: RS Re-ARMed's game folder, with the app instead of the .exe
            bool hasGame = OperatingSystem.IsWindows()
                ? File.Exists(Path.Combine(folderPath, "Rocksmith2014.exe"))
                : Directory.Exists(Path.Combine(folderPath, "Rocksmith2014.app"));
            return hasGame && File.Exists(Path.Combine(folderPath, "cache.psarc"));
        }

        public static bool IsSavePath(this string savePath)
        {
            if (!Directory.Exists(savePath))
                return false;

            string localProfiles = Path.Combine(savePath, "LocalProfiles.json");

            return File.Exists(localProfiles);
        }

        /// <summary>
        /// Best-effort detection of the Rocksmith save folder. Reads the cached / persisted value and,
        /// as a side effect, refreshes <see cref="Constants.SavePathDeclined"/> from the settings file.
        /// Returns the found path or an empty string; interactive prompting lives in
        /// <see cref="RSLocationResolver"/>.
        /// </summary>
        public static string GetSaveFolder()
        {
            if (!IsSavePath(Constants.SavePath))
            {
                if (File.Exists(Constants.SettingsPath))
                {
                    var settings = new FlatKeyValueSettingsStore(Constants.SettingsPath);
                    Constants.SavePath = settings.GetString("SavePath");
                    Constants.SavePathDeclined = bool.TryParse(settings.GetString("BypassSavePrompt"), out bool declined) && declined;
                    if (Constants.SavePath != string.Empty)
                        return Constants.SavePath;
                }
            }
            else
            {
                return Constants.SavePath;
            }

            try
            {
                string potentialSaveFolder = GetSaveDirectory();

                if (potentialSaveFolder.IsSavePath())
                    return potentialSaveFolder;
            }
            catch
            {
                // Detection is best-effort; the resolver surfaces "not found" to the user.
            }

            return string.Empty;
        }

        public static string GetRsModsPath() => Path.Combine(GetRSDirectory(), "RSMods");

        /// <summary>
        /// The Rocksmith 2014 install folder: the cached / persisted value, or a search when there is none. A saved
        /// folder is returned even when it no longer holds the game, because screens call this while the app runs and
        /// must not switch installs midway; <see cref="RSLocationResolver"/> checks it once at startup.
        /// </summary>
        public static string GetRSDirectory()
        {
            if (!IsRSFolder(Constants.RSFolder))
            {
                if (File.Exists(Constants.SettingsPath))
                {
                    var settings = new FlatKeyValueSettingsStore(Constants.SettingsPath);
                    Constants.RSFolder = settings.GetString("RSPath");
                    if (Constants.RSFolder != string.Empty)
                    {
                        return Constants.RSFolder;
                    }
                }
            }
            else
            {
                return Constants.RSFolder;
            }

            return DetectRSDirectory();
        }

        /// <summary>
        /// Searches for the install folder, ignoring the saved one: the parent of our own folder, then Steam and the
        /// registry. Returns a validated folder, or an empty string when nothing is found.
        /// </summary>
        public static string DetectRSDirectory()
        {
            if (!OperatingSystem.IsWindows())
                return MacLocations.GameFolder.IsRSFolder() ? MacLocations.GameFolder : string.Empty;

            try
            {
                // Before anything else, check whether we are sitting inside a RS install folder.
                string startupParent = Directory.GetParent(AppContext.BaseDirectory)?.FullName;
                if (!string.IsNullOrEmpty(startupParent) && startupParent.IsRSFolder())
                    return startupParent;

                string steamFolder = RocksmithInstallFolders.SteamFolder();
                return steamFolder.Length == 0 ? string.Empty : FindRSFolder(steamFolder, RocksmithInstallFolders.FromRegistry());
            }
            catch
            {
                // Detection is best-effort
            }

            return string.Empty;
        }

        /// <summary>
        /// The first real install among Steam's own folder, the registry's folders and the other Steam libraries, or an
        /// empty string. A leftover folder doesn't end the search, because the game may have moved to another library.
        /// </summary>
        public static string FindRSFolder(string steamFolder, IEnumerable<string> registryFolders)
        {
            return registryFolders
                .Prepend(RocksmithInstallFolders.InLibrary(steamFolder))
                .Concat(RocksmithInstallFolders.FromSteamLibraries(steamFolder))
                .FirstOrDefault(IsRSFolder) ?? string.Empty;
        }

        /// <summary>
        /// Best-effort probe of the Steam userdata tree for a Rocksmith (221680) profile folder.
        /// Returns an empty string when none is found; callers fall back to the resolver's prompt.
        /// </summary>
        public static string GetSteamProfilesFolderManual()
        {
            string steamUserdataPath = Path.Combine(RocksmithInstallFolders.SteamFolder(), "userdata");
            try
            {
                var subdirs = new DirectoryInfo(steamUserdataPath).GetDirectories(@"221680", SearchOption.AllDirectories).ToArray();
                var userprofileFolder = subdirs.FirstOrDefault(dir => !dir.FullName.Contains("760")); //760 is the ID for Steam's screenshot thingy

                if (userprofileFolder != null && Directory.Exists(userprofileFolder.FullName))
                    return userprofileFolder.FullName;
            }
            catch (IOException)
            {
                // Steam not installed / userdata missing — nothing to detect.
            }

            return string.Empty;
        }

        /// <summary>
        /// The folder with one folder per Steam account, each keeping the game's saves under 221680/remote: Steam's
        /// userdata, or RS Re-ARMed's steam folder on macOS. Empty when Steam isn't found.
        /// </summary>
        public static string SteamAccountsFolder()
        {
            if (!OperatingSystem.IsWindows())
                return Path.Combine(MacLocations.Home, "steam");

            string steam = RocksmithInstallFolders.SteamFolder();
            string userdata = string.IsNullOrEmpty(steam) ? string.Empty : Path.Combine(steam, "userdata");
            if (Directory.Exists(userdata))
                return userdata;

            return WineHost.LinuxSteamUserdataFolder() ?? userdata;
        }

        /// <summary>The first account's save folder (&lt;account&gt;/221680/remote) with profiles in it, or an empty string.</summary>
        public static string FindSaveFolder(string accountsFolder)
        {
            if (string.IsNullOrEmpty(accountsFolder) || !Directory.Exists(accountsFolder))
                return string.Empty;

            try
            {
                return Directory.GetDirectories(accountsFolder)
                    .Select(account => Path.Combine(account, "221680", "remote"))
                    .FirstOrDefault(IsSavePath) ?? string.Empty;
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                return string.Empty;
            }
        }

        /// <summary>
        /// True when Steam is there but no account has a Rocksmith save yet: the game hasn't been run, or no profile
        /// was made. There is nothing to point the player at then; the save turns up once the game makes one.
        /// </summary>
        public static bool NoSaveYet(string accountsFolder)
        {
            if (string.IsNullOrEmpty(accountsFolder))
                return false;

            string steamFolder = Path.GetDirectoryName(Path.TrimEndingDirectorySeparator(accountsFolder));
            bool steamFound = !string.IsNullOrEmpty(steamFolder) && Directory.Exists(steamFolder);
            return steamFound && FindSaveFolder(accountsFolder).Length == 0;
        }

        /// <summary>
        /// Best-effort detection of the Rocksmith save (profile) folder: the cached value, then the Steam
        /// registry (each user's <c>userdata/&lt;id&gt;/221680/remote</c>), falling back to a userdata probe.
        /// Returns the found path or an empty string. Pure path detection — no prompting.
        /// </summary>
        public static string GetSaveDirectory(bool forceRegistry = false)
        {
            if (!forceRegistry && !string.IsNullOrEmpty(Constants.SavePath))
            {
                if (Constants.SavePath.IsSavePath())
                {
                    return Constants.SavePath;
                }

                Constants.SavePath = string.Empty;
            }

            if (!OperatingSystem.IsWindows())
                return MacLocations.SaveFolder();

            try
            {
                using var steamKey = Registry.CurrentUser.OpenSubKey(@"SOFTWARE\Valve\Steam");
                if (steamKey == null)
                    return GetSteamProfilesFolderManual();

                string steamPath = steamKey.GetValue("SteamPath") as string;
                if (string.IsNullOrEmpty(steamPath))
                    return GetSteamProfilesFolderManual();

                using var usersKey = steamKey.OpenSubKey("Users");
                if (usersKey == null)
                    return GetSteamProfilesFolderManual();

                foreach (string user in usersKey.GetSubKeyNames())
                {
                    string fullProfileFolder = Path.Combine(steamPath, "userdata", user, "221680", "remote");

                    if (Directory.Exists(fullProfileFolder))
                    {
                        return fullProfileFolder;
                    }
                }
            }
            catch { }

            return GetSteamProfilesFolderManual();
        }
    }
}
