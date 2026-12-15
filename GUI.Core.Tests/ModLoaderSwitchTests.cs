namespace RSMods.Core.Tests;

public sealed class ModLoaderSwitchTests : IDisposable
{
    private readonly TemporaryDirectory _rsFolder = new();

    public void Dispose() => _rsFolder.Dispose();

    private string Dll => _rsFolder.File(ModLoaderSwitch.DllName);
    private string Off => _rsFolder.File(ModLoaderSwitch.OffName);

    [Fact]
    public void StateFollowsWhichFileIsThere()
    {
        Assert.Equal(ModLoaderState.Missing, ModLoaderSwitch.State(_rsFolder.Path));

        File.WriteAllText(Off, "mods");
        Assert.Equal(ModLoaderState.Off, ModLoaderSwitch.State(_rsFolder.Path));

        File.WriteAllText(Dll, "mods");
        Assert.Equal(ModLoaderState.On, ModLoaderSwitch.State(_rsFolder.Path));
    }

    [Fact]
    public void TurningOffRenamesTheDllAndTurningOnRenamesItBack()
    {
        File.WriteAllText(Dll, "mods");

        Assert.Equal(ModLoaderState.Off, ModLoaderSwitch.Set(_rsFolder.Path, on: false));
        Assert.Equal(ModLoaderState.Off, ModLoaderSwitch.State(_rsFolder.Path));
        Assert.False(File.Exists(Dll));
        Assert.Equal("mods", File.ReadAllText(Off));

        Assert.Equal(ModLoaderState.On, ModLoaderSwitch.Set(_rsFolder.Path, on: true));
        Assert.Equal(ModLoaderState.On, ModLoaderSwitch.State(_rsFolder.Path));
        Assert.False(File.Exists(Off));
        Assert.Equal("mods", File.ReadAllText(Dll));
    }

    [Fact]
    public void TurningOffReplacesAnOlderSwitchedOffCopy()
    {
        File.WriteAllText(Dll, "new");
        File.WriteAllText(Off, "old");

        ModLoaderSwitch.Set(_rsFolder.Path, on: false);

        Assert.False(File.Exists(Dll));
        Assert.Equal("new", File.ReadAllText(Off));
    }

    [Fact]
    public void TurningOnKeepsAnInstalledDll()
    {
        File.WriteAllText(Dll, "new");
        File.WriteAllText(Off, "old");

        Assert.Equal(ModLoaderState.On, ModLoaderSwitch.Set(_rsFolder.Path, on: true));

        Assert.Equal("new", File.ReadAllText(Dll));
    }

    [Fact]
    public void WithNeitherFileNothingChanges()
    {
        Assert.Equal(ModLoaderState.Missing, ModLoaderSwitch.Set(_rsFolder.Path, on: false));
        Assert.Equal(ModLoaderState.Missing, ModLoaderSwitch.Set(_rsFolder.Path, on: true));
    }

    [WindowsFact]
    public void AnotherProgramsDllIsNeverRenamed()
    {
        // Any real DLL with someone else's product name will do.
        File.Copy(Path.Combine(Environment.SystemDirectory, "kernel32.dll"), Dll);
        File.WriteAllText(Off, "mods");

        Assert.Equal(ModLoaderState.OtherProgram, ModLoaderSwitch.State(_rsFolder.Path));
        Assert.Equal(ModLoaderState.OtherProgram, ModLoaderSwitch.Set(_rsFolder.Path, on: false));
        Assert.Equal(ModLoaderState.OtherProgram, ModLoaderSwitch.Set(_rsFolder.Path, on: true));

        Assert.True(File.Exists(Dll));
        Assert.Equal("mods", File.ReadAllText(Off));
    }

    [WindowsFact]
    public void ALockedDllReportsThatItIsInUse()
    {
        File.WriteAllText(Dll, "mods");

        using (new FileStream(Dll, FileMode.Open, FileAccess.Read, FileShare.None))
        {
            var error = Assert.Throws<ModLoaderSwitchException>(() => ModLoaderSwitch.Set(_rsFolder.Path, on: false));
            Assert.Contains("Close Rocksmith 2014", error.Message);
        }

        Assert.Equal(ModLoaderState.On, ModLoaderSwitch.State(_rsFolder.Path));
    }
}
