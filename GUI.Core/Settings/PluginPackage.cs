#nullable enable
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;

namespace RSMods.Core.Settings;

/// <summary>Why a package can't be installed, worded for the player.</summary>
public sealed class PluginPackageException(string message, Exception? innerException = null) : Exception(message, innerException);

/// <summary>
/// A plugin as one file to share. A .rsmod is a zip of the plugin's folder: &lt;Id&gt;\&lt;Id&gt;.dll and whatever belongs
/// beside it. A mod site that wants a .zip gets the same file under that name, or the .rsmod inside one. Opening a
/// package unpacks it to a staging folder the game never loads from, so the player sees what it is before
/// <see cref="Install"/> puts it in place.
/// </summary>
public sealed class PluginPackage : IDisposable
{
    private const string Extension = ".rsmod";

    public static readonly IReadOnlyList<string> FilePatterns = [$"*{Extension}", "*.zip"];

    // None is a plain id, so the game and the Plugins page never take them for a plugin.
    private const string StagingName = ".staging";
    private const string ReplacedName = ".replaced";
    private const string WrappedName = ".wrapped";

    private readonly string _pluginsFolder;
    private readonly string _staging;

    private PluginPackage(string pluginsFolder, string staging, InstalledPlugin plugin, InstalledPlugin? installed)
    {
        _pluginsFolder = pluginsFolder;
        _staging = staging;
        Plugin = plugin;
        Installed = installed;
    }

    /// <summary>The plugin in the package.</summary>
    public InstalledPlugin Plugin { get; }

    /// <summary>The build of it installed now, which <see cref="Install"/> replaces; null for a new plugin.</summary>
    public InstalledPlugin? Installed { get; }

    /// <summary>
    /// The plugin's switch is already on, so the game would load this build without asking, and it is an unreviewed
    /// build the player hasn't agreed to.
    /// </summary>
    public bool NeedsConsent => Plugin.Enabled && !Plugin.Verified && Installed?.Sha256 != Plugin.Sha256;

    /// <summary>The file's name could be a package's. Only opening it shows whether it is one.</summary>
    public static bool HasPackageName(string path) =>
        FilePatterns.Contains($"*{Path.GetExtension(path)}", StringComparer.OrdinalIgnoreCase);

    /// <summary>Unpacks and checks a package without touching the installed plugins.</summary>
    /// <param name="expectedId">The plugin the package has to hold, or null for any.</param>
    /// <exception cref="PluginPackageException">The file isn't a plugin this RSMods can load.</exception>
    public static PluginPackage Open(string path, string gameFolder, IniManager ini, string? expectedId = null) =>
        Open(path, gameFolder, ini, PluginCatalog.ReviewedBuilds, expectedId);

    internal static PluginPackage Open(
        string path, string gameFolder, IniManager ini, IReadOnlyList<ReviewedBuild> reviewed, string? expectedId = null)
    {
        string pluginsFolder = PluginCatalog.PluginsFolder(gameFolder);
        string staging = Path.Combine(pluginsFolder, StagingName);
        DeleteStaging(staging);

        try
        {
            string id = Unpack(path, staging);
            if (expectedId is not null && expectedId != id)
                throw new PluginPackageException($"The update for {expectedId} holds another plugin, {id}, so it wasn't installed.");
            CheckDll(PluginCatalog.DllPath(staging, id), id);

            InstalledPlugin plugin = PluginCatalog.Read(staging, id, ini, reviewed)
                ?? throw new PluginPackageException($"{id}.dll can't be read.");
            if (plugin.MissingInterfaces.Count > 0)
                throw new PluginPackageException($"{id} needs {string.Join(", ", plugin.MissingInterfaces)}, which this RSMods doesn't have. Update RSMods first.");

            return new PluginPackage(pluginsFolder, staging, plugin, PluginCatalog.Read(pluginsFolder, id, ini, reviewed));
        }
        catch
        {
            DeleteStaging(staging);
            throw;
        }
    }

    /// <summary>
    /// Puts the plugin in RSMods\Plugins. Over an installed build, files the package doesn't hold are kept, since a
    /// plugin saves its own data in its folder. If it fails, the installed build is left as it was.
    /// </summary>
    public void Install()
    {
        string staged = Path.Combine(_staging, Plugin.Id);
        string target = Path.Combine(_pluginsFolder, Plugin.Id);
        if (!Directory.Exists(target))
        {
            Directory.Move(staged, target);
            return;
        }

        KeepSavedFiles(target, staged);

        string replaced = Path.Combine(_staging, ReplacedName);
        Directory.Move(target, replaced);
        try
        {
            Directory.Move(staged, target);
        }
        catch
        {
            Directory.Move(replaced, target);
            throw;
        }
    }

    public void Dispose() => DeleteStaging(_staging);

