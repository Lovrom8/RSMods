using System.IO.Compression;
using System.Security.Cryptography;
using System.Text;
using RSMods.Core.Util;

namespace RSMods.Core.Tests;

public sealed class BugReportLogCollectorTests
{
    [Fact]
    public void Archive_redacts_text_and_includes_inventory_and_selected_dumps()
    {
        using var directory = new TemporaryDirectory();
        string gameFolder = Directory.CreateDirectory(directory.File("game")).FullName;
        string dumpFolder = Directory.CreateDirectory(directory.File("CrashDumps")).FullName;
        string guiLog = directory.File("RSMods_crash.log");
        string archivePath = directory.File("RSMods-logs-20261214-120000.zip");
        string steamId = "76561198012345678";
        string email = "alex@example.com";
        byte[] exeBytes = [1, 2, 3, 4, 5];

        File.WriteAllText(Path.Combine(gameFolder, "RSMods_debug.txt"),
            $@"User C:\Users\alice\AppData\Local\RSMods; machine Rig-01; profile Alice Smith; remembered abc123; steam {steamId}; mail {email}");
        File.WriteAllText(Path.Combine(gameFolder, "RSMods.ini"),
            "[Mod Settings]\r\nProfileToLoad=Alice Smith\r\nAutoProfile=abc123\r\n[Twitch]\r\nChannelName=mychannel\r\nOAuthToken=oauth-value\r\n");
        File.WriteAllText(Path.Combine(gameFolder, "Rocksmith.ini"), "[Audio]\r\nEnableMicrophone=0\r\n");
        File.WriteAllText(Path.Combine(gameFolder, "RS_ASIO.ini"), "[Config]\r\nEnableWasapiOutputs=1\r\n");
        File.WriteAllText(Path.Combine(gameFolder, "RS_ASIO-log.txt"), "RS_ASIO started");
        File.WriteAllBytes(Path.Combine(gameFolder, "Rocksmith2014.exe"), exeBytes);
        File.WriteAllBytes(Path.Combine(gameFolder, "avrt.dll"), [7, 8, 9]);
        File.WriteAllBytes(Path.Combine(gameFolder, "songs.psarc"), [10, 11, 12]);
        File.WriteAllBytes(Path.Combine(gameFolder, "Rocksmith2014.exe.dmp"), Encoding.UTF8.GetBytes("dump-content"));
        File.WriteAllBytes(Path.Combine(gameFolder, "rocksmith2014_2026_crash_1.mdmp"), Encoding.UTF8.GetBytes("mini-dump-content"));
        File.WriteAllBytes(Path.Combine(dumpFolder, "Rocksmith2014.exe.123.dmp"), Encoding.UTF8.GetBytes("local-dump-content"));
        File.WriteAllText(guiLog, "GUI failure for C:\\Users\\alice\\AppData\\Local\\RSMods");

        var collector = new BugReportLogCollector();
        BugReportLogCollectionResult result = collector.Collect(new BugReportLogCollectionRequest(
            gameFolder,
            archivePath,
            "2.0.0-test",
            "Rig-01",
            ["Alice Smith"],
            guiLog,
            dumpFolder));

        Assert.Equal(archivePath, result.ZipPath);
        Assert.False(result.NotesIncluded);
        Assert.True(File.Exists(archivePath));
        using var file = File.OpenRead(archivePath);
        using var archive = new ZipArchive(file, ZipArchiveMode.Read);
        string[] entryNames = archive.Entries.Select(entry => entry.FullName).ToArray();
        Assert.Contains("RSMods_debug.txt", entryNames);
        Assert.Contains("RSMods.ini", entryNames);
        Assert.Contains("gui/RSMods_crash.log", entryNames);
        Assert.Contains("game-files.txt", entryNames);
        Assert.Contains("system.txt", entryNames);
        Assert.Contains("dump-files.txt", entryNames);
        Assert.Contains("redaction-summary.txt", entryNames);
        Assert.DoesNotContain(entryNames, name => name.EndsWith(".exe", StringComparison.OrdinalIgnoreCase));
        Assert.DoesNotContain(entryNames, name => name.EndsWith(".dll", StringComparison.OrdinalIgnoreCase));
        Assert.DoesNotContain(entryNames, name => name.EndsWith(".psarc", StringComparison.OrdinalIgnoreCase));
        Assert.Contains("dumps/rocksmith2014_2026_crash_1.mdmp", entryNames);
        Assert.DoesNotContain("dumps/Rocksmith2014.exe.123.dmp", entryNames);
        Assert.DoesNotContain("dumps/Rocksmith2014.exe.dmp", entryNames);
        Assert.Equal("mini-dump-content", ReadEntry(archive.GetEntry("dumps/rocksmith2014_2026_crash_1.mdmp")!));

        string allText = string.Join("\n", archive.Entries
            .Where(entry => !entry.FullName.StartsWith("dumps/", StringComparison.Ordinal))
            .Select(ReadEntry));
        Assert.DoesNotContain(@"C:\Users\alice", allText, StringComparison.OrdinalIgnoreCase);
        Assert.DoesNotContain("Rig-01", allText, StringComparison.OrdinalIgnoreCase);
        Assert.DoesNotContain("Alice Smith", allText, StringComparison.Ordinal);
        Assert.DoesNotContain("abc123", allText, StringComparison.Ordinal);
        Assert.DoesNotContain(steamId, allText, StringComparison.Ordinal);
        Assert.DoesNotContain(email, allText, StringComparison.Ordinal);
        Assert.DoesNotContain("oauth-value", allText, StringComparison.Ordinal);
        Assert.DoesNotContain("dump-content", allText, StringComparison.Ordinal);

        string inventory = ReadEntry(archive.GetEntry("game-files.txt")!);
        string expectedHash = Convert.ToHexString(SHA256.HashData(exeBytes));
        Assert.Contains("Rocksmith2014.exe", inventory);
        Assert.Contains(expectedHash, inventory);
        Assert.Contains("songs.psarc", inventory);

        string dumps = ReadEntry(archive.GetEntry("dump-files.txt")!);
        Assert.Contains("Game folder: Rocksmith2014.exe.dmp (12 bytes) [name only]", dumps);
        Assert.Contains("Game folder: rocksmith2014_2026_crash_1.mdmp (17 bytes) [included]", dumps);
        Assert.Contains("LocalDumps: Rocksmith2014.exe.123.dmp (18 bytes) [name only]", dumps);
        Assert.Contains(BugReportLogCollector.DumpNotRedactedNotice, dumps);
        Assert.Equal(string.Join(Environment.NewLine,
        new[]
        {
            "Basic personal-data removal was applied to every text file before it was added to the archive.",
            "Windows, macOS, and Linux user paths: 2 replacement(s)",
            "Machine name: 1 replacement(s)",
            "Steam IDs and userdata account IDs: 1 replacement(s)",
            "Profile names and remembered IDs: 2 replacement(s)",
            "RSMods.ini profile keys: 2 replacement(s)",
            "Twitch channel, token, and OAuth values in RSMods.ini: 2 replacement(s)",
            "E-mail addresses: 1 replacement(s)",
            BugReportLogCollector.DumpNotRedactedNotice
        }), result.RedactionSummary);
        Assert.Contains("RSMods.ini profile keys: 2 replacement(s)", ReadEntry(archive.GetEntry("redaction-summary.txt")!));
    }

