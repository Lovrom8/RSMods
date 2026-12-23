using System.IO;
using RSMods.Data;
using RSMods.Rocksmith;

namespace RSMods.Services;

/// <summary>
/// Owns the single <see cref="RocksmithSettings"/> instance, constructed lazily from the Rocksmith
/// install folder resolved at startup. Lazy construction keeps it out of the way until a screen
/// actually needs it, by which point <see cref="Constants.RSFolder"/> is set.
/// </summary>
internal sealed class RocksmithSettingsService
{
    private RocksmithSettings? _settings;

    public RocksmithSettings Get() => _settings ??= Load();

    /// <summary>Rereads Rocksmith.ini, picking up what the game wrote to it since it was last read.</summary>
    public RocksmithSettings Reload() => _settings = Load();

    public bool IsExclusiveFullscreenConfigured()
    {
        if (string.IsNullOrWhiteSpace(Constants.RSFolder))
            return false;

        string path = Path.Combine(Constants.RSFolder, RocksmithSettings.DefaultFileName);
        if (!File.Exists(path))
            return false;

        var ini = new RSMods.IniManager(path, fillDefaults: false);
        ini.Load();
        bool hasFullscreen = ini.TryGetString("[Renderer.Win32]", "Fullscreen", out string value);
        if (!hasFullscreen)
            return false;

        bool isInteger = int.TryParse(value, System.Globalization.NumberStyles.Integer,
            System.Globalization.CultureInfo.InvariantCulture, out int mode);
        return isInteger && mode == (int)RSMods.FullscreenMode.Exclusive;
    }

    private static RocksmithSettings Load() =>
        new(Path.Combine(Constants.RSFolder, RocksmithSettings.DefaultFileName));
}
