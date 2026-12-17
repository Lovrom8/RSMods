#nullable enable
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;

namespace RSMods.Core
{
    /// <summary>
    /// The one rule for "RS_ASIO is installed": avrt.dll, RS_ASIO.dll and RS_ASIO.ini sit in the game folder under exactly
    /// those names (compared ignoring case). An ini alone, renamed copies such as RS_ASIO.dll.rsasiodisabled, or an
    /// avrt.dll on its own (other software ships one too) do not count.
    /// </summary>
    public static class RsAsioInstall
    {
        public static readonly IReadOnlyList<string> RequiredFiles = ["avrt.dll", "RS_ASIO.dll", "RS_ASIO.ini"];

        /// <summary>The required files missing from <paramref name="folder"/>; all of them when the folder is unknown or unreadable.</summary>
        public static IReadOnlyList<string> FindMissing(string? folder)
        {
            if (string.IsNullOrEmpty(folder))
                return RequiredFiles;

            HashSet<string> present;
            try
            {
                present = Directory.EnumerateFiles(folder).Select(Path.GetFileName).OfType<string>().ToHashSet(StringComparer.OrdinalIgnoreCase);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                return RequiredFiles;
            }

            return RequiredFiles.Where(file => !present.Contains(file)).ToList();
        }

        public static bool IsInstalled(string? folder) => FindMissing(folder).Count == 0;
    }
}
