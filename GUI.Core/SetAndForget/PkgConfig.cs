#nullable enable
using System;
using System.IO;
using System.Linq;
using System.Security.Cryptography;
using System.Text;
using RSMods.Util;

namespace RSMods.SetAndForget;

/// <summary>
/// Reads the game's pkgconfig.ini from cache.psarc (cache0.7z), so a setting is judged by the file itself rather than
/// by the hash of the whole cache, which every other cache mod changes. The PC file is AES-256-ECB over its first 5408
/// bytes; the last 8 bytes are clear. The text ends at the first NUL.
/// </summary>
public static class PkgConfig
{
    public const string CacheEntry = "cache0.7z";
    public const string FileName = "pkgconfig.ini";
    private const int EncryptedLength = 5408;

    private static readonly byte[] PcKey = Convert.FromHexString("A7FE22EBB8836BB64A523D2CF625AEE9A2229CAE8B0E7ADAC974266E08E45495");

    /// <summary>The decrypted text, up to the first NUL.</summary>
    public static string Decrypt(byte[] file)
    {
        if (file.Length < EncryptedLength)
            throw new InvalidDataException("pkgconfig.ini is shorter than the encrypted block.");

        using Aes aes = Aes.Create();
        aes.Key = PcKey;
        byte[] plain = aes.DecryptEcb(file.AsSpan(0, EncryptedLength), PaddingMode.None);
        int end = Array.IndexOf(plain, (byte)0);
        return Encoding.ASCII.GetString(plain, 0, end < 0 ? plain.Length : end);
    }

    /// <summary>Encrypts a full 5408-byte plain block and appends the clear tail; for tests and round trips.</summary>
    public static byte[] Encrypt(byte[] plainBlock, byte[] clearTail)
    {
        if (plainBlock.Length != EncryptedLength)
            throw new ArgumentException("The plain block must be exactly 5408 bytes.", nameof(plainBlock));

        using Aes aes = Aes.Create();
        aes.Key = PcKey;
        return [.. aes.EncryptEcb(plainBlock, PaddingMode.None), .. clearTail];
    }

    /// <summary>The value of <paramref name="key"/> in <paramref name="section"/>, ignoring commented lines; null when absent.</summary>
    public static string? Read(string text, string section, string key)
    {
        bool inSection = false;
        foreach (string raw in text.Split('\n'))
        {
            string line = raw.Trim();
            if (line.StartsWith('[') && line.EndsWith(']'))
            {
                inSection = string.Equals(line[1..^1].Trim(), section, StringComparison.OrdinalIgnoreCase);
                continue;
            }

            if (!inSection || line.StartsWith(';') || line.StartsWith('#'))
                continue;

            int equals = line.IndexOf('=');
            if (equals > 0 && string.Equals(line[..equals].Trim(), key, StringComparison.OrdinalIgnoreCase))
                return line[(equals + 1)..].Trim();
        }

        return null;
    }

    /// <summary>VSync as the game reads it on Windows; null when the key is missing.</summary>
    public static bool? VSync(string text) =>
        Read(text, "Renderer.Win32", "VSync") is { } value ? string.Equals(value, "true", StringComparison.OrdinalIgnoreCase) : null;

    /// <summary>Extracts pkgconfig.ini from the cache into memory. Uses a temporary folder that is always removed.</summary>
    public static byte[] ExtractFromCache(string cachePsarc)
    {
        // Not a PSARC at all: refuse before the archive reader opens (and could hold) the file.
        using (var probe = new FileStream(cachePsarc, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
        {
            Span<byte> magic = stackalloc byte[4];
            if (probe.Read(magic) != 4 || !magic.SequenceEqual("PSAR"u8))
                throw new InvalidDataException("cache.psarc is not a PSARC archive.");
        }

        string work = Path.Combine(Path.GetTempPath(), "rsmods-pkgconfig-" + Guid.NewGuid().ToString("N"));
        try
        {
            string sevenZip = Path.Combine(work, CacheEntry);
            PsarcPacker.ExtractEntry(cachePsarc, CacheEntry, sevenZip);
            string? inner = ZipUtilities.ExtractFileNames(sevenZip)
                .FirstOrDefault(name => string.Equals(Path.GetFileName(name.Replace('\\', '/')), FileName, StringComparison.OrdinalIgnoreCase));
            if (inner is null || !ZipUtilities.ExtractSingleFile(work, sevenZip, inner))
                throw new InvalidDataException("pkgconfig.ini was not found in cache0.7z.");

            return File.ReadAllBytes(Path.Combine(work, FileName));
        }
        finally
        {
            try { Directory.Delete(work, true); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        }
    }

    public static string Hash(byte[] file) => Convert.ToHexString(SHA256.HashData(file));
}
