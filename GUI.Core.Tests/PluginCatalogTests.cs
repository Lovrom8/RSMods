#nullable enable
using System.Security.Cryptography;
using System.Text;
using RSMods.Core.Settings;

namespace RSMods.Core.Tests;

/// <summary>What the Plugins page lists, and the switch the DLL reads before it loads a plugin.</summary>
public sealed class PluginCatalogTests
{
    private static string AddPlugin(TemporaryDirectory game, string id, string contents = "not really a DLL")
    {
        string folder = Path.Combine(PluginCatalog.PluginsFolder(game.Path), id);
        Directory.CreateDirectory(folder);
        string dll = Path.Combine(folder, $"{id}.dll");
        File.WriteAllText(dll, contents);
        return dll;
    }

    private static IniManager LoadIni(TemporaryDirectory game, string text = "")
    {
        File.WriteAllText(game.File("RSMods.ini"), text);
        var ini = new IniManager(game.File("RSMods.ini"), fillDefaults: false);
        ini.Load();
        return ini;
    }

    private static string HashOf(string text) => Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(text)));

    [Fact]
    public void ListsEachFolderWithItsDllInIdOrder()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "Zeta");
        AddPlugin(game, "DropPedal");
        AddPlugin(game, "Not an id");
        Directory.CreateDirectory(Path.Combine(PluginCatalog.PluginsFolder(game.Path), "NoDll"));

        var plugins = PluginCatalog.List(game.Path, LoadIni(game));

        Assert.Equal(["DropPedal", "Zeta"], plugins.Select(p => p.Id));
    }

    [Fact]
    public void WithoutAPluginsFolderThereIsNothingToList()
    {
        using var game = new TemporaryDirectory();

        Assert.Empty(PluginCatalog.List(game.Path, LoadIni(game)));
    }

    [Fact]
    public void HelpIsAtTheRepoTheDllNames()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "DropPedal");
        InstalledPlugin plugin = Assert.Single(PluginCatalog.List(game.Path, LoadIni(game)));

        Assert.Null(plugin.HelpUrl);
        Assert.Equal("https://github.com/Cheesewizard/DropPedal", (plugin with { Repo = "Cheesewizard/DropPedal" }).HelpUrl);
    }

    [Fact]
    public void OnlyOnSwitchesAPluginOn()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "Alpha");
        AddPlugin(game, "Beta");
        AddPlugin(game, "Gamma");

        var plugins = PluginCatalog.List(game.Path, LoadIni(game, "[Plugins]\nAlpha=on\nBeta=On\n"));

        Assert.Equal([true, false, false], plugins.Select(p => p.Enabled));
    }

    [Fact]
    public void AReviewedBuildIsVerifiedByItsExactHash()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "Reviewed", "reviewed build");
        AddPlugin(game, "Changed", "changed build");
        AddPlugin(game, "Renamed", "reviewed build");
        ReviewedBuild[] reviewed =
        [
            new("Reviewed", HashOf("reviewed build").ToUpperInvariant()),
            new("Changed", HashOf("the build that was reviewed")),
        ];

        var plugins = PluginCatalog.List(game.Path, LoadIni(game), reviewed).ToDictionary(p => p.Id);

        Assert.True(plugins["Reviewed"].Verified);
        Assert.False(plugins["Changed"].Verified);
        Assert.False(plugins["Renamed"].Verified);
        Assert.Equal(HashOf("changed build"), plugins["Changed"].Sha256);
    }

    [Fact]
    public void ADllWithoutVersionInformationHasNoVersionOrAuthor()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "Plain");

        var plugin = Assert.Single(PluginCatalog.List(game.Path, LoadIni(game)));

        Assert.Null(plugin.Version);
        Assert.Null(plugin.Author);
    }

    [Fact]
    public void TheSwitchIsSavedWhereTheDllAndTheManifestLookForIt()
    {
        using var game = new TemporaryDirectory();
        AddPlugin(game, "DropPedal");
        var ini = LoadIni(game, "[Toggle Switches]\nCoreEnabled=off\n");

        PluginCatalog.SetEnabled(ini, "DropPedal", true);
        ini.Save();

        string saved = File.ReadAllText(game.File("RSMods.ini"));
        Assert.Contains("[Plugins]", saved);
        Assert.Contains("DropPedal=on", saved);
        Assert.Contains("CoreEnabled=off", saved);
        Assert.True(Assert.Single(PluginCatalog.List(game.Path, LoadIni(game, saved))).Enabled);

        PluginCatalog.SetEnabled(ini, "DropPedal", false);
        ini.Save();
        Assert.Contains("DropPedal=off", File.ReadAllText(game.File("RSMods.ini")));
    }
}
