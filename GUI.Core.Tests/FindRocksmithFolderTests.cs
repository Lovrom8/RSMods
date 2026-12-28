using RSMods.Util;

namespace RSMods.Core.Tests;

/// <summary>Finding the game from Steam's folder, the registry's folders and the other Steam libraries.</summary>
public sealed class FindRocksmithFolderTests : IDisposable
{
    private readonly TemporaryDirectory _folder = new();
    private readonly string _steam;
    private readonly string _library;

    public FindRocksmithFolderTests()
    {
        _steam = _folder.File("Steam");
        _library = _folder.File("Library");
        Directory.CreateDirectory(Path.Combine(_steam, "steamapps"));
        Directory.CreateDirectory(Path.Combine(_library, "steamapps"));
    }

    public void Dispose() => _folder.Dispose();

    [Fact]
    public void FindsTheGameInAnotherSteamLibrary()
    {
        string game = AddGame(GameFolder(_library));
        ListLibrary();

        Assert.Equal(game, GenUtil.FindRSFolder(_steam, []));
    }

    [Fact]
    public void LeftoverDefaultFolderDoesNotEndTheSearch()
    {
        Directory.CreateDirectory(GameFolder(_steam));
        string game = AddGame(GameFolder(_library));
        ListLibrary();

        Assert.Equal(game, GenUtil.FindRSFolder(_steam, []));
    }

    [Fact]
    public void OutdatedRegistryFolderDoesNotEndTheSearch()
    {
        string game = AddGame(GameFolder(_library));
        ListLibrary();

        Assert.Equal(game, GenUtil.FindRSFolder(_steam, [_folder.File("Removed")]));
    }

    [Fact]
    public void SteamsOwnFolderComesFirst()
    {
        string game = AddGame(GameFolder(_steam));
        string registered = AddGame(_folder.File("Registered"));

        Assert.Equal(game, GenUtil.FindRSFolder(_steam, [registered]));
    }

    [Fact]
    public void NoInstallIsEmpty()
    {
        Assert.Equal(string.Empty, GenUtil.FindRSFolder(_steam, []));
    }

    private static string GameFolder(string library) => Path.Combine(library, "steamapps", "common", "Rocksmith2014");

    // The .exe, or on macOS RS Re-ARMed's app, as GenUtil.IsRSFolder looks for it.
    private static string AddGame(string folder)
    {
        Directory.CreateDirectory(folder);
        File.WriteAllText(Path.Combine(folder, "cache.psarc"), string.Empty);
        if (OperatingSystem.IsWindows())
            File.WriteAllText(Path.Combine(folder, "Rocksmith2014.exe"), string.Empty);
        else
            Directory.CreateDirectory(Path.Combine(folder, "Rocksmith2014.app"));

        return folder;
    }

    // libraryfolders.vdf as current Steam writes it, and the library's record that the game is installed.
    private void ListLibrary()
    {
        File.WriteAllText(Path.Combine(_library, "steamapps", "appmanifest_221680.acf"), string.Empty);
        File.WriteAllLines(Path.Combine(_steam, "steamapps", "libraryfolders.vdf"),
        [
            "\"libraryfolders\"",
            "{",
            "\t\"1\"",
            "\t{",
            $"\t\t\"path\"\t\t\"{_library.Replace(@"\", @"\\")}\"",
            "\t}",
            "}"
        ]);
    }
}
