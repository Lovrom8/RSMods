#nullable enable
using System.IO.Compression;
using System.Reflection.PortableExecutable;
using RSMods.Core.Settings;

namespace RSMods.Core.Tests;

/// <summary>A .rsmod is a zip of a plugin's folder; opening one checks it, and installing puts it beside the others.</summary>
public sealed class PluginPackageTests
{
    private const string FutureInterface = """[{ "interface": "rsmods.hud", "version": 99 }]""";

    // One of the committed conformance plugins: a real 32-bit DLL.
    private static readonly byte[] PluginDll = File.ReadAllBytes(Path.Combine(AppContext.BaseDirectory, "ConformancePlugin.dll"));

    // Another build of the same plugin: still a DLL, with a different hash.
    private static byte[] OtherBuild() => [.. PluginDll, 0];

    private static byte[] DllFor64Bit()
    {
        byte[] dll = [.. PluginDll];
        int machine = new PEHeaders(new MemoryStream(dll)).CoffHeaderStartOffset;
        BitConverter.GetBytes((ushort)Machine.Amd64).CopyTo(dll, machine);
        return dll;
    }

    private static string Pack(TemporaryDirectory folder, params (string Name, byte[] Contents)[] files)
    {
        string path = folder.File($"{Guid.NewGuid():N}.rsmod");
        using ZipArchive archive = ZipFile.Open(path, ZipArchiveMode.Create);
        foreach (var (name, contents) in files)
        {
            using Stream entry = archive.CreateEntry(name).Open();
            entry.Write(contents);
        }
        return path;
    }

    private static byte[] Text(string text) => System.Text.Encoding.UTF8.GetBytes(text);

    private static IniManager Ini(TemporaryDirectory game, string text = "")
    {
        File.WriteAllText(game.File("RSMods.ini"), text);
        var ini = new IniManager(game.File("RSMods.ini"), fillDefaults: false);
        ini.Load();
        return ini;
    }

    private static string PluginFolder(TemporaryDirectory game, string id) =>
        Path.Combine(PluginCatalog.PluginsFolder(game.Path), id);

    private static void Install(TemporaryDirectory game, IniManager ini, params (string Name, byte[] Contents)[] files)
    {
        using var package = PluginPackage.Open(Pack(game, files), game.Path, ini);
        package.Install();
    }

    private static void AssertRejected(TemporaryDirectory game, string path, string reason)
    {
        var rejected = Assert.Throws<PluginPackageException>(() => PluginPackage.Open(path, game.Path, Ini(game)));

        Assert.Contains(reason, rejected.Message);
        Assert.Empty(PluginCatalog.List(game.Path, Ini(game)));
        Assert.Empty(Directory.EnumerateFileSystemEntries(PluginCatalog.PluginsFolder(game.Path)));
    }

    [Fact]
    public void ANewPluginIsInstalledWithEverythingInItsFolderAndSwitchedOff()
    {
        using var game = new TemporaryDirectory();
        var ini = Ini(game);

        Install(game, ini, ("Pedal/Pedal.dll", PluginDll), ("Pedal/Pedal.manifest.json", Text("[]")), ("Pedal/sounds/click.wav", Text("click")));

        var plugin = Assert.Single(PluginCatalog.List(game.Path, ini));
        Assert.Equal("Pedal", plugin.Id);
        Assert.False(plugin.Enabled);
        Assert.True(File.Exists(Path.Combine(PluginFolder(game, "Pedal"), "Pedal.manifest.json")));
        Assert.Equal("click", File.ReadAllText(Path.Combine(PluginFolder(game, "Pedal"), "sounds", "click.wav")));
        Assert.Equal([PluginFolder(game, "Pedal")], Directory.EnumerateFileSystemEntries(PluginCatalog.PluginsFolder(game.Path)));
    }

    [Fact]
    public void AZipWrittenWithBackslashesAndFolderEntriesInstallsToo()
    {
        using var game = new TemporaryDirectory();
        var ini = Ini(game);

        Install(game, ini, ("Pedal\\", []), ("Pedal\\Pedal.dll", PluginDll), ("Pedal\\sounds\\click.wav", Text("click")));

        Assert.Single(PluginCatalog.List(game.Path, ini));
        Assert.True(File.Exists(Path.Combine(PluginFolder(game, "Pedal"), "sounds", "click.wav")));
    }

