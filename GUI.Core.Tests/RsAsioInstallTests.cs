#nullable enable
using System.IO;
using Xunit;

namespace RSMods.Core.Tests;

public sealed class RsAsioInstallTests : IDisposable
{
    private readonly string _folder = Path.Combine(Path.GetTempPath(), "rsmods-rsasio-install-" + Guid.NewGuid().ToString("N"));

    public RsAsioInstallTests() => Directory.CreateDirectory(_folder);

    public void Dispose() => Directory.Delete(_folder, true);

    private void Put(params string[] names)
    {
        foreach (string name in names)
            File.WriteAllText(Path.Combine(_folder, name), "x");
    }

    [Fact]
    public void AllThreeFilesMeanInstalled()
    {
        Put("avrt.dll", "RS_ASIO.dll", "RS_ASIO.ini");
        Assert.True(RsAsioInstall.IsInstalled(_folder));
        Assert.Empty(RsAsioInstall.FindMissing(_folder));
    }

    [Fact]
    public void NamesMatchIgnoringCase()
    {
        Put("AVRT.DLL", "rs_asio.dll", "rs_asio.INI");
        Assert.True(RsAsioInstall.IsInstalled(_folder));
    }

    [Fact]
    public void AnIniAloneIsNotInstalled()
    {
        Put("RS_ASIO.ini");
        Assert.False(RsAsioInstall.IsInstalled(_folder));
        Assert.Equal(["avrt.dll", "RS_ASIO.dll"], RsAsioInstall.FindMissing(_folder));
    }

    [Fact]
    public void RenamedDisabledDllsWithAnIniAreNotInstalled()
    {
        Put("avrt.dll.rsasiodisabled", "RS_ASIO.dll.rsasiodisabled", "RS_ASIO.ini");
        Assert.False(RsAsioInstall.IsInstalled(_folder));
        Assert.Equal(["avrt.dll", "RS_ASIO.dll"], RsAsioInstall.FindMissing(_folder));
    }

    [Fact]
    public void DllsWithoutTheIniAreNotInstalled()
    {
        Put("avrt.dll", "RS_ASIO.dll");
        Assert.False(RsAsioInstall.IsInstalled(_folder));
        Assert.Equal(["RS_ASIO.ini"], RsAsioInstall.FindMissing(_folder));
    }

    // Other software ships its own avrt.dll, so it proves nothing by itself.
    [Fact]
    public void AvrtAloneIsNotInstalled()
    {
        Put("avrt.dll");
        Assert.False(RsAsioInstall.IsInstalled(_folder));
    }

    [Theory]
    [InlineData(null)]
    [InlineData("")]
    public void AnUnknownFolderIsNotInstalled(string? folder) => Assert.False(RsAsioInstall.IsInstalled(folder));
}
