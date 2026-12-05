#nullable enable
using System.IO;
using RSMods.Core.Settings;
using Xunit;

namespace RSMods.Core.Tests;

public sealed class SetupAppTests
{
    private static readonly string AppFolder = Path.Combine(Path.GetTempPath(), "RSMods");

    [Theory]
    [InlineData("exe:AudioBridgeSetup.exe")]
    [InlineData("exe:Setup.EXE")]
    public void PlainExeNameResolvesNextToRSMods(string editor)
    {
        Assert.Equal(Path.Combine(AppFolder, editor.Substring(4)), SetupApp.Resolve(editor, AppFolder));
    }

    [Theory]
    [InlineData("Twitch")]
    [InlineData("exe:")]
    [InlineData("exe:.exe")]
    [InlineData("exe:Setup")]
    [InlineData("exe:Setup.bat")]
    [InlineData("exe:..\\Setup.exe")]
    [InlineData("exe:../Setup.exe")]
    [InlineData("exe:sub/Setup.exe")]
    [InlineData("exe:C:Setup.exe")]
    [InlineData("exe:C:\\Windows\\System32\\cmd.exe")]
    [InlineData("exe: Setup.exe")]
    public void AnythingButAPlainExeNameIsRefused(string editor)
    {
        Assert.Null(SetupApp.Resolve(editor, AppFolder));
    }
}
