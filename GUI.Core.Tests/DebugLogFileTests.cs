using RSMods.Util;

namespace RSMods.Core.Tests;

public sealed class DebugLogFileTests
{
    [Fact]
    public void Enabling_creates_an_empty_log_the_dll_can_open()
    {
        using var dir = new TemporaryDirectory();

        DebugLogFile.SetEnabled(dir.Path, true);

        string path = Path.Combine(dir.Path, DebugLogFile.FileName);
        Assert.True(DebugLogFile.IsEnabled(dir.Path));
        Assert.Equal(0, new FileInfo(path).Length);
        // No handle is left open: a writer that denies sharing can open it straight away.
        using var writer = new FileStream(path, FileMode.Open, FileAccess.Write, FileShare.None);
    }

    [Fact]
    public void Enabling_keeps_an_existing_log()
    {
        using var dir = new TemporaryDirectory();
        string path = Path.Combine(dir.Path, DebugLogFile.FileName);
        File.WriteAllText(path, "previous run");

        DebugLogFile.SetEnabled(dir.Path, true);

        Assert.Equal("previous run", File.ReadAllText(path));
    }

    [Fact]
    public void Disabling_removes_the_log_and_tolerates_a_missing_one()
    {
        using var dir = new TemporaryDirectory();
        DebugLogFile.SetEnabled(dir.Path, true);

        DebugLogFile.SetEnabled(dir.Path, false);
        DebugLogFile.SetEnabled(dir.Path, false);

        Assert.False(DebugLogFile.IsEnabled(dir.Path));
    }
}
