#nullable enable
using System;
using System.Collections.Generic;
using System.Text;
using RS2014_Mod_Installer.Core;

namespace RSMods.Core.Util
{
    /// <summary>What a bug report says about the reporter's setup.</summary>
    public sealed record IssueReportInput(
        string OperatingSystem,
        string RsModsBuild,
        string RocksmithBuild,
        IReadOnlyList<string> RsAsioFilesPresent,
        IReadOnlyList<string> RsAsioFilesMissing,
        IReadOnlyList<string>? Plugins = null);

    /// <summary>The "Report an issue" button's GitHub issue: a template to fill in, then the reporter's setup.</summary>
    public static class IssueReport
    {
        public const string NewIssueUrl = "https://github.com/Lovrom8/RSMods/issues/new";

        public static string Url(IssueReportInput input) =>
            $"{NewIssueUrl}?body={Uri.EscapeDataString(Body(input))}";

        public static string Body(IssueReportInput input)
        {
            var body = new StringBuilder();
            body.AppendLine("### What happened?");
            body.AppendLine();
            body.AppendLine("<!-- What went wrong, and what you expected instead. Screenshots help. -->");
            body.AppendLine();
            body.AppendLine("### Steps to reproduce");
            body.AppendLine();
            body.AppendLine("1. ");
            body.AppendLine();
            body.AppendLine("### Setup");
            body.AppendLine();
            body.AppendLine($"- **OS:** {Line(input.OperatingSystem)}");
            body.AppendLine($"- **Game Build:** {Line(input.RocksmithBuild)}");
            body.AppendLine($"- **RSMods:** {Line(input.RsModsBuild)}");
            body.AppendLine($"- **RS_ASIO:** {Line(RsAsioState(input.RsAsioFilesPresent, input.RsAsioFilesMissing))}");
            body.AppendLine($"- **Plugins:** {Line(PluginsState(input.Plugins))}");
            return body.ToString();
        }

        /// <summary>
        /// The game build in words. An unknown build gets the start of its Rocksmith2014.exe hash, so it can be told
        /// apart from other unknown builds.
        /// </summary>
        public static string RocksmithBuildName(GameBuild build, string? exeHash = null) => build switch
        {
            GameBuild.September2022 => "Remastered (September 2022)",
            GameBuild.LearnAndPlayDecember2024 => "Learn & Play (December 2024)",
            GameBuild.OlderRemastered => "Older Remastered build",
            GameBuild.Unreadable => "Not checked: Rocksmith was running",
            GameBuild.NotFound => "Rocksmith2014.exe not found",
            _ => string.IsNullOrEmpty(exeHash) ? "Unknown build" : $"Unknown build (SHA-256 {exeHash[..Math.Min(16, exeHash.Length)]})",
        };

        /// <summary>"Installed", "Not installed", or which files are missing when only some are there.</summary>
        public static string RsAsioState(IReadOnlyList<string> present, IReadOnlyList<string> missing)
        {
            if (missing.Count == 0)
                return "Installed";
            if (present.Count == 0)
                return "Not installed";
            return $"Partly installed (missing {string.Join(", ", missing)})";
        }

        /// <summary>The plugins switched on, as <c>PluginCatalog.Describe</c> words them; "None" without any.</summary>
        public static string PluginsState(IReadOnlyList<string>? plugins) =>
            plugins is { Count: > 0 } ? string.Join("; ", plugins) : "None";

        private static string Line(string text) => text.Replace("\r", " ").Replace("\n", " ");
    }
}
