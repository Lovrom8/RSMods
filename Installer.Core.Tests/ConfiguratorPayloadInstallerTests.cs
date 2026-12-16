using System.IO;
using System.Linq;
using RS2014_Mod_Installer.Payload;
using Xunit;

namespace RS2014_Mod_Installer.Tests;

public sealed class ConfiguratorPayloadInstallerTests
{
    private static string Exe(string rsMods) => Path.Combine(rsMods, "RSMods.exe");

    [Fact]
    public void FreshInstall_DeploysPayload_WritesManifest_AndCleansStaging()
    {
        using var temp = new TemporaryDirectory();
        string rsMods = temp.Combine("RSMods");
        var payload = PayloadBuilder.Default();

        ConfiguratorPayloadInstaller.Install(rsMods, payload.BuildZip(), payload.BuildManifest());

        Assert.True(File.Exists(Exe(rsMods)));
        Assert.True(File.Exists(Path.Combine(rsMods, "ddc", "ddc.exe")));
        Assert.True(File.Exists(Path.Combine(rsMods, "tools", "ww2ogg.exe")));
        Assert.True(Directory.Exists(Path.Combine(rsMods, "CustomMods")));

        string manifestPath = Path.Combine(rsMods, ConfiguratorPayloadInstaller.InstalledManifestName);
        Assert.True(File.Exists(manifestPath));
        PayloadManifest installed = PayloadManifest.Parse(File.ReadAllText(manifestPath));
        Assert.Equal("RSMods.exe", installed.Executable);

        // The unique sibling staging directory is removed on success.
        Assert.Empty(Directory.GetDirectories(temp.Path, "RSMods._install_*"));
    }

    [Fact]
    public void Upgrade_PreservesUserOwnedFilesAndCustomMods()
    {
        using var temp = new TemporaryDirectory();
        string rsMods = temp.Combine("RSMods");
        Directory.CreateDirectory(rsMods);
        File.WriteAllText(Path.Combine(rsMods, "GUI_Settings.ini"), "RSPath=foo\n; keep this comment");
        File.WriteAllText(Path.Combine(rsMods, "TwitchAuth.dat"), "secret-token");
        File.WriteAllText(Path.Combine(rsMods, "TwitchEnabledEffects.xml"), "<effects/>");
        Directory.CreateDirectory(Path.Combine(rsMods, "CustomMods"));
        File.WriteAllText(Path.Combine(rsMods, "CustomMods", "mymod.txt"), "mine");
        File.WriteAllText(Exe(rsMods), "old exe");

        var payload = PayloadBuilder.Default();
        ConfiguratorPayloadInstaller.Install(rsMods, payload.BuildZip(), payload.BuildManifest());

        Assert.Equal("RSPath=foo\n; keep this comment", File.ReadAllText(Path.Combine(rsMods, "GUI_Settings.ini")));
        Assert.Equal("secret-token", File.ReadAllText(Path.Combine(rsMods, "TwitchAuth.dat")));
        Assert.Equal("<effects/>", File.ReadAllText(Path.Combine(rsMods, "TwitchEnabledEffects.xml")));
        Assert.Equal("mine", File.ReadAllText(Path.Combine(rsMods, "CustomMods", "mymod.txt")));
        Assert.Equal("fake configurator executable v-new", File.ReadAllText(Exe(rsMods)));
    }

