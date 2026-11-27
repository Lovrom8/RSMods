#nullable enable
using System.IO;

namespace RSMods.Util
{
    /// <summary>
    /// The DLL writes RSMods_debug.txt only when the file already exists next to Rocksmith2014.exe,
    /// so creating or deleting the empty file turns its log on or off at the next game start.
    /// </summary>
    public static class DebugLogFile
    {
        public const string FileName = "RSMods_debug.txt";

        public static bool IsEnabled(string rocksmithFolder) => File.Exists(Path.Combine(rocksmithFolder, FileName));

        public static void SetEnabled(string rocksmithFolder, bool enabled)
        {
            string path = Path.Combine(rocksmithFolder, FileName);
            if (enabled)
            {
                // Dispose at once: an open handle would deny the DLL its write access at launch.
                if (!File.Exists(path))
                    File.Create(path).Dispose();
            }
            else if (File.Exists(path))
            {
                File.Delete(path);
            }
        }
    }
}