    [Fact]
    public void APackageInsideAZipInstallsWithoutWhatIsBesideIt()
    {
        using var game = new TemporaryDirectory();
        var ini = Ini(game);
        byte[] package = File.ReadAllBytes(Pack(game, ("Pedal/Pedal.dll", PluginDll), ("Pedal/readme.txt", Text("the plugin's"))));

        Install(game, ini, ("My Pedal 1.0/Pedal.rsmod", package), ("My Pedal 1.0/how to install.txt", Text("the site's")));

        Assert.Equal("Pedal", Assert.Single(PluginCatalog.List(game.Path, ini)).Id);
        Assert.Equal(["Pedal.dll", "readme.txt"], Directory.EnumerateFiles(PluginFolder(game, "Pedal")).Select(Path.GetFileName).Order());
        Assert.Equal([PluginFolder(game, "Pedal")], Directory.EnumerateFileSystemEntries(PluginCatalog.PluginsFolder(game.Path)));
    }

    [Fact]
    public void APackageInsideAZipIsCheckedLikeAnyOther()
    {
        using var game = new TemporaryDirectory();
        byte[] escaping = File.ReadAllBytes(Pack(game, ("Pedal/Pedal.dll", PluginDll), ("Pedal/../../RSMods.dll", PluginDll)));
        byte[] wrappedTwice = File.ReadAllBytes(Pack(game, ("Pedal.rsmod", File.ReadAllBytes(Pack(game, ("Pedal/Pedal.dll", PluginDll))))));

        AssertRejected(game, Pack(game, ("Pedal.rsmod", escaping)), "outside its own folder");
        AssertRejected(game, Pack(game, ("Pedal.rsmod", wrappedTwice)), "one folder");
        AssertRejected(game, Pack(game, ("Pedal.rsmod", Text("not a zip"))), "isn't an RSMods plugin package");
    }

    [Fact]
    public void AZipOfSeveralPackagesIsRejected()
    {
        using var game = new TemporaryDirectory();
        Directory.CreateDirectory(PluginCatalog.PluginsFolder(game.Path));
        byte[] package = File.ReadAllBytes(Pack(game, ("Pedal/Pedal.dll", PluginDll)));

        AssertRejected(game, Pack(game, ("Pedal.rsmod", package), ("Tuner.rsmod", package)), "holds 2 plugins");
    }

    [Fact]
    public void APluginThatShipsAPackageIsInstalledItself()
    {
        using var game = new TemporaryDirectory();
        var ini = Ini(game);
        byte[] other = File.ReadAllBytes(Pack(game, ("Tuner/Tuner.dll", PluginDll)));

        Install(game, ini, ("Pedal/Pedal.dll", PluginDll), ("Pedal/extras/Tuner.rsmod", other));

        Assert.Equal("Pedal", Assert.Single(PluginCatalog.List(game.Path, ini)).Id);
        Assert.True(File.Exists(Path.Combine(PluginFolder(game, "Pedal"), "extras", "Tuner.rsmod")));
    }

    [Theory]
    [InlineData("Pedal.rsmod", true)]
    [InlineData("Pedal-12-1-0.ZIP", true)]
    [InlineData("Pedal.dll", false)]
    [InlineData("Pedal.7z", false)]
    [InlineData("Pedal", false)]
    public void OnlyARsmodOrAZipIsNamedLikeAPackage(string name, bool expected) =>
        Assert.Equal(expected, PluginPackage.HasPackageName(name));

    [Fact]
    public void OpeningAPackageInstallsNothingUntilAsked()
    {
        using var game = new TemporaryDirectory();
        var ini = Ini(game);

        using (var package = PluginPackage.Open(Pack(game, ("Pedal/Pedal.dll", PluginDll)), game.Path, ini))
        {
            Assert.Equal("Pedal", package.Plugin.Id);
            Assert.Null(package.Installed);
            Assert.Empty(PluginCatalog.List(game.Path, ini));
        }

        Assert.Empty(Directory.EnumerateFileSystemEntries(PluginCatalog.PluginsFolder(game.Path)));
    }

