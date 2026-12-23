#nullable enable
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security;
using System.Security.Cryptography;
using System.Text;
using RSMods.Core.Settings;

namespace RSMods.Core.Util;

public sealed record BugReportLogCollectionRequest(
    string GameFolder,
    string OutputPath,
    string GuiVersion,
    string? MachineName = null,
    IReadOnlyCollection<string>? ProfileNames = null,
    string? GuiLogPath = null,
    string? LocalDumpsFolder = null,
    bool ProfileNamesUnavailable = false);

public sealed record BugReportLogCollectionResult(
    string ZipPath,
    string RedactionSummary,
    bool NotesIncluded);

public sealed class BugReportLogCollector
{
    public const string DumpNotRedactedNotice = "Crash dumps are memory snapshots and are not redacted.";
    public const long MaxArchiveBytes = 19_900_000;

    private const string MissingDebugLogNote =
        "RSMods_debug.txt does not exist, so RSMods did not log. " +
        "Create an empty RSMods_debug.txt next to Rocksmith2014.exe, then reproduce the problem.";
    private static readonly string[] AdditionalGameTextFiles =
    [
        "RSMods.log",
        "Rocksmith.ini",
        "RS_ASIO.ini",
        "RS_ASIO-log.txt"
    ];
    private static readonly HashSet<string> HashedFileNames = new(StringComparer.OrdinalIgnoreCase)
    {
        "xinput1_3.dll",
        "RS_ASIO.dll",
        "avrt.dll",
        "dinput8.dll",
        "Rocksmith2014.exe"
    };

    private sealed record TextEntry(string ArchiveName, string Content, bool IsRsModsIni = false);
    private sealed record BinaryEntry(string ArchiveName, CrashDumpFile Source, FileStream Stream);
    private sealed record RedactedEntries(List<TextEntry> Entries, PersonalDataRedactionCounts Counts);

