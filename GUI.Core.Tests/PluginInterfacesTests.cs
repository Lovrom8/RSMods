#nullable enable
using System.Text.RegularExpressions;
using RSMods.Core.Settings;

namespace RSMods.Core.Tests;

/// <summary>
/// A plugin's &lt;Id&gt;.requires.json names the interfaces it was given when its manifest was dumped. One this release
/// lacks keeps it from loading, in the game and in the configurator alike.
/// </summary>
public sealed partial class PluginInterfacesTests
{
    private static readonly IReadOnlyList<PluginInterface> Offered = [new("rsmods.mods", 1, 28), new("rsmods.hud", 1, 12)];

    private static string PluginFolder(TemporaryDirectory game, string id, string? requires)
    {
        string folder = Path.Combine(game.Path, "RSMods", "Plugins", id);
        Directory.CreateDirectory(folder);
        File.WriteAllText(Path.Combine(folder, $"{id}.dll"), "not really a DLL");
        File.WriteAllText(Path.Combine(folder, $"{id}.manifest.json"), $$"""
            [{ "key": "{{id}}Enabled", "ini": { "section": "Plugin.{{id}}", "name": "Enabled" }, "type": "Bool",
               "default": "off", "label": "{{id}}", "category": "Plugins", "mod": "{{id}}Mod" }]
            """);
        if (requires is not null)
            File.WriteAllText(PluginInterfaces.RequiresPath(folder, id), requires);
        return folder;
    }

    [Fact]
    public void AnInterfaceTheHostLacksIsMissing()
    {
        using var game = new TemporaryDirectory();
        string folder = PluginFolder(game, "DropPedal", """
            [{ "interface": "rsmods.mods", "version": 1 }, { "interface": "rsmods.hud", "version": 2 },
             { "interface": "rsmods.game", "version": 1 }]
            """);

        var missing = PluginInterfaces.Missing(folder, "DropPedal", Offered);

        Assert.Equal(["rsmods.hud v2", "rsmods.game v1"], missing.Select(m => m.ToString()));
    }

    [Fact]
    public void AnInterfaceWhoseTableIsTooSmallIsMissing()
    {
        using var game = new TemporaryDirectory();
        string folder = PluginFolder(game, "DropPedal", """
            [{ "interface": "rsmods.mods", "version": 1, "size": 28 }, { "interface": "rsmods.hud", "version": 1, "size": 16 }]
            """);

        var missing = PluginInterfaces.Missing(folder, "DropPedal", Offered);

        Assert.Equal(["a newer rsmods.hud v1"], missing.Select(m => m.ToString()));
    }

    [Theory]
    [InlineData(null)]
    [InlineData("""[{ "interface": "rsmods.mods", "version": 1 }]""")]
    [InlineData("""[{ "interface": "rsmods.mods", "version": 1, "size": 24 }]""")]
    [InlineData("""[{ "interface": "rsmods.game", "version": 1, "size": "big" }]""")]
    [InlineData("not json")]
    [InlineData("""{ "interface": "rsmods.game", "version": 1 }""")]
    [InlineData("""[{ "interface": "rsmods.game" }]""")]
    [InlineData("""[{ "interface": "rsmods.game", "version": -1 }]""")]
    [InlineData("""[{ "interface": "rsmods.game", "version": "2" }]""")]
    [InlineData("""[{ "interface": "rsmods.game", "version": null }]""")]
    [InlineData("""[{ "interface": "\ud800", "version": 2 }]""")]
    public void NothingIsMissingWithoutAReadableFileThatNamesSomethingNew(string? requires)
    {
        using var game = new TemporaryDirectory();
        string folder = PluginFolder(game, "DropPedal", requires);

        Assert.Empty(PluginInterfaces.Missing(folder, "DropPedal", Offered));
    }

    [Fact]
    public void TheCatalogMarksAPluginThatNeedsANewerRsMods()
    {
        using var game = new TemporaryDirectory();
        PluginFolder(game, "DropPedal", """[{ "interface": "rsmods.game", "version": 2 }]""");
        PluginFolder(game, "Metronome", """[{ "interface": "rsmods.mods", "version": 1 }]""");
        var ini = new IniManager(game.File("RSMods.ini"), fillDefaults: false);
        ini.Load();

        var plugins = PluginCatalog.List(game.Path, ini);

        Assert.Equal(["rsmods.game v2"], plugins.Single(p => p.Id == "DropPedal").MissingInterfaces.Select(m => m.ToString()));
        Assert.Empty(plugins.Single(p => p.Id == "Metronome").MissingInterfaces);
    }

    [Fact]
    public void ThePluginsSettingsAreLeftOutWithTheReason()
    {
        using var game = new TemporaryDirectory();
        PluginFolder(game, "DropPedal", """[{ "interface": "rsmods.game", "version": 2 }]""");
        File.WriteAllText(game.File("RSMods.ini"), "[Plugins]\nDropPedal=on\n");

        var manifest = new ManifestService("[]", game.Path);

        Assert.Null(manifest.Find("DropPedalEnabled"));
        string problem = Assert.Single(manifest.PluginProblems);
        Assert.Contains("DropPedal needs rsmods.game v2", problem);
    }

    // The DLL offers every interface DLL/Plugin/include declares, at the version it declares and the size AbiLayout.h
    // pins its table to.
    [Fact]
    public void OfferedMatchesTheDllsHeaders()
    {
        string include = Path.Combine(RepositoryRoot(), "DLL", "Plugin", "include");
        string layout = File.ReadAllText(Path.Combine(RepositoryRoot(), "DLL", "Plugin", "Tests", "AbiLayout.h"));
        var declared = new List<PluginInterface>();
        foreach (string header in Directory.EnumerateFiles(include, "RSMods*.h"))
        {
            string text = File.ReadAllText(header);
            foreach (Match name in InterfaceName().Matches(text))
            {
                string prefix = name.Groups["prefix"].Value;
                Match version = Regex.Match(text, $@"#define {prefix}_VERSION (?<version>\d+)");
                Assert.True(version.Success, $"{prefix}_INTERFACE in {Path.GetFileName(header)} has no {prefix}_VERSION");

                string table = InterfaceTable().Match(text).Groups["table"].Value;
                Match size = Regex.Match(layout, $@"sizeof\({table}\) == (?<size>\d+)");
                Assert.True(size.Success, $"AbiLayout.h doesn't pin the size of {table}");

                declared.Add(new PluginInterface(name.Groups["name"].Value, uint.Parse(version.Groups["version"].Value),
                    uint.Parse(size.Groups["size"].Value)));
            }
        }

        Assert.Equal(declared.OrderBy(i => i.Name), PluginInterfaces.Offered.OrderBy(i => i.Name));
    }

    [GeneratedRegex("#define (?<prefix>RS_[A-Z]+)_INTERFACE \"(?<name>[a-z.]+)\"")]
    private static partial Regex InterfaceName();

    [GeneratedRegex(@"^\} (?<table>RS[A-Za-z]+V\d+);", RegexOptions.Multiline)]
    private static partial Regex InterfaceTable();

    private static string RepositoryRoot()
    {
        var directory = new DirectoryInfo(AppContext.BaseDirectory);
        while (directory is not null && !File.Exists(Path.Combine(directory.FullName, "RSMods.sln")))
            directory = directory.Parent;

        Assert.True(directory is not null, $"Could not find RSMods.sln above {AppContext.BaseDirectory}");
        return directory!.FullName;
    }
}
