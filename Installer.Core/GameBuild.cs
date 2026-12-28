using System;
using System.Collections.Generic;
using System.IO;
using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace RS2014_Mod_Installer.Core
{
    public enum GameBuild
    {
        NotFound,
        // The game is running and holds Rocksmith2014.exe open.
        Unreadable,
        Unknown,
        OlderRemastered,
        September2022,
        LearnAndPlayDecember2024
    }

    public enum GameBuildStatus
    {
        Supported,
        Limited,
        Unsupported,
        Unknown
    }

    public sealed class GameBuildInfo
    {
        public GameBuild Build { get; init; }
        public string Sha256 { get; init; } = string.Empty;
        public string Name { get; init; } = string.Empty;
        public string Platform { get; init; } = string.Empty;
        public string Depot { get; init; } = string.Empty;
        public string ManifestId { get; init; } = string.Empty;
        public string ReleaseDate { get; init; } = string.Empty;
        public string Branch { get; init; } = string.Empty;
        public GameBuildStatus Status { get; init; }
        public string Guidance { get; init; } = string.Empty;
    }

    /// <summary>Tells which Rocksmith 2014 build a game folder holds, from the SHA-256 of Rocksmith2014.exe.</summary>
    public static class GameBuilds
    {
        private const string ResourceName = "RS2014_Mod_Installer.GameBuilds.json";
        private const string OlderRemasteredHex = "A7258461101DA0201707F5C272BAAA62A3D3D10B3D2213C0D0F21CC83B4588DA";
        private const string September2022Hex = "0D42E2FF3C7AF6843ECB81259CC64F1DDEFA1397B7CE53FDCF0A05D0B61A0DC3";
        private const string LearnAndPlayHex = "BB056959C0C6371D4ECF78F84C5D27E2FAE93A9D0258830C2A36F33E6A2778EB";

        private static readonly Lazy<IReadOnlyList<GameBuildInfo>> LoadedBuilds = new(LoadEmbeddedBuilds);
        private static readonly Lazy<Dictionary<string, GameBuildInfo>> ByHash = new(BuildHashIndex);

        public static IReadOnlyList<GameBuildInfo> KnownBuilds => LoadedBuilds.Value;

        /// <summary>
        /// The build in the folder. Access errors other than the running game holding the file are thrown, so the
        /// caller can report them as they are.
        /// </summary>
        public static GameBuild Identify(string installLocation) => IdentifyInfo(installLocation).Build;

        /// <summary>
        /// Full build metadata for the executable in the folder. Access errors other than the running game holding
        /// the file are thrown, so the caller can report them as they are.
        /// </summary>
        public static GameBuildInfo IdentifyInfo(string installLocation)
        {
            string exe = Path.Combine(installLocation, "Rocksmith2014.exe");
            if (!File.Exists(exe))
            {
                return new GameBuildInfo
                {
                    Build = GameBuild.NotFound,
                    Name = "Rocksmith2014.exe not found",
                    Status = GameBuildStatus.Unsupported,
                    Guidance = "Select the folder that contains Rocksmith2014.exe."
                };
            }

            try
            {
                using FileStream stream = new(exe, FileMode.Open, FileAccess.Read, FileShare.Read);
                return IdentifyByHash(SHA256.HashData(stream));
            }
            catch (IOException ex) when ((ex.HResult & 0xFFFF) is 32 or 33)
            {
                return new GameBuildInfo
                {
                    Build = GameBuild.Unreadable,
                    Name = "Rocksmith is running",
                    Status = GameBuildStatus.Unknown,
                    Guidance = "Close Rocksmith 2014 so RSMods can check the game build."
                };
            }
        }

        public static GameBuild FromHash(ReadOnlySpan<byte> sha256) => IdentifyByHash(sha256).Build;

        public static GameBuildInfo IdentifyByHash(ReadOnlySpan<byte> sha256) =>
            IdentifyByHash(Convert.ToHexString(sha256));

        public static GameBuildInfo IdentifyByHash(string sha256)
        {
            string normalized = (sha256 ?? string.Empty).Trim().ToUpperInvariant();
            if (ByHash.Value.TryGetValue(normalized, out GameBuildInfo entry))
                return entry;

            return new GameBuildInfo
            {
                Build = GameBuild.Unknown,
                Sha256 = normalized,
                Name = "Unknown build",
                Status = GameBuildStatus.Unknown,
                Guidance = "Unrecognized Rocksmith2014.exe hash. The RSMods DLL only patches the September 2022 Remastered and December 2024 Learn & Play builds. Verify game files in Steam, or copy the hash below when reporting an issue."
            };
        }

        private static IReadOnlyList<GameBuildInfo> LoadEmbeddedBuilds()
        {
            using Stream stream = typeof(GameBuilds).Assembly.GetManifestResourceStream(ResourceName)
                ?? throw new InvalidOperationException($"Embedded resource '{ResourceName}' was not found.");

            var options = new JsonSerializerOptions
            {
                PropertyNameCaseInsensitive = true,
                Converters = { new JsonStringEnumConverter() }
            };

            List<BuildEntryDto> entries = JsonSerializer.Deserialize<List<BuildEntryDto>>(stream, options)
                ?? new List<BuildEntryDto>();

            var result = new List<GameBuildInfo>(entries.Count);
            foreach (BuildEntryDto dto in entries)
            {
                string hash = (dto.Sha256 ?? string.Empty).Trim().ToUpperInvariant();
                result.Add(new GameBuildInfo
                {
                    Build = MapBuildEnum(hash),
                    Sha256 = hash,
                    Name = dto.Name ?? string.Empty,
                    Platform = dto.Platform ?? string.Empty,
                    Depot = dto.Depot ?? string.Empty,
                    ManifestId = dto.ManifestId ?? string.Empty,
                    ReleaseDate = dto.ReleaseDate ?? string.Empty,
                    Branch = dto.Branch ?? string.Empty,
                    Status = dto.Status,
                    Guidance = dto.Guidance ?? string.Empty
                });
            }

            return result;
        }

        private static Dictionary<string, GameBuildInfo> BuildHashIndex()
        {
            var index = new Dictionary<string, GameBuildInfo>(StringComparer.OrdinalIgnoreCase);
            foreach (GameBuildInfo info in LoadedBuilds.Value)
            {
                if (!string.IsNullOrEmpty(info.Sha256))
                    index[info.Sha256] = info;
            }

            return index;
        }

        private static GameBuild MapBuildEnum(string normalizedSha256) => normalizedSha256 switch
        {
            September2022Hex => GameBuild.September2022,
            LearnAndPlayHex => GameBuild.LearnAndPlayDecember2024,
            OlderRemasteredHex => GameBuild.OlderRemastered,
            _ => GameBuild.Unknown
        };

        private sealed class BuildEntryDto
        {
            public string Sha256 { get; set; }
            public string Name { get; set; }
            public string Platform { get; set; }
            public string Depot { get; set; }
            public string ManifestId { get; set; }
            public string ReleaseDate { get; set; }
            public string Branch { get; set; }
            public GameBuildStatus Status { get; set; }
            public string Guidance { get; set; }
        }
    }
}
