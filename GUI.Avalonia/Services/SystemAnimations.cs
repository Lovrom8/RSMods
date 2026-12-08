using System.Runtime.InteropServices;

namespace RSMods.Services;

/// <summary>Whether Windows has "Show animations" on; decorative motion in the GUI follows it.</summary>
internal static class SystemAnimations
{
    private const uint SPI_GETCLIENTAREAANIMATION = 0x1042;

    [DllImport("user32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool SystemParametersInfoW(uint action, uint param, ref int value, uint winIni);

    /// <summary>True when animations are on, or when the setting can't be read (not Windows, or the call failed).</summary>
    public static bool AreEnabled()
    {
        if (!OperatingSystem.IsWindows())
            return true;

        int enabled = 1;
        return !SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, ref enabled, 0) || enabled != 0;
    }
}
