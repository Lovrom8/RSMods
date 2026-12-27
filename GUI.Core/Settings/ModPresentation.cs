#nullable enable
using System;
using System.Collections.Generic;

namespace RSMods.Core.Settings;

/// <summary>The page a mod is set up on. Mods on <see cref="Mods"/> are edited in the Mods list itself.</summary>
public enum ModPage
{
    Mods,
    Appearance,
    Audio,
    Midi,
    Library,
    GuitarSpeak,
    Twitch,
}

/// <summary>Where a DLL mod is shown: its category on the Mods list, the page that sets it up and its order there.</summary>
public sealed record ModPlacement(string ModId, string Category, int CategoryOrder, ModPage Page, int PageOrder);

/// <summary>
/// The hand-kept presentation data of the v2 pages: placement and wording only. Settings, defaults, grouping and
/// ranges come from the manifest; nothing here adds a setting or overrides a default. Wording follows the README
/// ("Features") and falls back to the manifest label and hint for anything not listed.
/// </summary>
public static class ModPresentation
{
    public const string OtherCategory = "Other";

    /// <summary>Where every plugin's mods go, so they are never listed among RSMods' own.</summary>
    public const string CommunityCategory = "Community plugins";

    // Category, its order on the Mods list, the page that sets the mod up, and the mod's order on that page.
    public static readonly IReadOnlyList<ModPlacement> Placements =
    [
        new("RiffRepeaterMod", "Practice", 1, ModPage.Mods, 0),
        new("NonStopPlayTimerMod", "Practice", 1, ModPage.Mods, 0),
        new("NonStopPlayLengthMod", "Practice", 1, ModPage.Mods, 0),
        new("MetronomeMod", "Practice", 1, ModPage.Mods, 0),
        new("RemoveSkylineMod", "Highway & Scenery", 2, ModPage.Mods, 0),
        new("RemoveLyricsMod", "Highway & Scenery", 2, ModPage.Mods, 0),
        new("RemoveLaneMarkersMod", "Highway & Scenery", 2, ModPage.Mods, 0),
        new("RemoveInlaysMod", "Highway & Scenery", 2, ModPage.Mods, 0),
        new("RemoveHeadstockMod", "Highway & Scenery", 2, ModPage.Mods, 0),
        new("RemoveFingerprintsMod", "Highway & Scenery", 2, ModPage.Mods, 0),
        new("LoftMod", "Highway & Scenery", 2, ModPage.Mods, 0),
        new("GreenScreenWallMod", "Highway & Scenery", 2, ModPage.Mods, 0),
        new("FretlessMod", "Highway & Scenery", 2, ModPage.Mods, 0),
        new("SongAccuracyMod", "On-Screen Info", 3, ModPage.Mods, 0),
        new("ShowSongTimerMod", "On-Screen Info", 3, ModPage.Mods, 0),
        new("ShowCurrentNoteMod", "On-Screen Info", 3, ModPage.Mods, 0),
        new("FpsCounterMod", "On-Screen Info", 3, ModPage.Mods, 0),
        new("MissedNoteDotsMod", "On-Screen Info", 3, ModPage.Mods, 0),
        new("SettingsMenuMod", "Game & Window", 7, ModPage.Mods, 0),
        new("LaunchOnExternalMonitorMod", "Game & Window", 7, ModPage.Mods, 0),
        new("UltrafastLoadMod", "Game & Window", 7, ModPage.Mods, 0),
        new("TwoRTCBypassMod", "Game & Window", 7, ModPage.Mods, 0),
        new("UpdateNoticeMod", "Game & Window", 7, ModPage.Mods, 0),
        new("GameFixesMod", "Game & Window", 7, ModPage.Mods, 0),
        new("VolumeDisplayMod", "Audio", 4, ModPage.Audio, 0),
        new("SongPreviewsMod", "Audio", 4, ModPage.Audio, 1),
        new("MicrophoneVolumeOverrideMod", "Audio", 4, ModPage.Audio, 2),
        new("AlternativeSampleRateMod", "Audio", 4, ModPage.Audio, 3),
        new("AllowAudioInBackgroundMod", "Audio", 4, ModPage.Audio, 4),
        new("InputGainMod", "Audio", 4, ModPage.Audio, 5),
        new("CalibrationMod", "Audio", 4, ModPage.Audio, 6),
        new("MidiMod", "MIDI", 5, ModPage.Midi, 0),
        new("ProfileAutoLoadMod", "Library & Profile", 6, ModPage.Library, 0),
        new("UplayLoginMod", "Library & Profile", 6, ModPage.Library, 1),
        new("ProfileBackupsMod", "Library & Profile", 6, ModPage.Library, 2),
        new("SongDatesMod", "Library & Profile", 6, ModPage.Library, 3),
        new("EnumerationMod", "Library & Profile", 6, ModPage.Library, 4),
        new("ScreenShotScoresMod", "Library & Profile", 6, ModPage.Library, 5),
        new("SongSourceAuthorGroupsMod", "Library & Profile", 6, ModPage.Library, 6),
        new("CustomSongBadgeMod", "Library & Profile", 6, ModPage.Library, 7),
        new("SongAlbumGroupsMod", "Library & Profile", 6, ModPage.Library, 8),
        new("ExtendedRangeMod", "Appearance", 8, ModPage.Appearance, 0),
        new("CustomHighwayColorsMod", "Appearance", 8, ModPage.Appearance, 1),
        new("RainbowNotesMod", "Appearance", 8, ModPage.Appearance, 2),
        new("GuitarSpeakMod", "Guitar Speak", 9, ModPage.GuitarSpeak, 0),
        new("TwitchMod", "Twitch", 10, ModPage.Twitch, 0),
    ];