    public BugReportLogCollectionResult Collect(BugReportLogCollectionRequest request)
    {
        ArgumentNullException.ThrowIfNull(request);
        if (string.IsNullOrWhiteSpace(request.GameFolder))
            throw new DirectoryNotFoundException("The configured Rocksmith folder could not be found.");
        if (!Directory.Exists(request.GameFolder))
            throw new DirectoryNotFoundException("The configured Rocksmith folder could not be found.");
        if (string.IsNullOrWhiteSpace(request.OutputPath))
            throw new ArgumentException("Choose a destination for the log archive.", nameof(request));

        string gameFolder = Path.GetFullPath(request.GameFolder);
        string outputPath = Path.GetFullPath(request.OutputPath);
        string? outputFolder = Path.GetDirectoryName(outputPath);
        if (string.IsNullOrEmpty(outputFolder))
            throw new ArgumentException("Choose a destination folder for the log archive.", nameof(request));

        var profileNames = request.ProfileNames?.Where(name => !string.IsNullOrWhiteSpace(name)).ToList() ?? [];
        var profileIds = new List<string>();
        var notes = new List<string>();
        List<TextEntry> entries = ReadTextFiles(request, gameFolder, profileNames, profileIds, notes);
        string dumpsFolder = request.LocalDumpsFolder ?? Path.Combine(
            Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "CrashDumps");
        CrashDumpSelection dumps = CrashDumpSelector.Select(gameFolder, dumpsFolder);
        notes.AddRange(dumps.Notes);
        var binaries = OpenDumps(dumps, notes);
        try
        {
            entries.Add(new TextEntry("game-files.txt", BuildFileInventory(gameFolder, notes)));
            entries.Add(new TextEntry("plugins.txt", BuildPluginList(gameFolder)));
            entries.Add(new TextEntry("system.txt", BuildSystemSummary(request.GuiVersion)));
            entries.Add(new TextEntry("dump-files.txt", BuildDumpList(dumps, binaries, null)));
            if (notes.Count > 0)
                entries.Add(new TextEntry("collector-notes.txt", string.Join(Environment.NewLine, notes)));

            RedactedEntries redacted = RedactEntries(entries, request, profileNames, profileIds);
            string summary = redacted.Counts.ToSummary();
            string safeSummary = PersonalDataRedactor.Redact(
                summary,
                request.MachineName,
                profileNames,
                profileIds).Text + Environment.NewLine + DumpNotRedactedNotice;
            redacted.Entries.Add(new TextEntry("redaction-summary.txt", safeSummary));

            Directory.CreateDirectory(outputFolder);
            string temporaryPath = Path.Combine(outputFolder, $".{Path.GetFileName(outputPath)}.{Guid.NewGuid():N}.tmp");
            try
            {
                WriteArchive(temporaryPath, redacted.Entries, binaries);
                if (new FileInfo(temporaryPath).Length > MaxArchiveBytes && binaries.Count > 0)
                {
                    File.Delete(temporaryPath);
                    BinaryEntry dropped = binaries[0];
                    dropped.Stream.Dispose();
                    string capNote = $"{dropped.Source.Name} [name only] too large for the archive cap";
                    notes.Add(capNote);
                    binaries.Clear();
                    redacted.Entries.RemoveAll(entry => entry.ArchiveName == "dump-files.txt");
                    redacted.Entries.RemoveAll(entry => entry.ArchiveName == "collector-notes.txt");
                    redacted.Entries.Add(new TextEntry("dump-files.txt", BuildDumpList(dumps, binaries, dropped.Source)));
                    if (notes.Count > 0)
                    {
                        string capNotes = string.Join(Environment.NewLine, notes);
                        redacted.Entries.Add(new TextEntry("collector-notes.txt", capNotes));
                    }

                    RedactedEntries capRedacted = RedactEntries(
                        redacted.Entries,
                        request,
                        profileNames,
                        profileIds);
                    redacted.Entries.Clear();
                    redacted.Entries.AddRange(capRedacted.Entries);

                    WriteArchive(temporaryPath, redacted.Entries, binaries);
                }

                if (new FileInfo(temporaryPath).Length > MaxArchiveBytes)
                    throw new InvalidDataException("The collected log archive exceeds the 19.9 MB size limit.");
                File.Move(temporaryPath, outputPath, overwrite: true);
            }
            catch
            {
                if (File.Exists(temporaryPath))
                    File.Delete(temporaryPath);
                throw;
            }

            return new BugReportLogCollectionResult(outputPath, safeSummary, notes.Count > 0);
        }
        finally
        {
            foreach (BinaryEntry binary in binaries)
                binary.Stream.Dispose();
        }
    }