    [WindowsFact]
    public void A_locked_log_is_not_a_collection_failure()
    {
        using var directory = new TemporaryDirectory();
        string gameFolder = Directory.CreateDirectory(directory.File("game")).FullName;
        string logPath = Path.Combine(gameFolder, "RSMods_debug.txt");
        string archivePath = directory.File("RSMods-logs-locked.zip");
        File.WriteAllText(logPath, "held by the game");
        using var exclusive = new FileStream(logPath, FileMode.Open, FileAccess.ReadWrite, FileShare.None);

        var collector = new BugReportLogCollector();
        BugReportLogCollectionResult result = collector.Collect(new BugReportLogCollectionRequest(
            gameFolder,
            archivePath,
            "2.0.0-test"));

        Assert.True(result.NotesIncluded);
        using var file = File.OpenRead(archivePath);
        using var archive = new ZipArchive(file, ZipArchiveMode.Read);
        Assert.DoesNotContain("RSMods_debug.txt", archive.Entries.Select(entry => entry.FullName));
        string notes = ReadEntry(archive.GetEntry("collector-notes.txt")!);
        Assert.Contains("Could not read RSMods_debug.txt", notes);
        Assert.Contains("locked or access was denied", notes);
    }

    [Fact]
    public void Dump_is_dropped_when_compressed_archive_would_exceed_cap()
    {
        using var directory = new TemporaryDirectory();
        string gameFolder = Directory.CreateDirectory(directory.File("game")).FullName;
        string dumpFolder = Directory.CreateDirectory(directory.File("CrashDumps")).FullName;
        string archivePath = directory.File("RSMods-logs-large-dump.zip");
        byte[] largeDump = new byte[(int)BugReportLogCollector.MaxArchiveBytes + 1];
        new Random(1234).NextBytes(largeDump);
        File.WriteAllBytes(Path.Combine(gameFolder, "rocksmith2014_2026_crash_1.mdmp"), largeDump);

        var collector = new BugReportLogCollector();
        collector.Collect(new BugReportLogCollectionRequest(
            gameFolder,
            archivePath,
            "2.0.0-test",
            LocalDumpsFolder: dumpFolder));

        using var file = File.OpenRead(archivePath);
        using var archive = new ZipArchive(file, ZipArchiveMode.Read);
        Assert.True(file.Length <= BugReportLogCollector.MaxArchiveBytes);
        Assert.DoesNotContain(archive.Entries, entry => entry.FullName.StartsWith("dumps/", StringComparison.Ordinal));
        Assert.Contains("rocksmith2014_2026_crash_1.mdmp", ReadEntry(archive.GetEntry("dump-files.txt")!));
        Assert.Contains("too large for the archive cap", ReadEntry(archive.GetEntry("dump-files.txt")!));
    }