    private static readonly Dictionary<string, ModPlacement> PlacementById = BuildPlacementIndex();

    /// <summary>Category headings on the Mods list.</summary>
    public static readonly IReadOnlyDictionary<string, string> CategoryNames = new Dictionary<string, string>
    {
        ["Practice"] = "Riff Repeater",
        ["Highway & Scenery"] = "Visuals",
        ["On-Screen Info"] = "On-screen display",
        ["Game & Window"] = "Game",
    };

    /// <summary>Mods grouped under the Scene &amp; highway cleanup switch on the Visuals list, in this order.</summary>
    public static readonly IReadOnlyList<string> SceneCleanupMods =
    [
        "LoftMod", "RemoveSkylineMod", "RemoveHeadstockMod", "RemoveInlaysMod",
        "RemoveFingerprintsMod", "RemoveLaneMarkersMod", "FretlessMod",
    ];

    /// <summary>
    /// Own-page mods the Mods list shows with their Open link only: several switches or a choice that the page
    /// explains. Every other own-page mod with one switch keeps it on the list.
    /// </summary>
    public static readonly IReadOnlySet<string> LinkOnlyMods = new HashSet<string>(StringComparer.Ordinal)
    {
        "ExtendedRangeMod", "EnumerationMod", "MidiMod", "TwitchMod", "UplayLoginMod",
    };

    /// <summary>Entries that work without their key; any other switched-on entry whose keys are all empty needs one.</summary>
    public static readonly IReadOnlySet<string> KeyOptionalEntries = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
    {
        "ExtendedRangeEnabled", "AutoTuneForSong", "AutoTuneForSongP2", "MetronomeEnabled",
    };

    /// <summary>Settings the DLL writes for support; never edited on the v2 pages.</summary>
    public static readonly IReadOnlySet<string> HiddenSettings = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
    {
        "DetectedHost",
    };

    /// <summary>Order of the entries inside a multi-entry card; others follow in manifest order.</summary>
    public static readonly IReadOnlyDictionary<string, IReadOnlyList<string>> EntryOrder = new Dictionary<string, IReadOnlyList<string>>
    {
        ["MidiMod"] = ["AutoTuneForSong", "AutoTuneForSongP2"],
        ["RiffRepeaterMod"] = ["AllowRewind", "AllowLooping", "RRSpeedAboveOneHundred", "LinearRiffRepeater"],
    };

