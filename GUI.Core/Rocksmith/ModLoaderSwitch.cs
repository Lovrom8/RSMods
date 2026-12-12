#nullable enable
using System;
using System.Diagnostics;
using System.IO;
using RS2014_Mod_Installer.Core;

namespace RSMods
{
    public enum ModLoaderState
    {
        /// <summary>xinput1_3.dll is in the game folder, so the game loads RSMods.</summary>
        On,
        /// <summary>Only xinput1_3.dll.off is there: the game starts without any mod.</summary>
        Off,
        /// <summary>Neither file is there.</summary>
        Missing,
        /// <summary>xinput1_3.dll belongs to another program, such as a controller wrapper, so it's left alone.</summary>
        OtherProgram,
    }

    /// <summary>
    /// Turns every mod off or on at once. The game loads RSMods as xinput1_3.dll, so renaming it to
    /// xinput1_3.dll.off makes the game start without it. Settings are left as they are.
    /// </summary>
    public static class ModLoaderSwitch
    {
        public const string DllName = ExistingNativeModInspector.NativeModFileName;
        public const string OffName = DllName + ".off";

        public static ModLoaderState State(string rocksmithFolder)
        {
            if (File.Exists(Path.Combine(rocksmithFolder, DllName)))
            {
                bool otherProgram = ExistingNativeModInspector.Inspect(rocksmithFolder).Kind == ExistingNativeModKind.OtherProgram;
                return otherProgram ? ModLoaderState.OtherProgram : ModLoaderState.On;
            }

            if (File.Exists(Path.Combine(rocksmithFolder, OffName)))
                return ModLoaderState.Off;

            return ModLoaderState.Missing;
        }

        /// <summary>
        /// Renames the DLL so the game does or doesn't load it, and returns the state that results. Another program's
        /// DLL is never renamed. Throws <see cref="ModLoaderSwitchException"/> when the file can't be renamed.
        /// </summary>
        public static ModLoaderState Set(string rocksmithFolder, bool on)
        {
            if (State(rocksmithFolder) == ModLoaderState.OtherProgram)
                return ModLoaderState.OtherProgram;

            string dllPath = Path.Combine(rocksmithFolder, DllName);
            string offPath = Path.Combine(rocksmithFolder, OffName);
            string action = on ? "turned on" : "turned off";

            try
            {
                if (on)
                    TurnOn(dllPath, offPath);
                else
                    TurnOff(dllPath, offPath);
            }
            catch (UnauthorizedAccessException ex)
            {
                throw new ModLoaderSwitchException(
                    $"RSMods couldn't be {action} because Windows doesn't allow changing files in the Rocksmith folder. " +
                    $"Check that your account can edit that folder.\n{ex.Message}", ex);
            }
            catch (IOException ex)
            {
                throw new ModLoaderSwitchException(
                    $"RSMods couldn't be {action} because {DllName} is in use. Close Rocksmith 2014 and try again.\n{ex.Message}", ex);
            }

            return State(rocksmithFolder);
        }

        /// <summary>
        /// True while Rocksmith 2014 runs. Windows lets a loaded DLL be renamed, so the switch is refused meanwhile
        /// rather than appearing to work and only taking effect at the next launch.
        /// </summary>
        public static bool GameIsRunning()
        {
            Process[] processes = Process.GetProcessesByName("Rocksmith2014");
            bool running = processes.Length != 0;

            foreach (Process process in processes)
                process.Dispose();

            return running;
        }

        private static void TurnOn(string dllPath, string offPath)
        {
            // An installed DLL is newer than a switched-off one; it stays.
            if (File.Exists(dllPath) || !File.Exists(offPath))
                return;

            File.Move(offPath, dllPath);
        }

        private static void TurnOff(string dllPath, string offPath)
        {
            if (!File.Exists(dllPath))
                return;

            // A leftover .off is an older copy; the DLL being switched off replaces it.
            File.Move(dllPath, offPath, overwrite: true);
        }
    }

    public sealed class ModLoaderSwitchException(string message, Exception inner) : Exception(message, inner);
}
