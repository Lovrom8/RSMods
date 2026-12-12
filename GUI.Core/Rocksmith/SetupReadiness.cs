#nullable enable
using System;
using System.Collections.Generic;
using System.Linq;
using RS2014_Mod_Installer.Core;
using RSMods.Core;

namespace RSMods
{
    public enum ReadyState
    {
        Ok,
        Warn,
        Bad,
        /// <summary>Not checked, or optional and not set up.</summary>
        Unknown,
    }

    /// <summary>The page a readiness row's Open button leads to.</summary>
    public enum SetupTarget
    {
        Folders,
        RocksmithIni,
        RsAsio,
    }

    public sealed record ReadinessRow(ReadyState State, string Label, string Detail, SetupTarget Target);

    /// <summary>What RS_ASIO.ini and the Rocksmith folder say about the RS_ASIO setup. Values the file lacks are null.</summary>
    public sealed record AsioSetupFacts(bool Installed, bool AsioEnabled, string? OutputDriver, string? BufferSizeMode, int? CustomBufferSize, string? WasapiOutputs);

    /// <summary>The Home page's setup list: what is in place and what isn't, from facts gathered by the caller.</summary>
    public static class SetupReadiness
    {
        public static IReadOnlyList<ReadinessRow> Build(string? rocksmithFolder, bool gameFound, GameBuild gameBuild, bool rocksmithIniFound,
            AsioSetupFacts asio, WwiseCheckResult wwise)
        {
            bool hasGame = !string.IsNullOrEmpty(rocksmithFolder) && gameFound;
            string iniPath = string.IsNullOrEmpty(rocksmithFolder) ? string.Empty : System.IO.Path.Combine(rocksmithFolder, "Rocksmith.ini");

            string[] audio = AsioDetails(asio);
            return
            [
                BuildRow(hasGame, gameBuild),
                new ReadinessRow(hasGame ? ReadyState.Ok : ReadyState.Warn, "Rocksmith folder", hasGame ? rocksmithFolder! : "Not found", SetupTarget.Folders),
                new ReadinessRow(
                    hasGame && rocksmithIniFound ? ReadyState.Ok : ReadyState.Unknown, "Rocksmith.ini",
                    hasGame && rocksmithIniFound ? iniPath : "Path not detected", SetupTarget.RocksmithIni),
                new ReadinessRow(
                    asio.Installed ? ReadyState.Ok : ReadyState.Unknown, "RS_ASIO",
                    audio.Length > 0 ? string.Join(" · ", audio) : asio.Installed ? "Installed" : "Not set up · optional", SetupTarget.RsAsio),
                WwiseRow(wwise),
            ];
        }

        // The mods support the September 2022 and Learn & Play builds; any other build gets no patches.
        private static ReadinessRow BuildRow(bool hasGame, GameBuild gameBuild)
        {
            if (!hasGame)
                return new ReadinessRow(ReadyState.Warn, "Game build detected", "No bought copy of Rocksmith 2014 detected", SetupTarget.Folders);

            (ReadyState state, string detail) = gameBuild switch
            {
                GameBuild.September2022 => (ReadyState.Ok, "Remastered (September 2022)"),
                GameBuild.LearnAndPlayDecember2024 => (ReadyState.Ok, "Learn & Play (December 2024)"),
                GameBuild.OlderRemastered => (ReadyState.Warn, "Older Remastered build. Update the game through Steam"),
                GameBuild.Unreadable => (ReadyState.Warn, "Rocksmith is running. Close it to check the build"),
                _ => (ReadyState.Warn, "Unknown build. Mods may not apply"),
            };

            return new ReadinessRow(state, "Game build detected", detail, SetupTarget.Folders);
        }

        private static string[] AsioDetails(AsioSetupFacts asio)
        {
            if (!asio.Installed)
                return [];

            var details = new List<string>();
            if (asio.AsioEnabled && !string.IsNullOrEmpty(asio.OutputDriver))
                details.Add(asio.OutputDriver);
            if (asio.AsioEnabled && string.Equals(asio.BufferSizeMode, "custom", StringComparison.OrdinalIgnoreCase) && asio.CustomBufferSize is > 0)
                details.Add(asio.CustomBufferSize + " samples");
            else if (asio.AsioEnabled && string.Equals(asio.BufferSizeMode, "host", StringComparison.OrdinalIgnoreCase))
                details.Add("Buffer matches the game");

            if (asio.WasapiOutputs == "1")
                details.Add("WASAPI output enabled");
            else if (asio.WasapiOutputs == "-1")
                details.Add("WASAPI output: ask each launch");
            return details.ToArray();
        }

        private static ReadinessRow WwiseRow(WwiseCheckResult wwise)
        {
            const string Label = "Wwise (optional)";
            if (wwise.Status == WwiseStatus.Ready && wwise.Selected is { } ready)
                return new ReadinessRow(ReadyState.Ok, Label, string.Join(" · ", new[] { ready.Folder, "Version " + ready.Version }), SetupTarget.Folders);

            if (wwise.Status == WwiseStatus.Incompatible)
            {
                WwiseInstall? install = wwise.Installs.FirstOrDefault();
                string[] parts = [install?.Folder ?? string.Empty, install is null ? string.Empty : "Version " + install.Version, "Unsupported by the existing audio converter"];
                return new ReadinessRow(ReadyState.Warn, Label, string.Join(" · ", parts.Where(p => p.Length > 0)), SetupTarget.Folders);
            }

            return new ReadinessRow(ReadyState.Warn, Label, "Not detected", SetupTarget.Folders);
        }
    }
}