    // Returns the plugin's id: the name of the one folder everything in the package is under.
    private static string Unpack(string path, string staging)
    {
        try
        {
            using ZipArchive archive = ZipFile.OpenRead(path);
            ZipArchiveEntry? wrapped = WrappedPackage(Files(archive));
            if (wrapped is null)
                return UnpackPlugin(archive, staging);

            string package = Path.Combine(staging, WrappedName);
            Directory.CreateDirectory(staging);
            wrapped.ExtractToFile(package, overwrite: true);

            using ZipArchive inner = ZipFile.OpenRead(package);
            return UnpackPlugin(inner, staging);
        }
        // ArgumentException is a file name with a character no path can have.
        catch (Exception ex) when (ex is InvalidDataException or ArgumentException)
        {
            throw new PluginPackageException("This isn't an RSMods plugin package, or the file is damaged. Try downloading it again.", ex);
        }
    }

    private static List<ZipArchiveEntry> Files(ZipArchive archive) => archive.Entries.Where(entry => !IsFolder(entry)).ToList();

    // The .rsmod in a zip made to share it, whatever else is beside it, such as a readme. Null when the zip is a plugin itself.
    private static ZipArchiveEntry? WrappedPackage(IReadOnlyList<ZipArchiveEntry> files)
    {
        if (files.Any(IsPluginDll))
            return null;

        var packages = files.Where(file => file.Name.EndsWith(Extension, StringComparison.OrdinalIgnoreCase)).ToList();
        if (packages.Count > 1)
            throw new PluginPackageException($"This file holds {packages.Count} plugins. Unzip it and install the {Extension} files one at a time.");

        return packages.SingleOrDefault();
    }

    private static bool IsPluginDll(ZipArchiveEntry file)
    {
        string[] parts = RelativePath(file).Split('/');
        return parts.Length == 2 && string.Equals(parts[1], $"{parts[0]}.dll", StringComparison.OrdinalIgnoreCase);
    }

    private static string UnpackPlugin(ZipArchive archive, string staging)
    {
        List<ZipArchiveEntry> files = Files(archive);
        string id = SingleFolder(files);

        string root = Path.GetFullPath(Path.Combine(staging, id)) + Path.DirectorySeparatorChar;
        foreach (ZipArchiveEntry file in files)
            Extract(file, staging, root);

        return id;
    }

    private static string SingleFolder(IReadOnlyList<ZipArchiveEntry> files)
    {
        var folders = files.Select(file => RelativePath(file).Split('/')[0]).Distinct(StringComparer.Ordinal).ToList();
        bool isPlugin = folders.Count == 1 && PluginCatalog.PluginId().IsMatch(folders[0]);
        if (!isPlugin)
            throw new PluginPackageException("This package isn't laid out as a plugin: everything in it has to be in one folder named after the plugin.");

        return folders[0];
    }

    private static void Extract(ZipArchiveEntry file, string staging, string root)
    {
        // The names come from the package, so one with ".." in it mustn't write outside the plugin's folder.
        string target = Path.GetFullPath(Path.Combine(staging, RelativePath(file)));
        if (!target.StartsWith(root, StringComparison.OrdinalIgnoreCase))
            throw new PluginPackageException($"This package was rejected: it tries to write outside its own folder ({file.FullName}).");

        Directory.CreateDirectory(Path.GetDirectoryName(target)!);
        file.ExtractToFile(target, overwrite: true);
    }

    // Older Windows tools write backslashes into zips.
    private static string RelativePath(ZipArchiveEntry entry) => entry.FullName.Replace('\\', '/');

    private static bool IsFolder(ZipArchiveEntry entry) => RelativePath(entry).EndsWith('/');

    private static void CheckDll(string dll, string id)
    {
        if (!File.Exists(dll))
            throw new PluginPackageException($"This package has no {id}.dll in its {id} folder.");

        if (!Is32BitDll(dll))
            throw new PluginPackageException($"{id}.dll isn't a 32-bit Windows DLL, so Rocksmith can't load it.");
    }

    private static bool Is32BitDll(string path)
    {
        try
        {
            using var reader = new PEReader(File.OpenRead(path));
            return reader.PEHeaders is { IsDll: true, CoffHeader.Machine: Machine.I386 };
        }
        catch (BadImageFormatException)
        {
            return false;
        }
    }

    private void KeepSavedFiles(string installed, string staged)
    {
        // These describe the old DLL, so they go with it even when the new build ships none.
        string[] describesOldDll = [$"{Plugin.Id}.manifest.json", $"{Plugin.Id}.requires.json"];

        foreach (string file in Directory.EnumerateFiles(installed, "*", SearchOption.AllDirectories))
        {
            string relative = Path.GetRelativePath(installed, file);
            string kept = Path.Combine(staged, relative);
            if (File.Exists(kept) || describesOldDll.Contains(relative, StringComparer.OrdinalIgnoreCase))
                continue;

            Directory.CreateDirectory(Path.GetDirectoryName(kept)!);
            File.Copy(file, kept);
        }
    }

    // What can't be deleted now, such as a replaced DLL the game still has loaded, goes the next time a package is opened.
    private static void DeleteStaging(string staging)
    {
        try
        {
            if (Directory.Exists(staging))
                Directory.Delete(staging, recursive: true);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
        }
    }
}