    [Fact]
    public void Upgrade_RemovesStalePriorManifestAndLegacyFiles()
    {
        using var temp = new TemporaryDirectory();
        string rsMods = temp.Combine("RSMods");

        // A prior install that shipped a file the new payload drops.
        var old = new PayloadBuilder()
            .AddText("RSMods.exe", "old exe")
            .AddText("OldOnly.dll", "stale");
        ConfiguratorPayloadInstaller.Install(rsMods, old.BuildZip(), old.BuildManifest());
        Assert.True(File.Exists(Path.Combine(rsMods, "OldOnly.dll")));

        // Legacy WinForms/Twitch leftovers the one-time obsolete list should clean up.
        File.WriteAllText(Path.Combine(rsMods, "Ookii.Dialogs.dll"), "x");
        File.WriteAllText(Path.Combine(rsMods, "TwitchLib.Api.dll"), "x");
        File.WriteAllText(Path.Combine(rsMods, "RSMods.pdb"), "x");
        // A user file that must survive regardless.
        File.WriteAllText(Path.Combine(rsMods, "GUI_Settings.ini"), "keep");

        var next = PayloadBuilder.Default();
        ConfiguratorPayloadInstaller.Install(rsMods, next.BuildZip(), next.BuildManifest());

        Assert.False(File.Exists(Path.Combine(rsMods, "OldOnly.dll")));
        Assert.False(File.Exists(Path.Combine(rsMods, "Ookii.Dialogs.dll")));
        Assert.False(File.Exists(Path.Combine(rsMods, "TwitchLib.Api.dll")));
        Assert.False(File.Exists(Path.Combine(rsMods, "RSMods.pdb")));
        Assert.True(File.Exists(Exe(rsMods)));
        Assert.Equal("keep", File.ReadAllText(Path.Combine(rsMods, "GUI_Settings.ini")));
    }

    [Fact]
    public void Upgrade_UnsafePathInPreviousManifest_CannotDeleteOutsideInstallFolder()
    {
        using var temp = new TemporaryDirectory();
        string rsMods = temp.Combine("RSMods");
        Directory.CreateDirectory(rsMods);

        string sibling = temp.Combine("keep.txt");
        File.WriteAllText(sibling, "keep");

        PayloadManifest previous = PayloadBuilder.Default().BuildManifest();
        previous.Files.Add(new PayloadFile { Path = "../keep.txt" });
        File.WriteAllText(
            Path.Combine(rsMods, ConfiguratorPayloadInstaller.InstalledManifestName),
            previous.ToJson());

        var next = PayloadBuilder.Default();
        ConfiguratorPayloadInstaller.Install(rsMods, next.BuildZip(), next.BuildManifest());

        Assert.Equal("keep", File.ReadAllText(sibling));
    }

    [Fact]
    public void Upgrade_MalformedPreviousManifest_IsIgnored()
    {
        using var temp = new TemporaryDirectory();
        string rsMods = temp.Combine("RSMods");
        Directory.CreateDirectory(rsMods);
        File.WriteAllText(
            Path.Combine(rsMods, ConfiguratorPayloadInstaller.InstalledManifestName),
            "not valid json");

        var payload = PayloadBuilder.Default();
        ConfiguratorPayloadInstaller.Install(rsMods, payload.BuildZip(), payload.BuildManifest());

        Assert.True(File.Exists(Exe(rsMods)));
        PayloadManifest installed = PayloadManifest.Parse(File.ReadAllText(
            Path.Combine(rsMods, ConfiguratorPayloadInstaller.InstalledManifestName)));
        Assert.Equal("RSMods.exe", installed.Executable);
    }

    [Fact]
    public void Upgrade_PreviousManifestCannotDeletePreservedFile()
    {
        using var temp = new TemporaryDirectory();
        string rsMods = temp.Combine("RSMods");
        Directory.CreateDirectory(rsMods);

        string settingsPath = Path.Combine(rsMods, "GUI_Settings.ini");
        File.WriteAllText(settingsPath, "keep");

        PayloadManifest previous = PayloadBuilder.Default().BuildManifest();
        previous.Files.Add(new PayloadFile { Path = "GUI_Settings.ini" });
        File.WriteAllText(
            Path.Combine(rsMods, ConfiguratorPayloadInstaller.InstalledManifestName),
            previous.ToJson());

        var next = PayloadBuilder.Default();
        ConfiguratorPayloadInstaller.Install(rsMods, next.BuildZip(), next.BuildManifest());

        Assert.Equal("keep", File.ReadAllText(settingsPath));
    }

