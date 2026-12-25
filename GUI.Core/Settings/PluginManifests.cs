#nullable enable
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;

namespace RSMods.Core.Settings;

/// <summary>
/// The settings of the plugins the player switched on, read from the &lt;Id&gt;.manifest.json each plugin ships beside
/// its DLL in RSMods\Plugins\&lt;Id&gt;, which the DLL's DumpPluginManifest writes. A fragment is taken whole or not at
/// all, as the DLL takes a plugin's settings.
/// </summary>
public static class PluginManifests
{
    public sealed record Result(IReadOnlyList<SettingDescriptor> Settings, IReadOnlyList<string> Problems);

    /// <summary>
    /// Reads the fragments of the plugins switched on under [Plugins] in RSMods.ini, in id order. A fragment that is
    /// missing, unreadable, names an editor other than its own setup program, or repeats a key or a mod id already taken
    /// is left out and listed in Problems. A setup program (<c>exe:Setup.exe</c>) is started from the plugin's own folder.
    /// </summary>
    public static Result Load(string gameFolder, IEnumerable<SettingDescriptor> core)
    {
        string pluginsFolder = PluginCatalog.PluginsFolder(gameFolder);
        if (!Directory.Exists(pluginsFolder))
            return new Result([], []);

        var ini = new IniManager(Path.Combine(gameFolder, "RSMods.ini"), fillDefaults: false);
        ini.Load();

        var known = core.ToList();
        var taken = new HashSet<string>(known.Select(d => d.Key), StringComparer.OrdinalIgnoreCase);
        var takenMods = new HashSet<string>(known.Select(d => d.Mod).OfType<string>(), StringComparer.Ordinal);
        var settings = new List<SettingDescriptor>();
        var problems = new List<string>();
        foreach (string id in SwitchedOn(pluginsFolder, ini))
        {
            // The game skips such a plugin, so its settings would do nothing.
            var missing = PluginInterfaces.Missing(Path.Combine(pluginsFolder, id), id);
            if (missing.Count > 0)
            {
                problems.Add($"{id} needs {string.Join(", ", missing)}, which this RSMods doesn't have, so the game won't load it. Update RSMods to use it.");
                continue;
            }

            string fragmentPath = Path.Combine(pluginsFolder, id, $"{id}.manifest.json");
            string? problem = Read(fragmentPath, id, taken, takenMods, out var fragment);
            if (problem != null)
            {
                problems.Add(problem);
                continue;
            }

            string pluginFolder = Path.Combine(pluginsFolder, id);
            settings.AddRange(fragment.Select(d => d with
            {
                PluginId = id,
                SetupFolder = d.Editor is null ? null : pluginFolder,
            }));
            taken.UnionWith(fragment.Select(d => d.Key));
            takenMods.UnionWith(fragment.Select(d => d.Mod).OfType<string>());
        }

        return new Result(settings, problems);
    }

    private static IEnumerable<string> SwitchedOn(string pluginsFolder, IniManager ini) =>
        PluginCatalog.Ids(pluginsFolder).Where(id => PluginCatalog.IsEnabled(ini, id));

    // Null when the fragment can be used; otherwise why not.
    private static string? Read(string path, string id, HashSet<string> taken, HashSet<string> takenMods, out List<SettingDescriptor> fragment)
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

        if (fragment.Any(d => d is not { Key.Length: > 0 }))
            return $"{id}.manifest.json has a setting without a key.";

        var unfinished = fragment.FirstOrDefault(d => !IsComplete(d));
        if (unfinished != null)
            return $"{id}'s setting {unfinished.Key} is missing a value it needs, so its settings are left out.";

        // The configurator's own editors are for its built-in mods; a plugin brings its own program instead.
        var withEditor = fragment.FirstOrDefault(d => !string.IsNullOrEmpty(d.EditedBy)
            || (!string.IsNullOrEmpty(d.Editor) && SetupApp.Resolve(d.Editor, ".") is null));
        if (withEditor != null)
            return $"{id}'s setting {withEditor.Key} names an editor other than its own setup program, which plugins can't.";

        var repeated = fragment.Select(d => d.Key)
            .GroupBy(key => key, StringComparer.OrdinalIgnoreCase)
            .FirstOrDefault(keys => keys.Count() > 1 || taken.Contains(keys.Key));
        if (repeated != null)
            return $"{id}'s setting {repeated.Key} is already declared, so its settings are left out.";

        // The game refuses the second mod with an id; here its settings would show on the other mod's card, as if they were its own.
        string? repeatedMod = fragment.Select(d => d.Mod).OfType<string>().FirstOrDefault(takenMods.Contains);
        if (repeatedMod != null)
            return $"{id}'s mod {repeatedMod} has the id of a mod that is already there, so its settings are left out.";

        return null;
    }

    // The parser leaves a missing or null value null, whatever the property's type says. The game refuses the same ones.
    private static bool IsComplete(SettingDescriptor setting)
    {
        bool described = setting is { Default: not null, Label: not null };
        bool stored = HasLocation(setting.Ini) && (setting.MigratesFrom is null || HasLocation(setting.MigratesFrom));
        bool conditionNamed = setting.VisibleWhen is null or { Key: not null, ExpectedValue: not null };
        bool choicesNamed = setting.Choices?.All(choice => choice is not null) ?? true;
        bool valuesNamed = setting.ValueLabels?.All(value => value is { Label: not null }) ?? true;

        return described && stored && conditionNamed && choicesNamed && valuesNamed;
    }

    private static bool HasLocation(IniLocation? location) => location is { Section: not null, Name: not null };
}
