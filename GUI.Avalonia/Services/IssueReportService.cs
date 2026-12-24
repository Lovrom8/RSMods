#nullable enable
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Runtime.InteropServices;
using Microsoft.Win32;
using RS2014_Mod_Installer.Core;
using RSMods.Core;
using RSMods.Core.Settings;
using RSMods.Core.Util;
using RSMods.Data;

namespace RSMods.Services;

/// <summary>Gathers what a bug report says about this machine: the OS, this build and RS_ASIO.</summary>
internal sealed class IssueReportService(AsioSettingsService asio)
{
    public string Url()
    {
        IReadOnlyList<string> missing = asio.FindMissingFiles();
        string[] present = RsAsioInstall.RequiredFiles
            .Where(file => !missing.Contains(file, StringComparer.OrdinalIgnoreCase))
            .ToArray();

        return IssueReport.Url(new IssueReportInput(OperatingSystemName(), AppVersion.Display, RocksmithBuild(), present, missing,
            EnabledPlugins().Select(PluginCatalog.Describe).ToList()));
    }

    /// <summary>Only the plugins switched on: the others never run in the game.</summary>
    public static IReadOnlyList<InstalledPlugin> EnabledPlugins()
    {
        if (string.IsNullOrEmpty(Constants.RSFolder))
            return [];

        return PluginCatalog.List(Constants.RSFolder)
            .Where(plugin => plugin.Enabled)
            .ToList();
    }

    private static string RocksmithBuild()
    {
        if (string.IsNullOrEmpty(Constants.RSFolder))
            return "Rocksmith folder not set";

        try
        {
            GameBuild build = GameBuilds.Identify(Constants.RSFolder);
            if (build != GameBuild.Unknown)
                return IssueReport.RocksmithBuildName(build);

            using FileStream stream = new(Path.Combine(Constants.RSFolder, "Rocksmith2014.exe"), FileMode.Open, FileAccess.Read, FileShare.ReadWrite);
            return IssueReport.RocksmithBuildName(build, Convert.ToHexString(SHA256.HashData(stream)));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return IssueReport.RocksmithBuildName(GameBuild.Unknown);
        }
    }

    /// <summary>"Windows 11 Home 24H2 (build 26100.2894)", with the Wine version when running under Wine or Proton.</summary>
    private static string OperatingSystemName()
    {
        string name = RuntimeInformation.OSDescription;
        if (OperatingSystem.IsWindows())
        {
            try
            {
                using RegistryKey? key = Registry.LocalMachine.OpenSubKey(@"SOFTWARE\Microsoft\Windows NT\CurrentVersion");
                if (key is not null)
                {
                    int build = Environment.OSVersion.Version.Build;
                    string product = key.GetValue("ProductName") as string ?? "Windows";

                    // Windows 11 still calls itself "Windows 10" here; build 22000 is where 11 starts.
                    if (build >= 22000)
                        product = product.Replace("Windows 10", "Windows 11", StringComparison.Ordinal);
                    string release = key.GetValue("DisplayVersion") as string ?? string.Empty;
                    string revision = key.GetValue("UBR") is int ubr ? $".{ubr}" : string.Empty;
                    name = $"{product}{(release.Length > 0 ? " " + release : string.Empty)} (build {build}{revision})";
                }
            }
            catch (Exception ex) when (ex is System.Security.SecurityException or UnauthorizedAccessException or IOException)
            {
            }

            string? wine = WineVersion();
            if (wine is not null)
                name += $", Wine {wine}";
        }

        return $"{name}, {RuntimeInformation.OSArchitecture}";
    }

    private static string? WineVersion()
    {
        IntPtr ntdll = GetModuleHandleW("ntdll.dll");
        if (ntdll == IntPtr.Zero)
            return null;

        IntPtr getVersion = GetProcAddress(ntdll, "wine_get_version");
        if (getVersion == IntPtr.Zero)
            return null;

        var call = Marshal.GetDelegateForFunctionPointer<WineGetVersion>(getVersion);
        return Marshal.PtrToStringAnsi(call());
    }

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate IntPtr WineGetVersion();

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr GetModuleHandleW(string moduleName);

    [DllImport("kernel32.dll", CharSet = CharSet.Ansi, ExactSpelling = true)]
    private static extern IntPtr GetProcAddress(IntPtr module, string procName);
}
