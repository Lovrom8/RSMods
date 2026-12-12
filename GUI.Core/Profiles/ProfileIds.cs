#nullable enable
using System;
using System.Buffers.Binary;
using System.Globalization;

namespace RSMods
{
    /// <summary>
    /// Matches a profile's UniqueID from LocalProfiles.json with the id the DLL remembers in AutoProfile. The DLL
    /// writes the game's in-memory id as four little-endian 32-bit words, while UniqueID is the same id in GUID
    /// order, so the two strings differ even for the same profile.
    /// </summary>
    public static class ProfileIds
    {
        public static bool Matches(string? uniqueId, string? rememberedId)
        {
            if (string.IsNullOrEmpty(uniqueId) || string.IsNullOrEmpty(rememberedId))
                return false;

            if (string.Equals(uniqueId, rememberedId, StringComparison.OrdinalIgnoreCase))
                return true;

            string? asRemembered = ToRemembered(uniqueId);
            return asRemembered is not null && string.Equals(asRemembered, rememberedId, StringComparison.OrdinalIgnoreCase);
        }

        /// <summary>The UniqueID as the DLL writes it, or null when it isn't a 32-digit id.</summary>
        public static string? ToRemembered(string uniqueId)
        {
            if (!Guid.TryParseExact(uniqueId, "N", out Guid id))
                return null;

            byte[] bytes = id.ToByteArray();
            var words = new string[4];
            for (int i = 0; i < 4; i++)
            {
                uint word = BinaryPrimitives.ReadUInt32LittleEndian(bytes.AsSpan(i * 4, 4));
                words[i] = word.ToString("x8", CultureInfo.InvariantCulture);
            }

            return string.Concat(words);
        }
    }
}
