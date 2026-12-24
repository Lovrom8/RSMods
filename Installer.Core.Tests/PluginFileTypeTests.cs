using Microsoft.Win32;
using RS2014_Mod_Installer.Core;
using Xunit;

namespace RS2014_Mod_Installer.Tests;

/// <summary>Registers .rsmod under a key of the test's own, never in the classes Explorer reads.</summary>
public sealed class PluginFileTypeTests : IDisposable
{
    private readonly string _keyPath = $@"Software\RSModsTests-{Guid.NewGuid():N}";
    private readonly RegistryKey _classes;

    public PluginFileTypeTests() => _classes = Registry.CurrentUser.CreateSubKey(_keyPath);

    public void Dispose()
    {
        _classes.Dispose();
        Registry.CurrentUser.DeleteSubKeyTree(_keyPath);
    }

    private string? Value(string subKey, string? name = null)
    {
        using RegistryKey? key = _classes.OpenSubKey(subKey);
        return key?.GetValue(name) as string;
    }

    [Fact]
    public void Register_OpensPluginPackagesWithTheConfigurator()
    {
        PluginFileType.Register(_classes, @"C:\Program Files (x86)\Rocksmith2014\RSMods\RSMods.exe");

        string type = Value(".rsmod")!;
        Assert.Equal("RSMods plugin", Value(type));
        Assert.Equal(@"""C:\Program Files (x86)\Rocksmith2014\RSMods\RSMods.exe"" ""%1""", Value($@"{type}\shell\open\command"));
        Assert.Equal(@"""C:\Program Files (x86)\Rocksmith2014\RSMods\RSMods.exe"",0", Value($@"{type}\DefaultIcon"));
        Assert.Equal("Single", Value($@"{type}\shell\open", "MultiSelectModel"));
    }

    [Fact]
    public void Register_AgainPointsAtTheNewInstall()
    {
        PluginFileType.Register(_classes, @"C:\Old\RSMods\RSMods.exe");

        PluginFileType.Register(_classes, @"D:\New\RSMods\RSMods.exe");

        Assert.Equal(@"""D:\New\RSMods\RSMods.exe"" ""%1""", Value($@"{Value(".rsmod")}\shell\open\command"));
    }
}
