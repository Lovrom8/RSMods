using Rocksmith2014.Common;
using System;
using System.IO;
using System.Security.Cryptography;
using System.Text;

namespace RSMods
{
    /// <summary>A decoded Rocksmith profile together with the profile id required to encrypt it again.</summary>
    public sealed class DecodedProfile
    {
        internal DecodedProfile(string json, ulong profileId)
        {
            Json = json;
            ProfileId = profileId;
        }

        public string Json { get; }
        internal ulong ProfileId { get; }
    }

    /// <summary>
    /// Encodes and decodes Rocksmith's EVAS profile envelope. The cipher and its key are DLC Builder's
    /// (<see cref="Profile"/>), so the key stays out of this repository. This service owns no selected-profile
    /// state, so inspecting another profile cannot accidentally change the profile id used for saving.
    /// </summary>
    public sealed class ProfileCodec
    {
        /// <exception cref="InvalidDataException">The file is not a readable profile.</exception>
        public static DecodedProfile Decode(string path, bool dumpToFile = false, string dumpFile = "profileDump.json")
        {
            using Stream input = File.OpenRead(path);
            using var output = new MemoryStream();
            ulong profileId = DecryptEnvelope(input, output);

            // The game ends the JSON with a null byte.
            output.Position = 0;
            using var reader = new StreamReader(output, Encoding.UTF8, true, 1024, leaveOpen: true);
            string json = reader.ReadToEnd().TrimEnd('\0');

            if (dumpToFile)
                File.WriteAllText(dumpFile, json);

            return new DecodedProfile(json, profileId);
        }

        public static void Encode(string profileJson, string fileName, DecodedProfile source)
        {
            ArgumentNullException.ThrowIfNull(source);

            Encode(profileJson, fileName, source.ProfileId);
        }

        internal static void Encode(string profileJson, string fileName, ulong profileId)
        {
            if (profileJson.EndsWith("\r\n", StringComparison.Ordinal))
                profileJson = profileJson.Remove(profileJson.LastIndexOf("\r\n", StringComparison.Ordinal));

            // Truncating the live profile and then failing (disk full, the game holding it) would lose it, so the
            // new one goes to a file next to it that's swapped in whole.
            string temporary = fileName + ".tmp";
            try
            {
                WriteEnvelope(profileJson, temporary, profileId);

                if (File.Exists(fileName))
                    File.Replace(temporary, fileName, null);
                else
                    File.Move(temporary, fileName);
            }
            catch
            {
                try { File.Delete(temporary); } catch { }
                throw;
            }
        }

        // EVAS, version, profile id and uncompressed length.
        private const int HeaderLength = 20;

        // DLC Builder reports a wrong magic and a ciphertext that isn't whole blocks with its own exceptions, and doesn't
        // notice a header cut short; callers treat any damaged profile as InvalidDataException.
        private static ulong DecryptEnvelope(Stream input, Stream output)
        {
            if (input.Length < HeaderLength)
                throw new InvalidDataException("The file is too short to be a Rocksmith profile.");

            try
            {
                return Profile.decrypt(input, output).GetAwaiter().GetResult().ID;
            }
            catch (Exception ex) when (ex is Profile.ProfileMagicCheckFailure or CryptographicException)
            {
                throw new InvalidDataException("The file is not a Rocksmith profile.", ex);
            }
        }

        private static void WriteEnvelope(string json, string path, ulong profileId)
        {
            using var data = new MemoryStream();
            data.Write(Encoding.UTF8.GetBytes(json));
            Profile.write(path, profileId, data).GetAwaiter().GetResult();

            // Profile.write closes the file without flushing it to disk, and the swap must not install a file the
            // disk doesn't hold yet.
            using var written = new FileStream(path, FileMode.Open, FileAccess.ReadWrite, FileShare.None);
            written.Flush(flushToDisk: true);
        }
    }
}