    [Fact]
    public void Upgrade_KeepsInstalledPlugins()
    {
        using var temp = new TemporaryDirectory();
        string rsMods = temp.Combine("RSMods");
        string plugin = Path.Combine(rsMods, "Plugins", "DropPedal", "DropPedal.dll");
        Directory.CreateDirectory(Path.GetDirectoryName(plugin)!);
        File.WriteAllText(plugin, "plugin");

        PayloadManifest previous = PayloadBuilder.Default().BuildManifest();
        previous.Files.Add(new PayloadFile { Path = "Plugins/DropPedal/DropPedal.dll" });
        File.WriteAllText(
            Path.Combine(rsMods, ConfiguratorPayloadInstaller.InstalledManifestName),
            previous.ToJson());

        var next = PayloadBuilder.Default();
        ConfiguratorPayloadInstaller.Install(rsMods, next.BuildZip(), next.BuildManifest());

        Assert.Equal("plugin", File.ReadAllText(plugin));
    }

    [Fact]
    public void CorruptPayload_HashMismatch_ThrowsAndWritesNothing()
    {
        using var temp = new TemporaryDirectory();
        string rsMods = temp.Combine("RSMods");
        var payload = PayloadBuilder.Default();
        PayloadManifest manifest = payload.BuildManifest();
        manifest.Files[0].Sha256 = new string('0', 64); // corrupt one recorded hash

        var ex = Assert.Throws<PayloadInstallException>(() =>
            ConfiguratorPayloadInstaller.Install(rsMods, payload.BuildZip(), manifest));

        Assert.Equal(PayloadInstallFailure.CorruptPayload, ex.Reason);
        Assert.False(File.Exists(Exe(rsMods)));
        Assert.Empty(Directory.GetDirectories(temp.Path, "RSMods._install_*"));
    }

    [Fact]
    public void ZipSlipEntry_IsRejected_AndNothingEscapes()
    {
        using var temp = new TemporaryDirectory();
        string rsMods = temp.Combine("RSMods");
        MemoryStream slip = PayloadBuilder.BuildZipSlipZip("../evil.txt");
        PayloadManifest manifest = PayloadBuilder.Default().BuildManifest();

        var ex = Assert.Throws<PayloadInstallException>(() =>
            ConfiguratorPayloadInstaller.Install(rsMods, slip, manifest));

        Assert.Equal(PayloadInstallFailure.UnsafeArchivePath, ex.Reason);
        Assert.False(File.Exists(temp.Combine("evil.txt"))); // never written to the sibling/parent
    }

    [Fact]
    public void FailedUpgrade_LeavesPriorInstallUsable()
    {
        using var temp = new TemporaryDirectory();
        string rsMods = temp.Combine("RSMods");
        var first = PayloadBuilder.Default();
        ConfiguratorPayloadInstaller.Install(rsMods, first.BuildZip(), first.BuildManifest());
        string before = File.ReadAllText(Exe(rsMods));

        var next = new PayloadBuilder()
            .AddText("RSMods.exe", "should not land")
            .AddText("extra.dll", "x");
        PayloadManifest bad = next.BuildManifest();
        bad.Files.First(f => f.Path == "extra.dll").Sha256 = new string('0', 64);

        var ex = Assert.Throws<PayloadInstallException>(() =>
            ConfiguratorPayloadInstaller.Install(rsMods, next.BuildZip(), bad));

        Assert.Equal(PayloadInstallFailure.CorruptPayload, ex.Reason);
        Assert.Equal(before, File.ReadAllText(Exe(rsMods)));           // prior exe intact
        Assert.False(File.Exists(Path.Combine(rsMods, "extra.dll")));   // nothing from the bad payload landed
    }

