#nullable enable
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;

namespace RSMods.Core.Settings;

/// <summary>An interface of the plugin ABI at one major version, such as rsmods.hud v1.</summary>
public sealed record PluginInterface(string Name, uint Version)
{
    public override string ToString() => $"{Name} v{Version}";
}

/// <summary>
/// The interfaces this release's DLL offers plugins, and the ones a plugin needs: &lt;Id&gt;.requires.json, which
/// DumpPluginManifest writes beside the plugin's manifest fragment. The DLL skips a plugin that needs one it lacks
/// (DLL/PluginLoader.cpp), so the configurator says so before the game starts.
/// </summary>
public static class PluginInterfaces
{
    /// <summary>What this release's DLL offers. A test keeps it in step with the headers in DLL/Plugin/include.</summary>
    public static readonly IReadOnlyList<PluginInterface> Offered =
    [
        new("rsmods.mods", 1),
        new("rsmods.settings", 1),
        new("rsmods.commands", 1),
        new("rsmods.hud", 1),
        new("rsmods.audio", 1),
        new("rsmods.imgui", 1),
        new("rsmods.game", 1),
        new("rsmods.detection", 1),
        new("rsmods.patch", 1),
        new("rsmods.hooks", 1),
        new("rsmods.playback", 1),
        new("rsmods.notes", 1),
        new("rsmods.objects", 1),
        new("rsmods.screen", 1),
    ];

    public static string RequiresPath(string pluginFolder, string id) => Path.Combine(pluginFolder, $"{id}.requires.json");

    /// <summary>
    /// What the plugin needs that this release lacks. Empty without the file, or when it can't be read, as in the DLL:
    /// the plugin's own RSModsPluginMain still refuses then.
    /// </summary>
    public static IReadOnlyList<PluginInterface> Missing(string pluginFolder, string id) => Missing(pluginFolder, id, Offered);

    internal static IReadOnlyList<PluginInterface> Missing(string pluginFolder, string id, IReadOnlyList<PluginInterface> offered)
    {
        var required = Read(RequiresPath(pluginFolder, id));
        return required.Where(needed => !offered.Contains(needed)).ToList();
    }

    // Empty when the file is missing or isn't a list of { "interface", "version" } entries.
    private static IReadOnlyList<PluginInterface> Read(string path)
    {
        if (!File.Exists(path))
            return [];

        try
        {
            using var document = JsonDocument.Parse(File.ReadAllText(path));
            if (document.RootElement.ValueKind != JsonValueKind.Array)
                return [];

            var required = new List<PluginInterface>();
            foreach (JsonElement entry in document.RootElement.EnumerateArray())
            {
                var parsed = Entry(entry);
                if (parsed is null)
                    return [];

                required.Add(parsed);
            }
            return required;
        }
        catch (Exception ex) when (ex is JsonException or IOException or UnauthorizedAccessException)
        {
            return [];
        }
    }

    private static PluginInterface? Entry(JsonElement entry)
    {
        bool isObject = entry.ValueKind == JsonValueKind.Object;
        bool hasName = isObject && entry.TryGetProperty("interface", out var name) && name.ValueKind == JsonValueKind.String;
        bool hasVersion = isObject && entry.TryGetProperty("version", out var version) && version.TryGetUInt32(out _);
        if (!hasName || !hasVersion)
            return null;

        return new PluginInterface(entry.GetProperty("interface").GetString()!, entry.GetProperty("version").GetUInt32());
    }
}
