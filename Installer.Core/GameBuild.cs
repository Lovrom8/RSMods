using System;
using System.IO;
using System.Security.Cryptography;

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

    /// <summary>Tells which Rocksmith 2014 build a game folder holds, from the SHA-256 of Rocksmith2014.exe.</summary>
    public static class GameBuilds
    {
        private static readonly byte[] OlderRemasteredHash = Convert.FromHexString("A7258461101DA0201707F5C272BAAA62A3D3D10B3D2213C0D0F21CC83B4588DA");
        private static readonly byte[] September2022Hash = Convert.FromHexString("0D42E2FF3C7AF6843ECB81259CC64F1DDEFA1397B7CE53FDCF0A05D0B61A0DC3");
        private static readonly byte[] LearnAndPlayHash = Convert.FromHexString("BB056959C0C6371D4ECF78F84C5D27E2FAE93A9D0258830C2A36F33E6A2778EB");

        /// <summary>
        /// The build in the folder. Access errors other than the running game holding the file are thrown, so the
        /// caller can report them as they are.
        /// </summary>
        public static GameBuild Identify(string installLocation)
        {
            string exe = Path.Combine(installLocation, "Rocksmith2014.exe");
            if (!File.Exists(exe))
                return GameBuild.NotFound;

            try
            {
                using FileStream stream = new(exe, FileMode.Open, FileAccess.Read, FileShare.Read);
                return FromHash(SHA256.HashData(stream));
            }
            catch (IOException ex) when ((ex.HResult & 0xFFFF) is 32 or 33)
            {
                return GameBuild.Unreadable;
            }
        }

        public static GameBuild FromHash(ReadOnlySpan<byte> sha256)
        {
            if (sha256.SequenceEqual(September2022Hash))
                return GameBuild.September2022;
            if (sha256.SequenceEqual(LearnAndPlayHash))
                return GameBuild.LearnAndPlayDecember2024;
            if (sha256.SequenceEqual(OlderRemasteredHash))
                return GameBuild.OlderRemastered;

            return GameBuild.Unknown;
        }
    }
}
