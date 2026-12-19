#nullable enable
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security;

namespace RSMods.Core.Util;

public sealed record CrashDumpFile(string Label, string Path, string Name, long Length, DateTime ModifiedUtc);

/// <summary>
/// Every dump found by name, the ones that go into the archive, and the newest WER dump
/// that was left out for size.
/// </summary>
public sealed record CrashDumpSelection(
    IReadOnlyList<CrashDumpFile> All,
    IReadOnlyList<CrashDumpFile> Included,
    CrashDumpFile? SkippedTooLarge,
    IReadOnlyList<string> Notes);

public static class CrashDumpSelector
{
    public const long MaxLocalDumpBytes = 64L * 1024 * 1024;
    public const string GameLabel = "Game folder";
    public const string LocalDumpsLabel = "LocalDumps";

    // Missing or unreadable folders (macOS, Proton prefixes, no crash yet) just yield nothing.
    public static CrashDumpSelection Select(string? gameFolder, string? localDumpsFolder)
    {
        var notes = new List<string>();
        List<CrashDumpFile> game = List(gameFolder, GameLabel, notes);
        List<CrashDumpFile> local = List(localDumpsFolder, LocalDumpsLabel, notes)
            .Where(file => file.Name.StartsWith("Rocksmith2014", StringComparison.OrdinalIgnoreCase))
            .ToList();

        var included = new List<CrashDumpFile>();
        CrashDumpFile? skipped = null;

        CrashDumpFile? minidump = Newest(game.Where(file => IsGameMinidump(file.Name)));
        if (minidump is not null)
            included.Add(minidump);

        CrashDumpFile? werDump = Newest(local.Where(file => IsWerDump(file.Name)));
        if (werDump is not null)
        {
            if (werDump.Length <= MaxLocalDumpBytes)
                included.Add(werDump);
            else
                skipped = werDump;
        }

        return new CrashDumpSelection(game.Concat(local).ToList(), included, skipped, notes);
    }

    // Case-insensitive on purpose: a case-sensitive file system must still find the game's file.
    public static bool IsGameMinidump(string name) =>
        name.StartsWith("rocksmith2014_", StringComparison.OrdinalIgnoreCase) &&
        name.EndsWith(".mdmp", StringComparison.OrdinalIgnoreCase) &&
        name.Contains("_crash_", StringComparison.OrdinalIgnoreCase);

    public static bool IsWerDump(string name) =>
        name.StartsWith("Rocksmith2014.exe.", StringComparison.OrdinalIgnoreCase) &&
        name.EndsWith(".dmp", StringComparison.OrdinalIgnoreCase);

    private static CrashDumpFile? Newest(IEnumerable<CrashDumpFile> files) => files
        .OrderByDescending(file => file.ModifiedUtc)
        .ThenBy(file => file.Name, StringComparer.Ordinal)
        .FirstOrDefault();

    private static List<CrashDumpFile> List(string? folder, string label, List<string> notes)
    {
        var files = new List<CrashDumpFile>();
        if (string.IsNullOrWhiteSpace(folder) || !Directory.Exists(folder))
            return files;

        try
        {
            foreach (string path in Directory.EnumerateFiles(folder, "*", SearchOption.TopDirectoryOnly))
            {
                string name = Path.GetFileName(path);
                string extension = Path.GetExtension(name);
                bool isDump = extension.Equals(".dmp", StringComparison.OrdinalIgnoreCase) ||
                    extension.Equals(".mdmp", StringComparison.OrdinalIgnoreCase);
                if (!isDump)
                    continue;

                try
                {
                    var info = new FileInfo(path);
                    files.Add(new CrashDumpFile(label, path, name, info.Length, info.LastWriteTimeUtc));
                }
                catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or SecurityException)
                {
                    notes.Add($"Could not read the size of a dump file in {label}.");
                }
            }
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or SecurityException)
        {
            notes.Add($"Could not list dump file names in {label}.");
        }

        return files;
    }
}