    [Fact]
    public void DeployFailingPartway_RestoresPriorInstall()
    {
        using var temp = new TemporaryDirectory();
        string rsMods = temp.Combine("RSMods");
        var first = PayloadBuilder.Default();
        ConfiguratorPayloadInstaller.Install(rsMods, first.BuildZip(), first.BuildManifest());
        string[] paths = ["RSMods.exe", "RocksmithToolkitLib.dll", "ddc/ddc.exe", "tools/ww2ogg.exe"];
        string[] before = paths.Select(p => File.ReadAllText(Path.Combine(rsMods, p))).ToArray();

        var next = new PayloadBuilder()
            .AddText("aa-new.dll", "added before the failure")
            .AddText("RSMods.exe", "v2")
            .AddText("RocksmithToolkitLib.dll", "v2")
            .AddText("ddc/ddc.exe", "v2")
            .AddText("tools/ww2ogg.exe", "v2");

        // Held open by another program, so it can't be moved aside: the deploy fails after replacing the files before it.
        PayloadInstallException ex;
        using (new FileStream(Path.Combine(rsMods, "tools", "ww2ogg.exe"), FileMode.Open, FileAccess.Read, FileShare.Read))
        {
            ex = Assert.Throws<PayloadInstallException>(() =>
                ConfiguratorPayloadInstaller.Install(rsMods, next.BuildZip(), next.BuildManifest()));
        }

        Assert.Equal(PayloadInstallFailure.IOError, ex.Reason);
        Assert.Equal(before, paths.Select(p => File.ReadAllText(Path.Combine(rsMods, p))).ToArray());
        Assert.False(File.Exists(Path.Combine(rsMods, "aa-new.dll")));
        Assert.Equal("1.0.0", PayloadManifest.Parse(File.ReadAllText(Path.Combine(rsMods, ConfiguratorPayloadInstaller.InstalledManifestName))).ApplicationVersion);
        Assert.Empty(Directory.GetDirectories(temp.Path, "RSMods._install_*")); // staging and backup both gone
    }

    [Fact]
    public void LockedExecutable_ThrowsConfiguratorRunning()
    {
        using var temp = new TemporaryDirectory();
        string rsMods = temp.Combine("RSMods");
        var first = PayloadBuilder.Default();
        ConfiguratorPayloadInstaller.Install(rsMods, first.BuildZip(), first.BuildManifest());

        PayloadInstallException ex;
        using (new FileStream(Exe(rsMods), FileMode.Open, FileAccess.Read, FileShare.None))
        {
            var next = new PayloadBuilder().AddText("RSMods.exe", "v-upgrade");
            ex = Assert.Throws<PayloadInstallException>(() =>
                ConfiguratorPayloadInstaller.Install(rsMods, next.BuildZip(), next.BuildManifest()));
        }

        Assert.Equal(PayloadInstallFailure.ConfiguratorRunning, ex.Reason);
        Assert.Equal("fake configurator executable v-new", File.ReadAllText(Exe(rsMods))); // upgrade did not land
    }

    [Fact]
    public void ReadOnlyExecutable_IsNotMistakenForOpen_AndUpgrades()
    {
        using var temp = new TemporaryDirectory();
        string rsMods = temp.Combine("RSMods");
        var first = PayloadBuilder.Default();
        ConfiguratorPayloadInstaller.Install(rsMods, first.BuildZip(), first.BuildManifest());
        File.SetAttributes(Exe(rsMods), FileAttributes.ReadOnly);

        var next = new PayloadBuilder().AddText("RSMods.exe", "v-upgrade");
        ConfiguratorPayloadInstaller.Install(rsMods, next.BuildZip(), next.BuildManifest());

        Assert.Equal("v-upgrade", File.ReadAllText(Exe(rsMods)));
        Assert.Empty(Directory.GetDirectories(temp.Path, "RSMods._install_*")); // the read-only backup was cleaned up too
    }

    [Fact]
    public void InstalledManifestCannotBeReplaced_RollsBackWholeUpgrade()
    {
        using var temp = new TemporaryDirectory();
        string rsMods = temp.Combine("RSMods");
        var old = new PayloadBuilder()
            .AddText("RSMods.exe", "old exe")
            .AddText("OldOnly.dll", "stale");
        ConfiguratorPayloadInstaller.Install(rsMods, old.BuildZip(), old.BuildManifest("1.0.0"));
        string manifestPath = Path.Combine(rsMods, ConfiguratorPayloadInstaller.InstalledManifestName);

        var next = PayloadBuilder.Default();
        PayloadInstallException ex;
        using (new FileStream(manifestPath, FileMode.Open, FileAccess.Read, FileShare.Read)) // can't be moved aside
        {
            ex = Assert.Throws<PayloadInstallException>(() =>
                ConfiguratorPayloadInstaller.Install(rsMods, next.BuildZip(), next.BuildManifest("2.0.0")));
        }

        Assert.Equal(PayloadInstallFailure.IOError, ex.Reason);
        Assert.Equal("old exe", File.ReadAllText(Exe(rsMods)));
        Assert.True(File.Exists(Path.Combine(rsMods, "OldOnly.dll")));          // stale files only go once the upgrade is in
        Assert.False(File.Exists(Path.Combine(rsMods, "RocksmithToolkitLib.dll")));
        Assert.Equal("1.0.0", PayloadManifest.Parse(File.ReadAllText(manifestPath)).ApplicationVersion);
    }

