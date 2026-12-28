#nullable enable
using RS2014_Mod_Installer.Core;

namespace RSMods.Core
{
    public sealed record GameBuildBadge(
        string StatusKey,
        string BadgeText,
        string AccessibleName,
        string BuildName,
        string ReleaseDateText,
        string Guidance,
        string UnknownHash,
        bool ShowUnknownHash);

    public static class GameBuildPresentation
    {
        public static GameBuildBadge Describe(GameBuildInfo info)
        {
            string statusKey = info.Status switch
            {
                GameBuildStatus.Supported => "supported",
                GameBuildStatus.Limited => "limited",
                GameBuildStatus.Unsupported => "unsupported",
                _ => "unknown",
            };

            string badgeText = info.Build switch
            {
                GameBuild.Unreadable => "Build not checked",
                GameBuild.NotFound => "Executable not found",
                GameBuild.Unknown => "Unknown build",
                _ => info.Status switch
                {
                    GameBuildStatus.Supported => "Supported",
                    GameBuildStatus.Limited => "Limited support",
                    GameBuildStatus.Unsupported => "Unsupported build",
                    _ => "Unknown build",
                },
            };

            string releaseDateText = string.IsNullOrWhiteSpace(info.ReleaseDate)
                ? string.Empty
                : $"Released {info.ReleaseDate}";

            bool showUnknownHash = info.Build == GameBuild.Unknown && !string.IsNullOrWhiteSpace(info.Sha256);
            string accessibleName = $"{badgeText}: {info.Name}. Click for build details.";

            return new GameBuildBadge(
                statusKey,
                badgeText,
                accessibleName,
                info.Name,
                releaseDateText,
                info.Guidance,
                showUnknownHash ? info.Sha256 : string.Empty,
                showUnknownHash);
        }
    }
}
