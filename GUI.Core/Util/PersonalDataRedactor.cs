#nullable enable
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

namespace RSMods.Core.Util;

public sealed record PersonalDataRedactionCounts(
    int UserPaths,
    int MachineNames,
    int SteamIds,
    int ProfileNames,
    int ProfileSettings,
    int TwitchSettings,
    int EmailAddresses)
{
    public string ToSummary() => string.Join(Environment.NewLine,
    new[]
    {
        "Basic personal-data removal was applied to every text file before it was added to the archive.",
        $"Windows, macOS, and Linux user paths: {UserPaths} replacement(s)",
        $"Machine name: {MachineNames} replacement(s)",
        $"Steam IDs and userdata account IDs: {SteamIds} replacement(s)",
        $"Profile names and remembered IDs: {ProfileNames} replacement(s)",
        $"RSMods.ini profile keys: {ProfileSettings} replacement(s)",
        $"Twitch channel, token, and OAuth values in RSMods.ini: {TwitchSettings} replacement(s)",
        $"E-mail addresses: {EmailAddresses} replacement(s)"
    });
}

public sealed record PersonalDataRedactionResult(string Text, PersonalDataRedactionCounts Counts);

public sealed record ProfileSettingsValues(string? ProfileToLoad, string? RememberedProfileId);

