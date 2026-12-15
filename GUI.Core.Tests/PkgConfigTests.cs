using System;
using System.Text;
using RSMods.SetAndForget;
using Xunit;

namespace RSMods.Core.Tests;

public sealed class PkgConfigTests
{
    private static byte[] Sample(string text)
    {
        byte[] block = new byte[5408];
        Encoding.ASCII.GetBytes(text).CopyTo(block, 0);
        return PkgConfig.Encrypt(block, new byte[8]);
    }

    [Fact]
    public void DecryptsAndReadsVSyncFromTheWindowsRendererSection()
    {
        byte[] file = Sample("[Renderer.MacOS]\r\nVSync=false\r\n[Renderer.Win32]\r\n; VSync=false\r\nVSync=true\r\n");

        string text = PkgConfig.Decrypt(file);

        Assert.Equal(5416, file.Length);
        Assert.True(PkgConfig.VSync(text));
    }

    [Fact]
    public void VSyncOffIsReadAsOff()
    {
        Assert.False(PkgConfig.VSync(PkgConfig.Decrypt(Sample("[Renderer.Win32]\r\nMultiThread=true\r\nVSync=false\r\n"))));
    }

    [Fact]
    public void MissingVSyncIsUnknown()
    {
        Assert.Null(PkgConfig.VSync(PkgConfig.Decrypt(Sample("[Renderer.Win32]\r\nRendererDialog=0\r\n"))));
    }
}
