#nullable enable
using System;
using System.Threading.Tasks;

namespace RSMods.Services;

public enum NavigationTarget
{
    Home,
    // The folders and updates page: Rocksmith and save folders, debug log, latest release.
    Status,
    Mods,
    Audio,
    Library,
    Hotkeys,
    Midi,
    // Parameter: the root setting key of the mod to show, or a ModSettingsLocation.
    ModSettings,
    Colors,
    Rocksmith,
    Asio,
    Themes,
    Profiles,
    SoundPacks,
    SetAndForget,
    Twitch,
    Plugins
}

/// <summary>A mod to show in Mod Settings and the navigation item that stays highlighted meanwhile.</summary>
public sealed record ModSettingsLocation(string? EntryKey, string Section);

public interface INavigationService
{
    Task NavigateToAsync(NavigationTarget target, object? parameter = null);
}

public sealed class NavigationService : INavigationService
{
    private Func<NavigationTarget, object?, Task>? _handler;

    public void RegisterHandler(Func<NavigationTarget, object?, Task> handler)
    {
        _handler = handler;
    }

    public Task NavigateToAsync(NavigationTarget target, object? parameter = null)
    {
        if (_handler is not null)
            return _handler(target, parameter);

        return Task.CompletedTask;
    }
}