public static class PersonalDataRedactor
{
    private static readonly Regex UserPathPattern = new(
        @"(?<prefix>\b[A-Z]:[\\/]+Users[\\/]+|(?<![\p{L}\p{N}_.-])/Users/|(?<![\p{L}\p{N}_.-])/home/)(?<name>[^\\/\r\n]+)",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    private static readonly Regex SteamIdPattern = new(
        @"(?<!\d)7656119\d{10}(?!\d)",
        RegexOptions.CultureInvariant);
    private static readonly Regex UserdataIdPattern = new(
        @"(?<prefix>\buserdata[\\/]+)\d+(?=[\\/]|[\s""'<>]|$)",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    private static readonly Regex EmailPattern = new(
        @"(?<![\w.+-])[A-Z0-9._%+-]+@[A-Z0-9.-]+\.[A-Z]{2,}(?![\w-])",
        RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
    private static readonly Regex SectionPattern = new(@"^[ \t]*\[(?<name>[^\]]+)\]", RegexOptions.CultureInvariant);
    private static readonly Regex AssignmentPattern = new(
        @"^(?<prefix>[ \t]*(?<key>[^=]+?)[ \t]*=[ \t]*)(?<value>.*)$",
        RegexOptions.CultureInvariant);

    public static ProfileSettingsValues ReadProfileSettings(string text)
    {
        string? profileToLoad = null;
        string? rememberedId = null;
        VisitIniLines(text, (section, line) =>
        {
            Match assignment = AssignmentPattern.Match(line);
            if (!assignment.Success || string.IsNullOrWhiteSpace(assignment.Groups["value"].Value))
                return line;

            string key = assignment.Groups["key"].Value.Trim();
            string value = assignment.Groups["value"].Value.Trim();
            if (key.Equals("ProfileToLoad", StringComparison.OrdinalIgnoreCase))
                profileToLoad = value;
            else if (key.Equals("AutoProfile", StringComparison.OrdinalIgnoreCase))
                rememberedId = value;

            return line;
        });

        return new ProfileSettingsValues(profileToLoad, rememberedId);
    }

    public static PersonalDataRedactionResult Redact(
        string text,
        string? machineName,
        IEnumerable<string>? profileNames = null,
        IEnumerable<string>? profileIds = null,
        bool isRsModsIni = false)
    {
        int userPaths = 0;
        int machineNames = 0;
        int steamIds = 0;
        int profileNameCount = 0;
        int profileSettings = 0;
        int twitchSettings = 0;
        int emailAddresses = 0;

        if (isRsModsIni)
            text = RedactIniSettings(text, ref profileSettings, ref twitchSettings);

        text = ReplaceMatches(UserPathPattern, text, match => $"{match.Groups["prefix"].Value}<user>", ref userPaths);
        text = ReplaceMatches(SteamIdPattern, text, "<steamid>", ref steamIds);
        text = ReplaceMatches(UserdataIdPattern, text, match => $"{match.Groups["prefix"].Value}<steamid>", ref steamIds);

        if (!string.IsNullOrWhiteSpace(machineName))
        {
            string escaped = Regex.Escape(machineName.Trim());
            var machinePattern = new Regex(
                $"(?<![\\p{{L}}\\p{{N}}_-]){escaped}(?![\\p{{L}}\\p{{N}}_-])",
                RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
            text = ReplaceMatches(machinePattern, text, "<machine>", ref machineNames);
        }

        foreach (string profileId in Normalize(profileIds))
            text = ReplaceLiteralToken(text, profileId, "<profile>", ref profileNameCount);
        foreach (string profileName in Normalize(profileNames).OrderByDescending(value => value.Length))
            text = ReplaceLiteralToken(text, profileName, "<profile>", ref profileNameCount);

        text = ReplaceMatches(EmailPattern, text, "<email>", ref emailAddresses);

        return new PersonalDataRedactionResult(text, new PersonalDataRedactionCounts(
            userPaths,
            machineNames,
            steamIds,
            profileNameCount,
            profileSettings,
            twitchSettings,
            emailAddresses));
    }

    private static string RedactIniSettings(string text, ref int profileSettings, ref int twitchSettings)
    {
        int foundProfileSettings = 0;
        int foundTwitchSettings = 0;
        string redacted = VisitIniLines(text, (section, line) =>
        {
            Match assignment = AssignmentPattern.Match(line);
            if (!assignment.Success)
                return line;

            string key = assignment.Groups["key"].Value.Trim();
            string value = assignment.Groups["value"].Value;
            bool isProfileKey = key.Equals("ProfileToLoad", StringComparison.OrdinalIgnoreCase)
                || key.Equals("AutoProfile", StringComparison.OrdinalIgnoreCase);
            if (isProfileKey && !string.IsNullOrWhiteSpace(value))
            {
                foundProfileSettings++;
                return $"{assignment.Groups["prefix"].Value}<profile>";
            }

            bool isTwitchSection = section.Contains("Twitch", StringComparison.OrdinalIgnoreCase);
            bool isTwitchKey = (key.StartsWith("Twitch", StringComparison.OrdinalIgnoreCase)
                    && IsTwitchSensitiveKey(key))
                || IsTwitchCredentialKey(key);
            bool isTwitchSectionKey = isTwitchSection && IsTwitchSensitiveKey(key);
            if ((isTwitchKey || isTwitchSectionKey) && !string.IsNullOrWhiteSpace(value))
            {
                foundTwitchSettings++;
                return $"{assignment.Groups["prefix"].Value}<redacted>";
            }

            return line;
        });

        profileSettings += foundProfileSettings;
        twitchSettings += foundTwitchSettings;
        return redacted;
    }

    private static bool IsTwitchSensitiveKey(string key) =>
        key.Contains("channel", StringComparison.OrdinalIgnoreCase)
        || key.Contains("user", StringComparison.OrdinalIgnoreCase)
        || key.Contains("broadcaster", StringComparison.OrdinalIgnoreCase)
        || key.Contains("token", StringComparison.OrdinalIgnoreCase)
        || key.Contains("oauth", StringComparison.OrdinalIgnoreCase)
        || key.Contains("credential", StringComparison.OrdinalIgnoreCase)
        || key.Contains("secret", StringComparison.OrdinalIgnoreCase);

    private static bool IsTwitchCredentialKey(string key) =>
        key.Equals("AccessToken", StringComparison.OrdinalIgnoreCase)
        || key.Equals("RefreshToken", StringComparison.OrdinalIgnoreCase)
        || key.Equals("OAuth", StringComparison.OrdinalIgnoreCase)
        || key.Equals("OAuthToken", StringComparison.OrdinalIgnoreCase);

    private static string VisitIniLines(string text, Func<string, string, string> visit)
    {
        var output = new StringBuilder(text.Length);
        string section = string.Empty;
        int start = 0;
        while (start < text.Length)
        {
            int end = text.IndexOfAny(['\r', '\n'], start);
            if (end < 0)
                end = text.Length;

            string line = text[start..end];
            int afterLine = end;
            if (afterLine < text.Length && text[afterLine] == '\r')
                afterLine++;
            if (afterLine < text.Length && text[afterLine] == '\n')
                afterLine++;

            Match sectionMatch = SectionPattern.Match(line);
            if (sectionMatch.Success)
                section = sectionMatch.Groups["name"].Value.Trim();

            output.Append(visit(section, line));
            output.Append(text.AsSpan(end, afterLine - end));
            start = afterLine;
        }

        return output.ToString();
    }

    private static string ReplaceLiteralToken(string text, string value, string replacement, ref int count)
    {
        if (string.IsNullOrWhiteSpace(value) || value.Equals(replacement, StringComparison.Ordinal))
            return text;

        string pattern = $"(?<![\\p{{L}}\\p{{N}}_]){Regex.Escape(value)}(?![\\p{{L}}\\p{{N}}_])";
        return ReplaceMatches(new Regex(pattern, RegexOptions.IgnoreCase | RegexOptions.CultureInvariant), text, replacement, ref count);
    }

    private static string ReplaceMatches(Regex pattern, string text, string replacement, ref int count)
    {
        int matches = 0;
        string replaced = pattern.Replace(text, match =>
        {
            matches++;
            return replacement switch
            {
                "<user>" => $"{match.Groups["prefix"].Value}{replacement}",
                "<steamid>" when match.Groups["prefix"].Success => $"{match.Groups["prefix"].Value}{replacement}",
                _ => replacement
            };
        });
        count += matches;
        return replaced;
    }

    private static string ReplaceMatches(Regex pattern, string text, MatchEvaluator replacement, ref int count)
    {
        int matches = 0;
        string replaced = pattern.Replace(text, match =>
        {
            matches++;
            return replacement(match);
        });
        count += matches;
        return replaced;
    }

    private static IReadOnlyList<string> Normalize(IEnumerable<string>? values) =>
        values?.Where(value => !string.IsNullOrWhiteSpace(value))
            .Select(value => value.Trim())
            .Distinct(StringComparer.OrdinalIgnoreCase)
            .ToArray() ?? [];
}