    private static string ReadEntry(ZipArchiveEntry entry)
    {
        using Stream stream = entry.Open();
        using var reader = new StreamReader(stream, Encoding.UTF8);
        return reader.ReadToEnd();
    }

    [Fact]
    public void Archive_lists_every_installed_plugin_with_its_switch()
    {
        using var directory = new TemporaryDirectory();
        string gameFolder = Directory.CreateDirectory(directory.File("game")).FullName;
        foreach (string id in new[] { "DropPedal", "Metronome2" })
        {
            string folder = Directory.CreateDirectory(Path.Combine(gameFolder, "RSMods", "Plugins", id)).FullName;
            File.WriteAllText(Path.Combine(folder, $"{id}.dll"), $"{id} build");
        }
        File.WriteAllText(Path.Combine(gameFolder, "RSMods.ini"), "[Plugins]\r\nDropPedal=on\r\n");
        string archivePath = directory.File("logs.zip");

        new BugReportLogCollector().Collect(new BugReportLogCollectionRequest(gameFolder, archivePath, "2.0.0-test"));

        using var archive = ZipFile.OpenRead(archivePath);
        string[] lines = ReadEntry(archive.GetEntry("plugins.txt")!).Split(Environment.NewLine);
        Assert.Equal(2, lines.Length);
        Assert.StartsWith("on  DropPedal, not verified, SHA-256 ", lines[0]);
        Assert.StartsWith("off Metronome2, not verified, SHA-256 ", lines[1]);
    }

    [Fact]
    public void Archive_says_when_no_plugins_are_installed()
    {
        using var directory = new TemporaryDirectory();
        string gameFolder = Directory.CreateDirectory(directory.File("game")).FullName;
        string archivePath = directory.File("logs.zip");

        new BugReportLogCollector().Collect(new BugReportLogCollectionRequest(gameFolder, archivePath, "2.0.0-test"));

        using var archive = ZipFile.OpenRead(archivePath);
        Assert.Equal("No plugins are installed.", ReadEntry(archive.GetEntry("plugins.txt")!));
    }
}
