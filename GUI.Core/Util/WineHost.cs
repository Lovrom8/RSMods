using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;

namespace RSMods.Util
{
    /// <summary>
    /// Wine on Linux, Proton included. There the Steam client runs outside the Wine prefix: the registry names the
    /// prefix's stub Steam folder, which has no userdata, so the saves are only found through the host's own Steam.
    /// </summary>
    public static class WineHost
    {
        /// <summary>
        /// The Linux Steam client's userdata folder as a path this process can open, or null when this isn't Wine on
        /// Linux or no Steam is found. Proton names the client it runs under; otherwise the usual install folders.
        /// </summary>
        public static string LinuxSteamUserdataFolder()
        {
            if (!OperatingSystem.IsWindows() || !OnLinux())
                return null;

            string home = Environment.GetEnvironmentVariable("HOME");
            IEnumerable<string> steamFolders = new[]
            {
                Environment.GetEnvironmentVariable("STEAM_COMPAT_CLIENT_INSTALL_PATH"),
                home is null ? null : home + "/.steam/steam",
                home is null ? null : home + "/.local/share/Steam",
                home is null ? null : home + "/.var/app/com.valvesoftware.Steam/.local/share/Steam",
            };

            return steamFolders
                .Where(folder => !string.IsNullOrEmpty(folder) && folder.StartsWith('/'))
                .Select(folder => DosPath(folder.TrimEnd('/') + "/userdata"))
                .FirstOrDefault(folder => folder is not null && Directory.Exists(folder));
        }

        private static bool OnLinux()
        {
            IntPtr ntdll = GetModuleHandleW("ntdll.dll");
            IntPtr export = ntdll == IntPtr.Zero ? IntPtr.Zero : GetProcAddress(ntdll, "wine_get_host_version");
            if (export == IntPtr.Zero)
                return false;

            Marshal.GetDelegateForFunctionPointer<WineGetHostVersion>(export)(out IntPtr sysname, out _);
            return Marshal.PtrToStringAnsi(sysname) == "Linux";
        }

        // Wine's own mapping from a Linux path to a drive path, so it holds however the prefix's drives are set up.
        private static string DosPath(string unixPath)
        {
            IntPtr kernel32 = GetModuleHandleW("kernel32.dll");
            IntPtr export = kernel32 == IntPtr.Zero ? IntPtr.Zero : GetProcAddress(kernel32, "wine_get_dos_file_name");
            if (export == IntPtr.Zero)
                return null;

            IntPtr result = Marshal.GetDelegateForFunctionPointer<WineGetDosFileName>(export)(unixPath);
            if (result == IntPtr.Zero)
                return null;

            try
            {
                return Marshal.PtrToStringUni(result);
            }
            finally
            {
                HeapFree(GetProcessHeap(), 0, result);
            }
        }

        [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
        private delegate void WineGetHostVersion(out IntPtr sysname, out IntPtr release);

        [UnmanagedFunctionPointer(CallingConvention.StdCall)]
        private delegate IntPtr WineGetDosFileName([MarshalAs(UnmanagedType.LPUTF8Str)] string unixPath);

        [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
        private static extern IntPtr GetModuleHandleW(string moduleName);

        [DllImport("kernel32.dll", CharSet = CharSet.Ansi, ExactSpelling = true)]
        private static extern IntPtr GetProcAddress(IntPtr module, string procName);

        [DllImport("kernel32.dll")]
        private static extern IntPtr GetProcessHeap();

        [DllImport("kernel32.dll")]
        private static extern bool HeapFree(IntPtr heap, uint flags, IntPtr memory);
    }
}