    [Fact]
    public void AnUpdateReplacesThePluginsFilesAndKeepsWhatItSaved()
    {
        using var game = new TemporaryDirectory();
        var ini = Ini(game);
        Install(game, ini, ("Pedal/Pedal.dll", PluginDll), ("Pedal/readme.txt", Text("old")));
        Directory.CreateDirectory(Path.Combine(PluginFolder(game, "Pedal"), "saved"));
        File.WriteAllText(Path.Combine(PluginFolder(game, "Pedal"), "saved", "volumes.json"), "the player's");

        Install(game, ini, ("Pedal/Pedal.dll", OtherBuild()), ("Pedal/readme.txt", Text("new")));

        Assert.Equal(OtherBuild(), File.ReadAllBytes(PluginCatalog.DllPath(PluginCatalog.PluginsFolder(game.Path), "Pedal")));
        Assert.Equal("new", File.ReadAllText(Path.Combine(PluginFolder(game, "Pedal"), "readme.txt")));
        Assert.Equal("the player's", File.ReadAllText(Path.Combine(PluginFolder(game, "Pedal"), "saved", "volumes.json")));
    }

    [Fact]
    public void TheOldBuildsDescriptionsDoNotOutliveIt()
    {
        using var game = new TemporaryDirectory();
        var ini = Ini(game);
        Install(game, ini, ("Pedal/Pedal.dll", PluginDll), ("Pedal/Pedal.manifest.json", Text("[]")));
        File.WriteAllText(PluginInterfaces.RequiresPath(PluginFolder(game, "Pedal"), "Pedal"), FutureInterface);

        Install(game, ini, ("Pedal/Pedal.dll", OtherBuild()));

        Assert.Equal(["Pedal.dll"], Directory.EnumerateFiles(PluginFolder(game, "Pedal")).Select(Path.GetFileName));
        Assert.Empty(Assert.Single(PluginCatalog.List(game.Path, ini)).MissingInterfaces);
    }

    [Theory]
    [InlineData("[Plugins]\nPedal=on\n", true)]
    [InlineData("[Plugins]\nPedal=off\n", false)]
    [InlineData("", false)]
    public void OnlyABuildTheGameWouldLoadWithoutAskingNeedsConsent(string iniText, bool needsConsent)
    {
        using var game = new TemporaryDirectory();
        var ini = Ini(game, iniText);

        using var package = PluginPackage.Open(Pack(game, ("Pedal/Pedal.dll", PluginDll)), game.Path, ini);

        Assert.Equal(needsConsent, package.NeedsConsent);
    }

    [Fact]
    public void AReviewedBuildAndTheBuildAlreadyInstalledNeedNoConsent()
    {
        using var game = new TemporaryDirectory();
        var ini = Ini(game, "[Plugins]\nPedal=on\n");
        string update = Pack(game, ("Pedal/Pedal.dll", OtherBuild()));
        Install(game, ini, ("Pedal/Pedal.dll", PluginDll));

        using (var same = PluginPackage.Open(Pack(game, ("Pedal/Pedal.dll", PluginDll)), game.Path, ini))
            Assert.False(same.NeedsConsent);

        string sha256;
        using (var unreviewed = PluginPackage.Open(update, game.Path, ini))
        {
            Assert.True(unreviewed.NeedsConsent);
            sha256 = unreviewed.Plugin.Sha256;
        }

        using var reviewed = PluginPackage.Open(update, game.Path, ini, [new ReviewedBuild("Pedal", sha256)]);
        Assert.False(reviewed.NeedsConsent);
    }

    [Theory]
    [InlineData("Pedal.dll")]
    [InlineData("Not an id/Pedal.dll")]
    [InlineData("../Pedal/Pedal.dll")]
    [InlineData("/Pedal/Pedal.dll")]
    public void APackageNotLaidOutAsOneFolderIsRejected(string dllName)
    {
        using var game = new TemporaryDirectory();
        Directory.CreateDirectory(PluginCatalog.PluginsFolder(game.Path));

        AssertRejected(game, Pack(game, (dllName, PluginDll), ("Other/readme.txt", Text("another folder"))), "one folder");
    }

