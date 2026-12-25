#nullable enable
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;

namespace RSMods.Core.Settings;

/// <summary>
/// An interface of the plugin ABI at one major version, such as rsmods.hud v1. Size is its table's size in bytes, which
/// grows as functions are appended: what the DLL offers, or the least a plugin needs, 0 when any will do.
/// </summary>
public sealed record PluginInterface(string Name, uint Version, uint Size = 0)
{
    public override string ToString() => $"{Name} v{Version}";
}

/// <summary>An interface a plugin needs that this release lacks: the major itself, or just a newer table of it.</summary>
public sealed record MissingInterface(PluginInterface Needed, bool OnlyTooOld)
{
    public override string ToString() => OnlyTooOld ? $"a newer {Needed}" : Needed.ToString();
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
        new("rsmods.mods", 1, 32),
        new("rsmods.settings", 1, 24),
        new("rsmods.commands", 1, 16),
        new("rsmods.hud", 1, 12),
        new("rsmods.audio", 1, 28),
        new("rsmods.imgui", 1, 40),
        new("rsmods.game", 1, 20),
        new("rsmods.detection", 1, 24),
        new("rsmods.patch", 1, 16),
        new("rsmods.hooks", 1, 16),
        new("rsmods.playback", 1, 28),
        new("rsmods.notes", 1, 12),
        new("rsmods.objects", 1, 20),
        new("rsmods.screen", 1, 12),
        new("rsmods.memory", 1, 20),
        new("rsmods.features", 1, 16),
        new("rsmods.chart", 1, 40),
        new("rsmods.shared", 1, 16),
        new("rsmods.draw", 1, 16),
        new("rsmods.devices", 1, 12),
    ];

    public static string RequiresPath(string pluginFolder, string id) => Path.Combine(pluginFolder, $"{id}.requires.json");

    /// <summary>
    /// What the plugin needs that this release lacks. Empty without the file, or when it can't be read, as in the DLL:
    /// the plugin's own RSModsPluginMain still refuses then.
    /// </summary>
    public static IReadOnlyList<MissingInterface> Missing(string pluginFolder, string id) => Missing(pluginFolder, id, Offered);

    internal static IReadOnlyList<MissingInterface> Missing(string pluginFolder, string id, IReadOnlyList<PluginInterface> offered)
    {
        var missing = new List<MissingInterface>();
        foreach (PluginInterface needed in Read(RequiresPath(pluginFolder, id)))
        {
            var match = offered.FirstOrDefault(o => o.Name == needed.Name && o.Version == needed.Version);
            if (match is null || match.Size < needed.Size)
                missing.Add(new MissingInterface(needed, OnlyTooOld: match is not null));
        }
        return missing;
    }

    // Empty when the file is missing or isn't a list of { "interface", "version" } entries, each with an optional "size".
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
        // InvalidOperationException is a name with an escape that isn't text, such as an unpaired surrogate.
        catch (Exception ex) when (ex is JsonException or InvalidOperationException or IOException or UnauthorizedAccessException)
        {
            return [];
        }
    }

    private static PluginInterface? Entry(JsonElement entry)
    {
        bool isObject = entry.ValueKind == JsonValueKind.Object;
        bool hasName = isObject && entry.TryGetProperty("interface", out var name) && name.ValueKind == JsonValueKind.String;
        bool hasVersion = isObject && entry.TryGetProperty("version", out var version) && IsUInt32(version);
        if (!hasName || !hasVersion)
            return null;

        bool sized = entry.TryGetProperty("size", out var size);
        if (sized && !IsUInt32(size))
            return null;

        return new PluginInterface(
            entry.GetProperty("interface").GetString()!, entry.GetProperty("version").GetUInt32(), sized ? size.GetUInt32() : 0);
    }

    // TryGetUInt32 throws for anything but a number.
    private static bool IsUInt32(JsonElement value) => value.ValueKind == JsonValueKind.Number && value.TryGetUInt32(out _);
}
