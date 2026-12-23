#nullable enable
using System;
using System.Collections.Generic;
using System.Threading.Tasks;
using System.Windows.Input;
using CommunityToolkit.Mvvm.ComponentModel;
using RSMods.Services;

namespace RSMods.ViewModels;

/// <summary>One line of the global search list: what was found, where it lives, and how to go there.</summary>
internal sealed partial class SearchResultViewModel(
    string kind,
    string title,
    string hint,
    Func<Task> open,
    IReadOnlyList<object> targets) : ObservableObject
{
    public string Kind { get; } = kind;
    public string Title { get; } = title;
    public string Hint { get; } = hint;

    /// <summary>Goes to the page that holds the result.</summary>
    public Func<Task> Open { get; } = open;

    /// <summary>
    /// What to focus once the page is up, most specific first: a setting's field, then its card. Empty for a page,
    /// which gets its navigation item focused.
    /// </summary>
    public IReadOnlyList<object> Targets { get; } = targets;

    /// <summary>Opens the result: goes to its page and focuses it.</summary>
    public ICommand? Choose { get; set; }

    /// <summary>The line Enter would open.</summary>
    [ObservableProperty]
    private bool _isPicked;
}

/// <summary>A page the search lists by name; the keywords are other words that find it.</summary>
internal sealed record SearchPage(string Title, string Hint, string Keywords, NavigationTarget Target, object? Parameter = null)
{
    public static readonly IReadOnlyList<SearchPage> All =
    [
        new("Home", "Statistics, mods applied and setup", "profile statistics playing activity streaks guitarcade score attack mods applied setup folders updates release notes", NavigationTarget.Home),
        new("Mods", "Every mod on one page", "riff repeater visuals on-screen display game", NavigationTarget.Mods),
        new("Appearance", "Custom colors for strings, notes and the highway", "colours custom colors strings notes", NavigationTarget.Colors),
        new("Audio", "Audio mod settings", "volume sound microphone sample rate background", NavigationTarget.Audio),
        new("MIDI", "MIDI device and pedal settings", "midi auto tuning pedal", NavigationTarget.Midi),
        new("Library & Profile", "Profile loading, backups and your song library", "profile backups songs scan release dates screenshots uplay", NavigationTarget.Library),
        new("Profile editor", "Song lists, rewards, tones and backups of a profile", "profiles song lists rewards tones import backups restore", NavigationTarget.Profiles),
        new("Plugins", "Install and switch on mods from the community", "community mods plugin install remove rsmod download verified", NavigationTarget.Plugins),
        new("Hotkeys", "Keyboard keys for every mod action", "keys keybinds shortcuts bindings", NavigationTarget.Hotkeys),
        new("Guitar Speak", "Guitar notes for menu controls, in Mod Settings", "notes menu controls", NavigationTarget.ModSettings, new ModSettingsLocation("GuitarSpeak", "GuitarSpeak")),
        new("Game assets mods", "Formerly Set & Forget", "set and forget tunings tones guitarcade direct connect exit game menu fast load restore original files verify steam", NavigationTarget.SetAndForget),
        new("Sound packs", "Import, export and repack audio.psarc", "soundpack wwise audio.psarc", NavigationTarget.SoundPacks),
        new("Twitch", "Channel connection and reward effects", "channel rewards", NavigationTarget.Twitch),
        new("Rocksmith.ini", "The game's own settings", "audio latency buffer exclusive mode fullscreen resolution vsync msaa anti-aliasing shadows bloom depth of field proxy microphone network graphics", NavigationTarget.Rocksmith),
        new("RS_ASIO.ini", "RS_ASIO audio driver settings", "asio driver buffer size channel wasapi output input latency", NavigationTarget.Asio),
        new("RSMods settings", "Theme and accent", "appearance theme dark light accent", NavigationTarget.Themes),
    ];
}
