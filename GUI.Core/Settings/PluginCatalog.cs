#nullable enable
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text.RegularExpressions;
using RSMods.Core.Update;

namespace RSMods.Core.Settings;

/// <summary>A plugin installed as RSMods\Plugins\&lt;Id&gt;\&lt;Id&gt;.dll beside the game.</summary>
/// <param name="Version">The DLL's file version, or null when it has none.</param>
/// <param name="Author">The DLL's company name, or null when it has none.</param>
/// <param name="Verified">This exact build is one the RSMods team reviewed.</param>
/// <param name="Enabled">Switched on under [Plugins] in RSMods.ini, so the game loads it.</param>
public sealed record InstalledPlugin(string Id, string? Version, string? Author, string Sha256, bool Verified, bool Enabled)
{
    /// <summary>Interfaces the plugin needs that this release's DLL lacks, so the game won't load it.</summary>
    public IReadOnlyList<MissingInterface> MissingInterfaces { get; init; } = [];

    /// <summary>What this build was doing when Rocksmith stopped under it, so the game leaves it out; None otherwise.</summary>
    public PluginStage StoppedWhile { get; init; }

    /// <summary>The GitHub repo the DLL says its releases come from, as owner/name; null when it names none.</summary>
    public string? Repo { get; init; }

    /// <summary>Where the plugin's author takes questions and problem reports, or null when the DLL doesn't say.</summary>
    public string? HelpUrl => Repo is null ? null : $"https://github.com/{Repo}";
}

/// <summary>A reviewed plugin build, by the SHA-256 of its DLL.</summary>
public sealed record ReviewedBuild(string Id, string Sha256);

/// <summary>
/// The plugins in the game's RSMods\Plugins folder and their switches. The game loads only the ones switched on
/// (DLL/PluginLoader.cpp), so copying a DLL into the folder isn't enough.
/// </summary>
public static partial class PluginCatalog
{
    public const string IniSection = "[Plugins]";

    /// <summary>The builds reviewed for this release. Keep it in step with kReviewedBuilds in DLL/PluginLoader.cpp.</summary>
    public static readonly IReadOnlyList<ReviewedBuild> ReviewedBuilds = [];

    // The DLL's rule: an id names an ini key and a settings section, so it stays plain.
    [GeneratedRegex(@"\A[A-Za-z0-9_-]{1,64}\z")]
    internal static partial Regex PluginId();

    public static string PluginsFolder(string gameFolder) => Path.Combine(gameFolder, "RSMods", "Plugins");

    public static bool IsEnabled(IniManager ini, string id) => ini.TryGetString(IniSection, id, out var value) && value == "on";

    public static void SetEnabled(IniManager ini, string id, bool enabled) => ini.SetString(IniSection, id, enabled ? "on" : "off");

    public static string DllPath(string pluginsFolder, string id) => Path.Combine(pluginsFolder, id, $"{id}.dll");

    /// <summary>Every folder with a plain id holding &lt;Id&gt;.dll, in id order.</summary>
    public static IReadOnlyList<InstalledPlugin> List(string gameFolder, IniManager ini) => List(gameFolder, ini, ReviewedBuilds);

    /// <summary>As <see cref="List(string, IniManager)"/>, with the switches read from the game folder's RSMods.ini.</summary>
    public static IReadOnlyList<InstalledPlugin> List(string gameFolder)
    {
        var ini = new IniManager(Path.Combine(gameFolder, "RSMods.ini"), fillDefaults: false);
        ini.Load();
        return List(gameFolder, ini);
    }

    /// <summary>"DropPedal 1.2.0.0 by Cheesewizard, not verified, SHA-256 0123456789abcdef", for reports.</summary>
    public static string Describe(InstalledPlugin plugin)
    {
        string version = plugin.Version is null ? string.Empty : $" {plugin.Version}";
        string author = plugin.Author is null ? string.Empty : $" by {plugin.Author}";
        string verified = plugin.Verified ? "verified" : "not verified";
        string stopped = plugin.StoppedWhile == PluginStage.None
            ? string.Empty
            : $", left out because Rocksmith stopped while it was {PluginRunRecord.Describe(plugin.StoppedWhile)}";
        return $"{plugin.Id}{version}{author}, {verified}, SHA-256 {plugin.Sha256[..16]}{stopped}";
    }

    internal static IReadOnlyList<InstalledPlugin> List(string gameFolder, IniManager ini, IReadOnlyList<ReviewedBuild> reviewed)
    {
        string pluginsFolder = PluginsFolder(gameFolder);
        if (!Directory.Exists(pluginsFolder))
            return [];

        return Ids(pluginsFolder)
            .Select(id => Read(pluginsFolder, id, ini, reviewed))
            .OfType<InstalledPlugin>()
            .ToList();
    }

    /// <summary>The plugin in its folder under <paramref name="pluginsFolder"/>, or null without a readable DLL.</summary>
    internal static InstalledPlugin? Read(string pluginsFolder, string id, IniManager ini, IReadOnlyList<ReviewedBuild> reviewed)
    {
        string dll = DllPath(pluginsFolder, id);
        string? sha256 = Sha256(dll);
        if (sha256 == null)
            return null;

        var info = FileVersionInfo.GetVersionInfo(dll);
        bool verified = reviewed.Any(build => build.Id == id && string.Equals(build.Sha256, sha256, StringComparison.OrdinalIgnoreCase));
        return new InstalledPlugin(id, Version(info), Blank(info.CompanyName), sha256, verified, IsEnabled(ini, id))
        {
            MissingInterfaces = PluginInterfaces.Missing(Path.Combine(pluginsFolder, id), id),
            StoppedWhile = PluginRunRecord.StageOfCrash(pluginsFolder, id, sha256),
            Repo = InstalledBuild.DeclaredRelease(info.PrivateBuild)?.Repo,
        };
    }

    /// <summary>
    /// Deletes the plugin's folder, with anything the plugin saved there. The DLL goes first: Windows won't delete one
    /// the game has loaded, and the plugin is then still whole.
    /// </summary>
    public static void Remove(string gameFolder, string id)
    {
        string pluginsFolder = PluginsFolder(gameFolder);
        File.Delete(DllPath(pluginsFolder, id));
        Directory.Delete(Path.Combine(pluginsFolder, id), recursive: true);
        PluginRunRecord.Forget(gameFolder, id);
    }

    internal static IEnumerable<string> Ids(string pluginsFolder) =>
        Directory.EnumerateDirectories(pluginsFolder)
            .Select(Path.GetFileName)
            .OfType<string>()
            .Where(id => PluginId().IsMatch(id))
            .Order(StringComparer.Ordinal);

    // Null when the DLL is missing or can't be read.
    private static string? Sha256(string path)
    {
        try
        {
            using var stream = File.OpenRead(path);
            return Convert.ToHexStringLower(SHA256.HashData(stream));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return null;
        }
    }

    // The DLL logs the same four parts.
    private static string? Version(FileVersionInfo info)
    {
        bool hasVersion = info.FileMajorPart != 0 || info.FileMinorPart != 0 || info.FileBuildPart != 0 || info.FilePrivatePart != 0;
        return hasVersion ? $"{info.FileMajorPart}.{info.FileMinorPart}.{info.FileBuildPart}.{info.FilePrivatePart}" : null;
    }

    private static string? Blank(string? text) => string.IsNullOrWhiteSpace(text) ? null : text.Trim();
}