    [Fact]
    public void AFileOutsideThePluginsFolderIsRejected()
    {
        using var game = new TemporaryDirectory();

        AssertRejected(game, Pack(game, ("Pedal/Pedal.dll", PluginDll), ("Pedal/../../RSMods.dll", PluginDll)), "outside its own folder");

        Assert.Empty(Directory.EnumerateFiles(game.Path, "RSMods.dll", SearchOption.AllDirectories));
    }

    [Fact]
    public void AFileWithANameNoFileCanHaveIsRejected()
    {
        using var game = new TemporaryDirectory();

        AssertRejected(game, Pack(game, ("Pedal/Pedal.dll", PluginDll), ("Pedal/read\0me.txt", Text("a NUL in its name"))), "damaged");
    }

    [Fact]
    public void APackageWithoutItsDllIsRejected()
    {
        using var game = new TemporaryDirectory();

        AssertRejected(game, Pack(game, ("Pedal/Other.dll", PluginDll)), "no Pedal.dll");
    }

    [Fact]
    public void ADllRocksmithCannotLoadIsRejected()
    {
        using var game = new TemporaryDirectory();

        AssertRejected(game, Pack(game, ("Pedal/Pedal.dll", DllFor64Bit())), "32-bit");
        AssertRejected(game, Pack(game, ("Pedal/Pedal.dll", Text("not really a DLL"))), "32-bit");
        AssertRejected(game, Pack(game, ("Pedal/Pedal.dll", [])), "32-bit");
    }

    [Fact]
    public void AFileThatIsNotAPackageIsRejected()
    {
        using var game = new TemporaryDirectory();
        string path = game.File("Pedal.rsmod");
        File.WriteAllText(path, "not a zip");
        Directory.CreateDirectory(PluginCatalog.PluginsFolder(game.Path));

        AssertRejected(game, path, "isn't an RSMods plugin package");
    }

    [Fact]
    public void AnUpdateThatNeedsANewerRsModsLeavesTheWorkingBuildInPlace()
    {
        using var game = new TemporaryDirectory();
        var ini = Ini(game);
        Install(game, ini, ("Pedal/Pedal.dll", PluginDll));
        string update = Pack(game, ("Pedal/Pedal.dll", OtherBuild()), ("Pedal/Pedal.requires.json", Text(FutureInterface)));

        var rejected = Assert.Throws<PluginPackageException>(() => PluginPackage.Open(update, game.Path, ini));

        Assert.Contains("rsmods.hud v99", rejected.Message);
        Assert.Equal(PluginDll, File.ReadAllBytes(PluginCatalog.DllPath(PluginCatalog.PluginsFolder(game.Path), "Pedal")));
    }

    [Fact]
    public void AnUpdateHoldingAnotherPluginIsRejected()
    {
        using var game = new TemporaryDirectory();
        var ini = Ini(game);
        Install(game, ini, ("Pedal/Pedal.dll", PluginDll));
        string update = Pack(game, ("Tuner/Tuner.dll", OtherBuild()));

        var rejected = Assert.Throws<PluginPackageException>(() => PluginPackage.Open(update, game.Path, ini, "Pedal"));

        Assert.Contains("Tuner", rejected.Message);
        Assert.Equal([PluginFolder(game, "Pedal")], Directory.EnumerateFileSystemEntries(PluginCatalog.PluginsFolder(game.Path)));
    }

    [Fact]
    public void RemovingAPluginDeletesItsFolderAndNoOther()
    {
        using var game = new TemporaryDirectory();
        var ini = Ini(game);
        Install(game, ini, ("Pedal/Pedal.dll", PluginDll), ("Pedal/sounds/click.wav", Text("click")));
        Install(game, ini, ("Tuner/Tuner.dll", PluginDll));

        PluginCatalog.Remove(game.Path, "Pedal");

        Assert.False(Directory.Exists(PluginFolder(game, "Pedal")));
        Assert.Equal("Tuner", Assert.Single(PluginCatalog.List(game.Path, ini)).Id);
    }
}
