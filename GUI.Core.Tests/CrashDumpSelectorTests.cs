using RSMods.Core.Util;

namespace RSMods.Core.Tests;

public sealed class CrashDumpSelectorTests
{
    private static string Write(string folder, string name, int length, DateTime modifiedUtc)
    {
        string path = Path.Combine(folder, name);
        File.WriteAllBytes(path, new byte[length]);
        File.SetLastWriteTimeUtc(path, modifiedUtc);
        return path;
    }

    private static readonly DateTime Base = new(2026, 12, 19, 10, 0, 0, DateTimeKind.Utc);

    [Fact]
    public void Newest_minidump_by_modified_time_wins_not_by_name()
    {
        using var directory = new TemporaryDirectory();
        string game = Directory.CreateDirectory(directory.File("game")).FullName;
        Write(game, "rocksmith2014_9_crash_9.mdmp", 10, Base);
        Write(game, "rocksmith2014_1_crash_1.mdmp", 10, Base.AddHours(1));
        Write(game, "other.mdmp", 10, Base.AddHours(5));

        CrashDumpSelection selection = CrashDumpSelector.Select(game, null);

        CrashDumpFile only = Assert.Single(selection.Included);
        Assert.Equal("rocksmith2014_1_crash_1.mdmp", only.Name);
        Assert.Equal(3, selection.All.Count);
        Assert.Null(selection.SkippedTooLarge);
    }

    [Fact]
    public void Newest_wer_dump_wins_and_the_size_cap_is_inclusive()
    {
        using var directory = new TemporaryDirectory();
        string local = Directory.CreateDirectory(directory.File("CrashDumps")).FullName;
        Write(local, "Rocksmith2014.exe.1.dmp", 5, Base.AddHours(2));
        string atCap = Path.Combine(local, "Rocksmith2014.exe.2.dmp");
        using (var stream = new FileStream(atCap, FileMode.Create))
            stream.SetLength(CrashDumpSelector.MaxLocalDumpBytes);
        File.SetLastWriteTimeUtc(atCap, Base.AddHours(3));

        CrashDumpSelection selection = CrashDumpSelector.Select(null, local);

        Assert.Equal("Rocksmith2014.exe.2.dmp", Assert.Single(selection.Included).Name);
        Assert.Null(selection.SkippedTooLarge);
    }

    [Fact]
    public void A_wer_dump_one_byte_over_the_cap_is_skipped_and_not_replaced_by_an_older_one()
    {
        using var directory = new TemporaryDirectory();
        string local = Directory.CreateDirectory(directory.File("CrashDumps")).FullName;
        Write(local, "Rocksmith2014.exe.1.dmp", 5, Base);
        string over = Path.Combine(local, "Rocksmith2014.exe.2.dmp");
        using (var stream = new FileStream(over, FileMode.Create))
            stream.SetLength(CrashDumpSelector.MaxLocalDumpBytes + 1);
        File.SetLastWriteTimeUtc(over, Base.AddHours(1));

        CrashDumpSelection selection = CrashDumpSelector.Select(null, local);

        Assert.Empty(selection.Included);
        Assert.NotNull(selection.SkippedTooLarge);
        Assert.Equal("Rocksmith2014.exe.2.dmp", selection.SkippedTooLarge!.Name);
        Assert.Equal(CrashDumpSelector.MaxLocalDumpBytes + 1, selection.SkippedTooLarge.Length);
        Assert.Equal(2, selection.All.Count);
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

    [Fact]
    public void Both_kinds_present_are_both_included()
    {
        using var directory = new TemporaryDirectory();
        string game = Directory.CreateDirectory(directory.File("game")).FullName;
        string local = Directory.CreateDirectory(directory.File("CrashDumps")).FullName;
        Write(game, "Rocksmith2014_x_CRASH_y.MDMP", 10, Base);
        Write(local, "Rocksmith2014.exe.7.dmp", 10, Base);
        Write(local, "unrelated.dmp", 10, Base.AddHours(9));

        CrashDumpSelection selection = CrashDumpSelector.Select(game, local);

        string[] expected = ["Rocksmith2014.exe.7.dmp", "Rocksmith2014_x_CRASH_y.MDMP"];
        Assert.Equal(expected, selection.Included.Select(file => file.Name).Order(StringComparer.Ordinal).ToArray());
        Assert.DoesNotContain(selection.All, file => file.Name == "unrelated.dmp");
    }

    [Fact]
    public void Only_a_minidump_present_includes_just_that()
    {
        using var directory = new TemporaryDirectory();
        string game = Directory.CreateDirectory(directory.File("game")).FullName;
        string local = Directory.CreateDirectory(directory.File("CrashDumps")).FullName;
        Write(game, "rocksmith2014_1_crash_1.mdmp", 10, Base);

        CrashDumpSelection selection = CrashDumpSelector.Select(game, local);

        Assert.Equal("rocksmith2014_1_crash_1.mdmp", Assert.Single(selection.Included).Name);
        Assert.Null(selection.SkippedTooLarge);
    }
}