    public static readonly IReadOnlyDictionary<string, string> ModNames = new Dictionary<string, string>
    {
        ["VolumeDisplayMod"] = "Volume Control",
        ["TwoRTCBypassMod"] = "Bypass Two Real Tone Cable Warnings",
        ["TwitchMod"] = "Twitch Integration",
        ["SongPreviewsMod"] = "Remove Song Previews",
        ["SongAccuracyMod"] = "Show Current Accuracy",
        ["ShowSongTimerMod"] = "Show Song Timer",
        ["ShowCurrentNoteMod"] = "Show Current Note",
        ["ScreenShotScoresMod"] = "Screenshot Scores",
        ["RiffRepeaterMod"] = "Riff Repeater",
        ["SettingsMenuMod"] = "In-Game Settings Window",
        ["RemoveSkylineMod"] = "Remove Skyline",
        ["RemoveLyricsMod"] = "Remove Lyrics",
        ["RemoveLaneMarkersMod"] = "Remove Lane Markers",
        ["RemoveInlaysMod"] = "Remove Inlays",
        ["RemoveHeadstockMod"] = "Remove Headstock",
        ["RemoveFingerprintsMod"] = "Remove Fingerprints",
        ["RainbowNotesMod"] = "Rainbow Notes",
        ["NonStopPlayTimerMod"] = "Non-Stop Play Timer",
        ["NonStopPlayLengthMod"] = "Custom Nonstop Play Limits",
        ["MidiMod"] = "Auto Tune for Song",
        ["MicrophoneVolumeOverrideMod"] = "Override Input Volume",
        ["LoftMod"] = "Toggle Loft",
        ["LaunchOnExternalMonitorMod"] = "Launch on Secondary Monitor",
        ["GuitarSpeakMod"] = "Guitar Speak",
        ["GameFixesMod"] = "Game Fixes",
        ["GreenScreenWallMod"] = "Green Screen Wall",
        ["FretlessMod"] = "Fretless Mode",
        ["ExtendedRangeMod"] = "String & Note Colors",
        ["EnumerationMod"] = "Force Re-Enumeration",
        ["CustomHighwayColorsMod"] = "Custom Highway Colors",
        ["AlternativeSampleRateMod"] = "Alternative Output Sample Rate",
        ["AllowAudioInBackgroundMod"] = "Play Audio in Background",
        ["ProfileBackupsMod"] = "Backup Player Profiles",
        ["MetronomeMod"] = "Metronome",
        ["UltrafastLoadMod"] = "Ultrafast Load",
        ["SongDatesMod"] = "Release Dates for Songs",
        ["UplayLoginMod"] = "Uplay Login",
        ["ProfileAutoLoadMod"] = "Load Profile Automatically",
        ["FpsCounterMod"] = "FPS Counter",
        ["MissedNoteDotsMod"] = "Missed Note Dots",
    };