    [Fact]
    public void ReadOnlyInstalledManifest_IsReplaced()
    {
        using var temp = new TemporaryDirectory();
        string rsMods = temp.Combine("RSMods");
        var first = PayloadBuilder.Default();
        ConfiguratorPayloadInstaller.Install(rsMods, first.BuildZip(), first.BuildManifest("1.0.0"));
        string manifestPath = Path.Combine(rsMods, ConfiguratorPayloadInstaller.InstalledManifestName);
        File.SetAttributes(manifestPath, FileAttributes.ReadOnly);

        var next = PayloadBuilder.Default();
        ConfiguratorPayloadInstaller.Install(rsMods, next.BuildZip(), next.BuildManifest("2.0.0"));

        Assert.Equal("2.0.0", PayloadManifest.Parse(File.ReadAllText(manifestPath)).ApplicationVersion);
        Assert.Empty(Directory.GetDirectories(temp.Path, "RSMods._install_*"));
    }

    [Fact]
    public void PayloadShippingUserFiles_NeverOverwritesThem()
    {
        using var temp = new TemporaryDirectory();
        string rsMods = temp.Combine("RSMods");
        Directory.CreateDirectory(Path.Combine(rsMods, "CustomMods"));
        File.WriteAllText(Path.Combine(rsMods, "GUI_Settings.ini"), "mine");
        File.WriteAllText(Path.Combine(rsMods, "CustomMods", "mymod.txt"), "mine");

        var payload = PayloadBuilder.Default()
            .AddText("GUI_Settings.ini", "shipped default")
            .AddText("CustomMods/mymod.txt", "shipped");
        ConfiguratorPayloadInstaller.Install(rsMods, payload.BuildZip(), payload.BuildManifest());

        Assert.Equal("mine", File.ReadAllText(Path.Combine(rsMods, "GUI_Settings.ini")));
        Assert.Equal("mine", File.ReadAllText(Path.Combine(rsMods, "CustomMods", "mymod.txt")));
        Assert.True(File.Exists(Exe(rsMods)));
    }

    [Fact]
    public void Shortcut_TargetsInstalledRSModsExe()
    {
        using var temp = new TemporaryDirectory();
        string url = temp.Combine("RSMods.url");
        string target = Path.Combine(temp.Path, "RSMods", "RSMods.exe");

        DesktopShortcut.WriteUrlShortcut(url, target);

        string content = File.ReadAllText(url);
        Assert.Contains("URL=file:///" + target, content);
        Assert.Contains("IconFile=" + target.Replace('\\', '/'), content);
        Assert.EndsWith("RSMods.exe", target);
    }

    [Fact]
    public void Shortcut_NonAsciiAndUrlSpecialPaths_SurviveTheRoundTrip()
    {
        using var temp = new TemporaryDirectory();
        string url = temp.Combine("RSMods.url");
        string target = @"C:\Jeux\Rocksmith #2 100% Ünïcode\RSMods\RSMods.exe";

        DesktopShortcut.WriteUrlShortcut(url, target);

        byte[] bytes = File.ReadAllBytes(url);
        Assert.Equal(new byte[] { 0xFF, 0xFE }, bytes.Take(2).ToArray()); // UTF-16 LE BOM, which the shell's INI reader honours
        string content = File.ReadAllText(url);
        Assert.Contains(@"URL=file:///C:\Jeux\Rocksmith %232 100%25 Ünïcode\RSMods\RSMods.exe", content);
        Assert.Contains("IconFile=C:/Jeux/Rocksmith #2 100% Ünïcode/RSMods/RSMods.exe", content);
    }
}
