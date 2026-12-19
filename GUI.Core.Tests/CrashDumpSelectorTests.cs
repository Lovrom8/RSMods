using RSMods.Core.Util;

namespace RSMods.Core.Tests;

public sealed class CrashDumpSelectorTests
{
    private static void Write(string folder, string name, long length, DateTime modifiedUtc)
    {
        string path = Path.Combine(folder, name);
        using (var stream = new FileStream(path, FileMode.Create))
            stream.SetLength(length);
        File.SetLastWriteTimeUtc(path, modifiedUtc);
    }

    private static readonly DateTime Base = new(2026, 12, 19, 10, 0, 0, DateTimeKind.Utc);

    [Fact]
    public void Newest_dump_wins_across_types()
    {
        using var directory = new TemporaryDirectory();
        string game = Directory.CreateDirectory(directory.File("game")).FullName;
        string local = Directory.CreateDirectory(directory.File("CrashDumps")).FullName;
        Write(game, "rocksmith2014_1_crash_1.mdmp", 10, Base);
        Write(local, "Rocksmith2014.exe.2.dmp", 10, Base.AddMinutes(3));

        CrashDumpSelection selection = CrashDumpSelector.Select(game, local);

        Assert.Equal("Rocksmith2014.exe.2.dmp", Assert.Single(selection.Included).Name);
        Assert.Null(selection.SkippedTooLarge);
    }

    [Fact]
    public void Same_crash_within_120_seconds_keeps_only_the_smaller_dump()
    {
        using var directory = new TemporaryDirectory();
        string game = Directory.CreateDirectory(directory.File("game")).FullName;
        string local = Directory.CreateDirectory(directory.File("CrashDumps")).FullName;
        Write(game, "rocksmith2014_1_crash_1.mdmp", 10, Base);
        Write(local, "Rocksmith2014.exe.2.dmp", 20, Base.AddSeconds(120));

        CrashDumpSelection selection = CrashDumpSelector.Select(game, local);

        Assert.Equal("rocksmith2014_1_crash_1.mdmp", Assert.Single(selection.Included).Name);
    }

    [Fact]
    public void Newest_dump_at_16_MiB_is_included()
    {
        using var directory = new TemporaryDirectory();
        string local = Directory.CreateDirectory(directory.File("CrashDumps")).FullName;
        Write(local, "Rocksmith2014.exe.2.dmp", CrashDumpSelector.MaxDumpBytes, Base);

        CrashDumpSelection selection = CrashDumpSelector.Select(null, local);

        Assert.Equal("Rocksmith2014.exe.2.dmp", Assert.Single(selection.Included).Name);
        Assert.Null(selection.SkippedTooLarge);
    }

    [Fact]
    public void Oversized_newest_wer_falls_back_to_minidump()
    {
        using var directory = new TemporaryDirectory();
        string game = Directory.CreateDirectory(directory.File("game")).FullName;
        string local = Directory.CreateDirectory(directory.File("CrashDumps")).FullName;
        Write(game, "rocksmith2014_1_crash_1.mdmp", 10, Base);
        Write(local, "Rocksmith2014.exe.2.dmp", CrashDumpSelector.MaxDumpBytes + 1, Base.AddMinutes(3));

        CrashDumpSelection selection = CrashDumpSelector.Select(game, local);

        Assert.Equal("rocksmith2014_1_crash_1.mdmp", Assert.Single(selection.Included).Name);
        Assert.Null(selection.SkippedTooLarge);
    }

    [Fact]
    public void Oversized_newest_dump_falls_back_to_newest_minidump_even_when_older()
    {
        using var directory = new TemporaryDirectory();
        string game = Directory.CreateDirectory(directory.File("game")).FullName;
        string local = Directory.CreateDirectory(directory.File("CrashDumps")).FullName;
        Write(game, "rocksmith2014_1_crash_1.mdmp", 10, Base);
        Write(local, "Rocksmith2014.exe.2.dmp", CrashDumpSelector.MaxDumpBytes + 1, Base.AddMinutes(3));

        CrashDumpSelection selection = CrashDumpSelector.Select(game, local);

        Assert.Equal("rocksmith2014_1_crash_1.mdmp", Assert.Single(selection.Included).Name);
    }

    [Fact]
    public void If_no_dump_fits_it_is_marked_too_large()
    {
        using var directory = new TemporaryDirectory();
        string game = Directory.CreateDirectory(directory.File("game")).FullName;
        string local = Directory.CreateDirectory(directory.File("CrashDumps")).FullName;
        Write(game, "rocksmith2014_1_crash_1.mdmp", CrashDumpSelector.MaxDumpBytes + 1, Base);
        Write(local, "Rocksmith2014.exe.2.dmp", CrashDumpSelector.MaxDumpBytes + 1, Base.AddMinutes(3));

        CrashDumpSelection selection = CrashDumpSelector.Select(game, local);

        Assert.Empty(selection.Included);
        Assert.Equal("Rocksmith2014.exe.2.dmp", selection.SkippedTooLarge!.Name);
        Assert.Equal(2, selection.All.Count);
    }

    [Fact]
    public void Same_crash_keeps_smaller_wer_when_it_is_smaller()
    {
        using var directory = new TemporaryDirectory();
        string game = Directory.CreateDirectory(directory.File("game")).FullName;
        string local = Directory.CreateDirectory(directory.File("CrashDumps")).FullName;
        Write(game, "rocksmith2014_1_crash_1.mdmp", 20, Base);
        Write(local, "Rocksmith2014.exe.2.dmp", 10, Base.AddSeconds(30));

        CrashDumpSelection selection = CrashDumpSelector.Select(game, local);

        Assert.Equal("Rocksmith2014.exe.2.dmp", Assert.Single(selection.Included).Name);
    }

    [Fact]
    public void Missing_folders_yield_no_dumps_and_no_exception()
    {
        using var directory = new TemporaryDirectory();

        CrashDumpSelection selection = CrashDumpSelector.Select(
            directory.File("no-game"), directory.File("no-crashdumps"));

        Assert.Empty(selection.All);
        Assert.Empty(selection.Included);
        Assert.Null(selection.SkippedTooLarge);
        Assert.Empty(selection.Notes);
        Assert.Empty(CrashDumpSelector.Select(null, "").All);
    }
}