    // Opened up front so a locked dump becomes a note instead of a failed collection.
    private static List<BinaryEntry> OpenDumps(CrashDumpSelection dumps, List<string> notes)
    {
        var opened = new List<BinaryEntry>();
        foreach (CrashDumpFile dump in dumps.Included)
        {
            try
            {
                var stream = new FileStream(dump.Path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
                opened.Add(new BinaryEntry("dumps/" + dump.Name, dump, stream));
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or SecurityException)
            {
                notes.Add($"Could not read {EscapeField(dump.Name)} because another process has it locked or access was denied.");
            }
        }

        return opened;
    }

    private static List<TextEntry> ReadTextFiles(
        BugReportLogCollectionRequest request,
        string gameFolder,
        List<string> profileNames,
        List<string> profileIds,
        List<string> notes)
    {
        var entries = new List<TextEntry>();
        if (request.ProfileNamesUnavailable)
        {
            notes.Add(
                "Profile names could not be read for redaction. " +
                "ProfileToLoad and AutoProfile values in RSMods.ini are still removed.");
        }

        string settingsPath = Path.Combine(gameFolder, "RSMods.ini");
        string? settingsText = ReadTextIfPresent(settingsPath, "RSMods.ini", notes);
        if (settingsText is not null)
        {
            ProfileSettingsValues profileSettings = PersonalDataRedactor.ReadProfileSettings(settingsText);
            if (!string.IsNullOrWhiteSpace(profileSettings.ProfileToLoad))
                profileNames.Add(profileSettings.ProfileToLoad);
            if (!string.IsNullOrWhiteSpace(profileSettings.RememberedProfileId))
                profileIds.Add(profileSettings.RememberedProfileId);
            entries.Add(new TextEntry("RSMods.ini", settingsText, IsRsModsIni: true));
        }

        string debugLogPath = Path.Combine(gameFolder, "RSMods_debug.txt");
        if (!File.Exists(debugLogPath))
        {
            notes.Add(MissingDebugLogNote);
        }
        else
        {
            AddTextIfPresent(entries, debugLogPath, "RSMods_debug.txt", notes);
        }

        foreach (string fileName in AdditionalGameTextFiles)
            AddTextIfPresent(entries, Path.Combine(gameFolder, fileName), fileName, notes);

        if (!string.IsNullOrWhiteSpace(request.GuiLogPath))
            AddTextIfPresent(entries, request.GuiLogPath, "gui/RSMods_crash.log", notes);

        return entries;
    }

    private static RedactedEntries RedactEntries(
        IEnumerable<TextEntry> entries,
        BugReportLogCollectionRequest request,
        IReadOnlyCollection<string> profileNames,
        IReadOnlyCollection<string> profileIds)
    {
        var redactedEntries = new List<TextEntry>();
        var counts = new PersonalDataRedactionCounts(0, 0, 0, 0, 0, 0, 0);
        foreach (TextEntry entry in entries)
        {
            PersonalDataRedactionResult redacted = PersonalDataRedactor.Redact(
                entry.Content,
                request.MachineName,
                profileNames,
                profileIds,
                entry.IsRsModsIni);
            counts = AddCounts(counts, redacted.Counts);
            redactedEntries.Add(entry with { Content = redacted.Text });
        }

        return new RedactedEntries(redactedEntries, counts);
    }

    private static PersonalDataRedactionCounts AddCounts(
        PersonalDataRedactionCounts left,
        PersonalDataRedactionCounts right) => new(
        left.UserPaths + right.UserPaths,
        left.MachineNames + right.MachineNames,
        left.SteamIds + right.SteamIds,
        left.ProfileNames + right.ProfileNames,
        left.ProfileSettings + right.ProfileSettings,
        left.TwitchSettings + right.TwitchSettings,
        left.EmailAddresses + right.EmailAddresses);

    private static void WriteArchive(string path, IEnumerable<TextEntry> entries, IEnumerable<BinaryEntry> binaries)
    {
        using var output = new FileStream(path, FileMode.CreateNew, FileAccess.Write, FileShare.None);
        using var archive = new ZipArchive(output, ZipArchiveMode.Create);
        foreach (TextEntry entry in entries)
        {
            ZipArchiveEntry zipEntry = archive.CreateEntry(entry.ArchiveName, CompressionLevel.SmallestSize);
            using Stream stream = zipEntry.Open();
            using var writer = new StreamWriter(stream, new UTF8Encoding(encoderShouldEmitUTF8Identifier: false));
            writer.Write(entry.Content);
        }

        foreach (BinaryEntry binary in binaries)
        {
            ZipArchiveEntry zipEntry = archive.CreateEntry(binary.ArchiveName, CompressionLevel.SmallestSize);
            using Stream stream = zipEntry.Open();
            binary.Stream.CopyTo(stream);
        }
    }

    private static void AddTextIfPresent(List<TextEntry> entries, string path, string archiveName, List<string> notes)
    {
        string? content = ReadTextIfPresent(path, Path.GetFileName(path), notes);
        if (content is not null)
            entries.Add(new TextEntry(archiveName, content));
    }

    private static string? ReadTextIfPresent(string path, string displayName, List<string> notes)
    {
        if (!File.Exists(path))
            return null;

        try
        {
            using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            using var reader = new StreamReader(stream, Encoding.UTF8, detectEncodingFromByteOrderMarks: true);
            return reader.ReadToEnd();
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or SecurityException)
        {
            notes.Add($"Could not read {displayName} because another process has it locked or access was denied.");
            return null;
        }
    }

    private static string BuildFileInventory(string gameFolder, List<string> notes)
    {
        var output = new StringBuilder();
        output.AppendLine("Name\tSize (bytes)\tModified UTC\tSHA-256");
        string[] files;
        try
        {
            files = Directory.EnumerateFiles(gameFolder, "*", SearchOption.TopDirectoryOnly)
                .OrderBy(path => Path.GetFileName(path), StringComparer.OrdinalIgnoreCase)
                .ToArray();
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or SecurityException)
        {
            notes.Add("Could not list the top level of the configured game folder.");
            return output.ToString();
        }

        foreach (string path in files)
        {
            string name = Path.GetFileName(path);
            if (Path.GetExtension(name).Equals(".dmp", StringComparison.OrdinalIgnoreCase))
                continue;

            try
            {
                var file = new FileInfo(path);
                bool needsHash = HashedFileNames.Contains(name);
                string hash = needsHash ? HashSharedFile(path, notes) ?? "unavailable" : string.Empty;
                output.Append(EscapeField(name));
                output.Append('\t');
                output.Append(file.Length);
                output.Append('\t');
                output.Append(file.LastWriteTimeUtc.ToString("yyyy-MM-ddTHH:mm:ssZ", System.Globalization.CultureInfo.InvariantCulture));
                output.Append('\t');
                output.AppendLine(hash);
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or SecurityException)
            {
                notes.Add($"Could not list {EscapeField(name)} in the game folder inventory.");
            }
        }

        return output.ToString();
    }

    private static string? HashSharedFile(string path, List<string> notes)
    {
        try
        {
            using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
            return Convert.ToHexString(SHA256.HashData(stream));
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or SecurityException)
        {
            notes.Add($"Could not hash {Path.GetFileName(path)} because another process has it locked or access was denied.");
            return null;
        }
    }

    private static string BuildDumpList(
        CrashDumpSelection dumps,
        IReadOnlyCollection<BinaryEntry> included,
        CrashDumpFile? skippedForArchiveCap)
    {
        var output = new StringBuilder();
        output.AppendLine("Includes at most one dump for the newest crash under dumps/. Other dumps are listed by name only.");
        output.AppendLine(DumpNotRedactedNotice);
        if (dumps.All.Count == 0)
        {
            output.AppendLine("No dump files found.");
            return output.ToString();
        }

        var includedPaths = new HashSet<string>(included.Select(entry => entry.Source.Path), StringComparer.Ordinal);
        foreach (CrashDumpFile dump in dumps.All.OrderBy(dump => dump.Label, StringComparer.Ordinal)
                     .ThenBy(dump => dump.Name, StringComparer.OrdinalIgnoreCase))
        {
            string state = includedPaths.Contains(dump.Path)
                ? "included"
                : skippedForArchiveCap?.Path == dump.Path
                    ? "too large for the archive cap"
                : dumps.SkippedTooLarge is not null && dumps.SkippedTooLarge.Path == dump.Path
                    ? "too large for the archive cap"
                    : "name only";
            string line = $"{dump.Label}: {EscapeField(dump.Name)} ({dump.Length} bytes)";
            if (skippedForArchiveCap?.Path == dump.Path || dumps.SkippedTooLarge?.Path == dump.Path)
                output.AppendLine($"{line} [name only] too large for the archive cap");
            else
                output.AppendLine($"{line} [{state}]");
        }

        return output.ToString();
    }

    // Every installed plugin, switched on or not, so a report shows what else may have run in the game.
    private static string BuildPluginList(string gameFolder)
    {
        IReadOnlyList<InstalledPlugin> plugins = PluginCatalog.List(gameFolder);
        if (plugins.Count == 0)
            return "No plugins are installed.";

        return string.Join(Environment.NewLine,
            plugins.Select(plugin => $"{(plugin.Enabled ? "on " : "off")} {PluginCatalog.Describe(plugin)}"));
    }

    private static string BuildSystemSummary(string guiVersion) => string.Join(Environment.NewLine,
    new[]
    {
        $"Collected UTC: {DateTimeOffset.UtcNow:yyyy-MM-ddTHH:mm:ssZ}",
        $"Operating system: {RuntimeInformation.OSDescription} ({RuntimeInformation.OSArchitecture})",
        $"RSMods GUI version: {guiVersion}"
    });

    private static string EscapeField(string value) => value
        .Replace('\t', ' ')
        .Replace('\r', ' ')
        .Replace('\n', ' ');
}