    public static readonly IReadOnlyDictionary<string, string> ModDescriptions = new Dictionary<string, string>
    {
        ["VolumeDisplayMod"] = "Adjusts mixer channels with keys, without opening the mixer.",
        ["TwoRTCBypassMod"] = "Skips the warning when two Real Tone Cables are connected in single-player mode.",
        ["TwitchMod"] = "Connects a Twitch account to supported channel features.",
        ["SongPreviewsMod"] = "Removes song previews while you browse the song list.",
        ["SongAccuracyMod"] = "Shows your note-hit accuracy while you play.",
        ["ShowSongTimerMod"] = "Shows your current position in a song.",
        ["ShowCurrentNoteMod"] = "Shows the note you are playing on screen.",
        ["ScreenShotScoresMod"] = "Captures a Steam screenshot when the results screen appears.",
        ["RiffRepeaterMod"] = "Changes Riff Repeater speed, rewind, and loop settings.",
        ["SettingsMenuMod"] = "Opens mod settings in Rocksmith with a key.",
        ["RemoveSkylineMod"] = "Removes the Dynamic Difficulty bars from the top of the screen.",
        ["RemoveLyricsMod"] = "Removes lyrics from the song view.",
        ["RemoveLaneMarkersMod"] = "Removes the additional lane marker lines.",
        ["RemoveInlaysMod"] = "Removes standard dot inlays from the guitar neck.",
        ["RemoveHeadstockMod"] = "Removes the guitar headstock during gameplay. Not applied in the tuner.",
        ["RemoveFingerprintsMod"] = "Removes the finger numbers and fingerprint marks from the fingering brackets.",
        ["RainbowNotesMod"] = "Cycles note colors while you play.",
        ["NonStopPlayTimerMod"] = "Changes the wait between songs in Non-Stop Play.",
        ["NonStopPlayLengthMod"] = "Sets your own choices on Nonstop Play's PLAY TIME slider, from 1 minute to 24 hours, or no limit.",
        ["MidiMod"] = "Tunes a MIDI-capable pedal to match the current song.",
        ["MicrophoneVolumeOverrideMod"] = "Sets the input volume Rocksmith uses for your cable.",
        ["LoftMod"] = "Replaces the venue background with a black background. Works with the game's Venue Mode off.",
        ["LaunchOnExternalMonitorMod"] = "Launches Rocksmith on a secondary monitor.",
        ["GuitarSpeakMod"] = "Maps guitar notes to in-game menu controls.",
        ["GreenScreenWallMod"] = "Replaces the venue wall while keeping the amplifiers visible. Works with the game's Venue Mode off.",
        ["GameFixesMod"] = "Fixes Rocksmith crashes and bugs, each switched on separately.",
        ["FretlessMod"] = "Removes fret wires from the guitar neck.",
        ["ExtendedRangeMod"] = "Sets the color of each string and its notes.",
        ["EnumerationMod"] = "Finds new songs without restarting Rocksmith.",
        ["CustomHighwayColorsMod"] = "Changes highway colors, including the option to hide them.",
        ["AlternativeSampleRateMod"] = "Changes the output sample rate. Input sample rate is unchanged by this mod.",
        ["AllowAudioInBackgroundMod"] = "Keeps Rocksmith audio playing when the game is in the background.",
        ["ProfileBackupsMod"] = "Backs up player profiles when RSMods opens, and while Rocksmith runs.",
        ["MetronomeMod"] = "Plays a click on every beat of the song. Toggle the clicks in a song with its key.",
        ["UltrafastLoadMod"] = "Starts the game and adds your songs much faster. Turn it off if you see problems at startup or with your song list.",
        ["SongDatesMod"] = "Gives songs without a release date one, for the song list's Date Added sort.",
        ["UplayLoginMod"] = "Skips the Uplay sign-in at startup, which no longer works.",
        ["ProfileAutoLoadMod"] = "Loads your profile at startup without the profile screen.",
        ["FpsCounterMod"] = "Shows frame rate, boot time or time since launch in a screen corner.",
        ["MissedNoteDotsMod"] = "Marks each note you miss with a white dot under the skyline, at its place in the song.",
        ["UpdateNoticeMod"] = "Shows a notice in the main menu when a newer RSMods or RS_ASIO release is out.",
        ["SongSourceAuthorGroupsMod"] = "Groups custom songs by their package author in the SOURCE sort. Takes effect after a game restart.",
        ["CustomSongBadgeMod"] = "Shows a CDLC badge on custom songs in the song lists.",
        ["SongAlbumGroupsMod"] = "Groups each artist's songs by album in Learn a Song's ARTIST sort, with a heading per album.",
        ["InputGainMod"] = "Restores the default input gain at startup if calibration stored the maximum.",
        ["CalibrationMod"] = "Steers input gain from the live detector level and saves a measured noise floor.",
    };

    /// <summary>Names and one-line descriptions of the entries inside a multi-entry card.</summary>
    public static readonly IReadOnlyDictionary<string, (string Name, string Description)> Entries = new Dictionary<string, (string, string)>
    {
        ["LinearRiffRepeater"] = ("Linear Riff Repeater", "Makes the Riff Repeater percentage the real speed (68% plays at 68%, not 50%)."),
        ["AllowRewind"] = ("Rewind", "Rewinds the current song by a set amount of time."),
        ["AllowLooping"] = ("Looping", "Loops a song section between the start and end points."),
        ["RRSpeedAboveOneHundred"] = ("Speed Above 100%", "Raises Riff Repeater speed above 100%."),
        ["OnScreenFont"] = ("On-screen text", "The font RSMods uses for text it shows in the game."),
        ["HostOverride"] = ("Host", "Leave on Detect. Set it to Wine if RSMods misdetects Wine, Proton or CrossOver."),
        ["FastProfileLoadAndSave"] = ("Fast Profile Load/Save", "Loads and saves large player profiles faster."),
    };

