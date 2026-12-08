#nullable enable
using System;
using System.Reflection;

namespace RSMods;

/// <summary>This GUI's own version, from its assembly: the one source for the window, the brand block and the update check.</summary>
internal static class AppVersion
{
    private static readonly Assembly Assembly = typeof(AppVersion).Assembly;

    public static Version Numeric => Assembly.GetName().Version ?? new Version(0, 0);

    /// <summary>"1.2.8.4-f3c7930f": the version and, when the build knows it, the short commit.</summary>
    public static string Display
    {
        get
        {
            string? info = Assembly.GetCustomAttribute<AssemblyInformationalVersionAttribute>()?.InformationalVersion;
            if (string.IsNullOrEmpty(info))
                return Numeric.ToString();

            int plus = info.IndexOf('+');
            if (plus < 0)
                return info;

            string sha = info[(plus + 1)..];
            return $"{info[..plus]}-{(sha.Length > 8 ? sha[..8] : sha)}";
        }
    }
}
