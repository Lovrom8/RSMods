using System.IO;
using RS2014_Mod_Installer.Core;
using Xunit;

namespace RS2014_Mod_Installer.Tests;

public sealed class RocksmithInstallFoldersTests
{
    [Fact]
    public void ParseLibraryFolders_CurrentNestedFormat_ReadsEveryPath()
    {
        string[] vdf =
        [
            "\"libraryfolders\"",
            "{",
            "\t\"0\"",
            "\t{",
            "\t\t\"path\"\t\t\"C:\\\\Program Files (x86)\\\\Steam\"",
            "\t\t\"label\"\t\t\"\"",
            "\t\t\"apps\"",
            "\t\t{",
            "\t\t\t\"228980\"\t\t\"250758\"",
            "\t\t}",
            "\t}",
            "\t\"12\"",
            "\t{",
            "\t\t\"path\"\t\t\"E:\\\\Games\\\\Steam Library\"",
            "\t\t\"apps\"",
            "\t\t{",
            "\t\t\t\"221680\"\t\t\"13445\"",
            "\t\t}",
            "\t}",
            "}"
        ];

        Assert.Equal([@"C:\Program Files (x86)\Steam", @"E:\Games\Steam Library"], RocksmithInstallFolders.ParseLibraryFolders(vdf));
    }

    [Fact]
    public void ParseLibraryFolders_OldOneLineFormat_StillRead()
    {
        string[] vdf =
        [
            "\"LibraryFolders\"",
            "{",
            "\t\"TimeNextStatsReport\"\t\t\"1612345678\"",
            "\t\"ContentStatsID\"\t\t\"-123\"",
            "\t\"1\"\t\t\"D:\\\\SteamLibrary\"",
            "\t\"10\"\t\t\"F:\\\\More\"",
            "}"
        ];

        Assert.Equal([@"D:\SteamLibrary", @"F:\More"], RocksmithInstallFolders.ParseLibraryFolders(vdf));
    }

    [Fact]
    public void FromSteamLibraries_OnlyLibrariesWithTheGame()
    {
        using var temp = new TemporaryDirectory();
        string steam = Path.Combine(temp.Path, "Steam");
        string withGame = Path.Combine(temp.Path, "With");
        string without = Path.Combine(temp.Path, "Without");
        Directory.CreateDirectory(Path.Combine(steam, "steamapps"));
        Directory.CreateDirectory(Path.Combine(withGame, "steamapps"));
        Directory.CreateDirectory(Path.Combine(without, "steamapps"));
        File.WriteAllText(Path.Combine(withGame, "steamapps", "appmanifest_221680.acf"), "");
        File.WriteAllLines(Path.Combine(steam, "steamapps", "libraryfolders.vdf"),
        [
            $"\t\t\"path\"\t\t\"{without.Replace(@"\", @"\\")}\"",
            $"\t\t\"path\"\t\t\"{withGame.Replace(@"\", @"\\")}\""
        ]);

        Assert.Equal([Path.Combine(withGame, "steamapps", "common", "Rocksmith2014")],
            RocksmithInstallFolders.FromSteamLibraries(steam));
    }

    [Fact]
    public void FromSteamLibraries_NoLibraryList_IsEmpty()
    {
        using var temp = new TemporaryDirectory();
        Assert.Empty(RocksmithInstallFolders.FromSteamLibraries(temp.Path));
    }
}
