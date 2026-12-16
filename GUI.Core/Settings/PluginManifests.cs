#nullable enable
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Text.RegularExpressions;

namespace RSMods.Core.Settings;

/// <summary>
/// The settings of the plugins the player switched on, read from the &lt;Id&gt;.manifest.json each plugin ships beside
/// its DLL in RSMods\Plugins\&lt;Id&gt;, which the DLL's DumpPluginManifest writes. A fragment is taken whole or not at
/// all, as the DLL takes a plugin's settings.
/// </summary>
public static partial class PluginManifests
{
    public sealed record Result(IReadOnlyList<SettingDescriptor> Settings, IReadOnlyList<string> Problems);

    // The DLL's rule: an id names an ini key and a settings section, so it stays plain.
    [GeneratedRegex("^[A-Za-z0-9_-]{1,64}$")]
    private static partial Regex PluginId();

    /// <summary>
    /// Reads the fragments of the plugins switched on under [Plugins] in RSMods.ini, in id order. A fragment that is
    /// missing, unreadable, names an editor, or repeats a key already taken is left out and listed in Problems.
    /// </summary>
    public static Result Load(string gameFolder, IEnumerable<SettingDescriptor> core)
    {
        string pluginsFolder = Path.Combine(gameFolder, "RSMods", "Plugins");
        if (!Directory.Exists(pluginsFolder))
            return new Result([], []);

        var ini = new IniManager(Path.Combine(gameFolder, "RSMods.ini"), fillDefaults: false);
        ini.Load();

        var taken = new HashSet<string>(core.Select(d => d.Key), StringComparer.OrdinalIgnoreCase);
        var settings = new List<SettingDescriptor>();
        var problems = new List<string>();
        foreach (string id in SwitchedOn(pluginsFolder, ini))
        {
            string fragmentPath = Path.Combine(pluginsFolder, id, $"{id}.manifest.json");
            string? problem = Read(fragmentPath, id, taken, out var fragment);
            if (problem != null)
            {
                problems.Add(problem);
                continue;
            }

            settings.AddRange(fragment);
            taken.UnionWith(fragment.Select(d => d.Key));
        }

        return new Result(settings, problems);
    }

    private static IEnumerable<string> SwitchedOn(string pluginsFolder, IniManager ini) =>
        Directory.EnumerateDirectories(pluginsFolder)
            .Select(Path.GetFileName)
            .OfType<string>()
            .Where(id => PluginId().IsMatch(id))
            .Where(id => ini.TryGetString("[Plugins]", id, out var value) && value == "on")
            .Order(StringComparer.Ordinal);

    // Null when the fragment can be used; otherwise why not.
    private static string? Read(string path, string id, HashSet<string> taken, out List<SettingDescriptor> fragment)
    {
        fragment = [];
        if (!File.Exists(path))
            return $"{id} has no {id}.manifest.json, so its settings can't be shown.";

        try
        {
            fragment = JsonSerializer.Deserialize<List<SettingDescriptor>>(File.ReadAllText(path), ManifestService.JsonOptions) ?? [];
        }
        catch (Exception ex) when (ex is JsonException or IOException or UnauthorizedAccessException)
        {
            return $"{id}.manifest.json can't be read: {ex.Message}";
        }

        bool complete = fragment.All(d => d is { Key.Length: > 0, Ini: not null });
        if (!complete)
            return $"{id}.manifest.json has a setting without a key or an ini location.";

        var withEditor = fragment.FirstOrDefault(d => !string.IsNullOrEmpty(d.Editor) || !string.IsNullOrEmpty(d.EditedBy));
        if (withEditor != null)
            return $"{id}'s setting {withEditor.Key} names an editor, which plugins can't.";

        var repeated = fragment.Select(d => d.Key)
            .GroupBy(key => key, StringComparer.OrdinalIgnoreCase)
            .FirstOrDefault(keys => keys.Count() > 1 || taken.Contains(keys.Key));
        if (repeated != null)
            return $"{id}'s setting {repeated.Key} is already declared, so its settings are left out.";

        return null;
    }
}