    /// <summary>Plain labels for values; the manifest label is used for anything else.</summary>
    public static readonly IReadOnlyDictionary<string, string> FieldLabels = new Dictionary<string, string>
    {
        ["VolumeControlInterval"] = "Volume step",
        ["OnScreenFont"] = "On-screen font",
        ["OnScreenFontSize"] = "Font size",
        ["RewindBy"] = "Rewind by (seconds)",
        ["RewindLeadup"] = "Rewind lead-in (seconds)",
        ["LoopingLeadUp"] = "Loop lead-in (seconds)",
        ["RRSpeedInterval"] = "Speed change per key press",
        ["CustomNSPTimeLimit"] = "Non-Stop Play wait time (seconds)",
        ["ShowSongTimerWhen"] = "When",
        ["ToggleLoftWhen"] = "When",
        ["ToggleSkylineWhen"] = "When",
        ["RemoveLyricsWhen"] = "When",
        ["RemoveHeadstockWhen"] = "When",
        ["SecondaryMonitorXPosition"] = "Horizontal position",
        ["SecondaryMonitorYPosition"] = "Vertical position",
        ["CheckForNewSongsInterval"] = "Song scan interval (seconds)",
        ["MetronomeAccentVolume"] = "Accent volume",
        ["MetronomeBeatVolume"] = "Beat volume",
        ["MetronomeAccentSound"] = "Accent sound (WAV file)",
        ["MetronomeBeatSound"] = "Beat sound (WAV file)",
        ["MetronomeOffsetMs"] = "Click offset (ms)",
        ["SongDatesNewDays"] = "Days a song shows as new",
        ["UplayLogin"] = "Uplay sign-in",
        ["ProfileToLoad"] = "Profile to load",
        ["AutoProfile"] = "Profile picked last",
        ["HostOverride"] = "Host",
        ["ForceReEnumerationEnabled"] = "Scan for new songs",
    };

    /// <summary>What a stored choice means; the stored text is shown for anything else.</summary>
    public static readonly IReadOnlyDictionary<string, string> ChoiceLabels = new Dictionary<string, string>(StringComparer.OrdinalIgnoreCase)
    {
        ["manual"] = "On key",
        ["song"] = "In a song",
        ["startup"] = "At startup",
        ["automatic"] = "Automatically",
        ["tuner"] = "In the tuner",
        ["off"] = "Off",
        ["skip"] = "Skip",
        ["ask"] = "Ask",
        ["auto"] = "Detect",
        ["windows"] = "Windows",
        ["wine"] = "Wine",
    };

    /// <summary>The placement of a mod; a mod the table doesn't know yet goes on the Mods list under Other.</summary>
    public static ModPlacement PlacementFor(string modId) =>
        PlacementById.TryGetValue(modId, out ModPlacement? placement)
            ? placement
            : new ModPlacement(modId, OtherCategory, 99, ModPage.Mods, 0);

    /// <summary>The placement of a plugin's mod: after every category of RSMods' own.</summary>
    public static ModPlacement CommunityPlacement(string modId) => new(modId, CommunityCategory, 100, ModPage.Mods, 0);

    /// <summary>The mod's row in <see cref="Placements"/>, its order inside a category; unknown mods sort last.</summary>
    public static int PlacementIndex(string modId)
    {
        for (int i = 0; i < Placements.Count; i++)
        {
            if (Placements[i].ModId == modId)
                return i;
        }
        return Placements.Count;
    }

    /// <summary>What marks a plugin's mod wherever mods are listed; null for RSMods' own.</summary>
    public static string? CommunityLabel(string? pluginId) => pluginId is null ? null : $"Community plugin: {pluginId}";

    public static string CategoryName(string category) =>
        CategoryNames.TryGetValue(category, out string? name) ? name : category;

    public static string ChoiceLabel(string value) =>
        ChoiceLabels.TryGetValue(value, out string? label) ? label : value;

    public static string FieldLabel(SettingFieldViewModel field) =>
        FieldLabels.TryGetValue(field.Key, out string? label) ? label : field.Label;

    /// <summary>The name of the page that sets a mod up, for its "Open ..." link.</summary>
    public static string PageName(ModPage page) => page switch
    {
        ModPage.Appearance => "Appearance",
        ModPage.Audio => "Audio",
        ModPage.Midi => "MIDI",
        ModPage.Library => "Library & Profile",
        ModPage.GuitarSpeak => "Guitar Speak",
        ModPage.Twitch => "Twitch",
        _ => "Mods",
    };

    private static Dictionary<string, ModPlacement> BuildPlacementIndex()
    {
        var index = new Dictionary<string, ModPlacement>(StringComparer.Ordinal);
        foreach (ModPlacement placement in Placements)
            index.Add(placement.ModId, placement);
        return index;
    }
}
