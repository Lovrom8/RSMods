using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Security.Cryptography.X509Certificates;

namespace RS2014_Mod_Installer.Core
{
    public enum ExecutableCheckStatus
    {
        Valid,
        Invalid,
        Unreadable
    }

    // The outcome of the anti-piracy / supported-version check.
    public sealed class CompatibilityResult(bool isCompatible, bool executableUnreadable, IReadOnlyList<string> reasons, GameBuildInfo buildInfo = null)
    {
        public bool IsCompatible { get; } = isCompatible;

        // True when the executable could not be hashed because the game is running (another process holds it).
        public bool ExecutableUnreadable { get; } = executableUnreadable;

        public IReadOnlyList<string> Reasons { get; } = reasons ?? [];

        public GameBuildInfo BuildInfo { get; } = buildInfo;
    }

    // Supported-executable and certificate checks (was ExeUtil + GUI.IsVoid).
    public static class RocksmithCompatibility
    {
        public static ExecutableCheckStatus CheckExecutable(string installLocation) =>
            CheckExecutable(GameBuilds.IdentifyInfo(installLocation));

        public static ExecutableCheckStatus CheckExecutable(GameBuildInfo buildInfo) => buildInfo.Build switch
        {
            GameBuild.OlderRemastered or GameBuild.September2022 or GameBuild.LearnAndPlayDecember2024 => ExecutableCheckStatus.Valid,
            GameBuild.Unreadable => ExecutableCheckStatus.Unreadable,
            _ => ExecutableCheckStatus.Invalid,
        };

        public static bool LearnAndPlayExecutableExists(string installLocation) =>
            GameBuilds.Identify(installLocation) == GameBuild.LearnAndPlayDecember2024;

        // Aggregates the executable, steam_api.dll certificate, and crack-indicator checks. Modified from
        // Beat Saber Mod Assistant. IsCompatible is false when any check fails.
        public static CompatibilityResult Evaluate(string installLocation)
        {
            var reasons = new List<string>();

            bool fakeSteamApi = !SteamApiCertificateValid(installLocation);
            if (fakeSteamApi)
                reasons.Add("Invalid steam_api.dll certificate.");

            bool crackPresent = CrackIndicationsPresent(installLocation);
            if (crackPresent)
                reasons.Add("Parts of game crack are present in the folder.");

            GameBuildInfo buildInfo = GameBuilds.IdentifyInfo(installLocation);
            ExecutableCheckStatus exe = CheckExecutable(buildInfo);
            if (exe == ExecutableCheckStatus.Unreadable)
                return new CompatibilityResult(isCompatible: false, executableUnreadable: true, reasons, buildInfo);

            bool exeInvalid = exe != ExecutableCheckStatus.Valid;
            if (exeInvalid)
                reasons.Add("Game executable version doesn't appear to be correct.");

            bool compatible = !(fakeSteamApi || crackPresent || exeInvalid);
            return new CompatibilityResult(compatible, executableUnreadable: false, reasons, buildInfo);
        }

        private static bool SteamApiCertificateValid(string installLocation)
        {
            try
            {
                var cert = new X509Certificate2(X509Certificate.CreateFromSignedFile(Path.Combine(installLocation, "steam_api.dll")));
                return cert.GetNameInfo(X509NameType.SimpleName, false) == "Valve" || cert.Verify();
            }
            catch
            {
                return false; // unsigned / missing / bad certificate
            }
        }

        private static bool CrackIndicationsPresent(string installLocation) =>
            File.Exists(Path.Combine(installLocation, "IGG-GAMES.COM.url")) ||
            File.Exists(Path.Combine(installLocation, "SmartSteamEmu.ini")) ||
            File.Exists(Path.Combine(installLocation, "GAMESTORRENT.CO.url")) ||
            File.Exists(Path.Combine(installLocation, "Codex.ini")) ||
            File.Exists(Path.Combine(installLocation, "Skidrow.ini")) ||
            File.Exists(Path.Combine(installLocation, "steamclient.dll"));
    }
}
