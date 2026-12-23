using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Collections.ObjectModel;
using System.Linq;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Audio;
using RSMods.Core;
using RSMods.Rocksmith;
using RSMods.Services;
using RSMods.Util;

namespace RSMods.ViewModels;

/// <summary>
/// Edits Rocksmith.ini (the game's own settings) through the path-based <see cref="RocksmithSettings"/>
/// instance. Holds an editable snapshot loaded from the store and writes the values the user changed back a moment
/// after each change; the store's round-trip-safe backend preserves unknown sections, comments, and commented-out values.
/// </summary>
internal sealed partial class RocksmithSettingsViewModel : ObservableObject
{
    private readonly RocksmithSettingsService service;
    private readonly SettingsWarningPresenter _warnings;
    private readonly DebouncedSaver _saver;
    private readonly HashSet<string> _changed = []; // Properties the user changed since they were last saved
    private bool _loading;
    private bool _initialized;
    private readonly ModCardSource _modCards;

    // --- Audio ---
    [ObservableProperty] private bool _enableMicrophone;
    [ObservableProperty] private bool _exclusiveMode;
    [ObservableProperty] private decimal _latencyBuffer;
    [ObservableProperty] private string _forceDefaultPlaybackDevice = string.Empty;

    public ObservableCollection<PlaybackDeviceChoice> PlaybackDevices { get; } =
    [
        new PlaybackDeviceChoice("System default", string.Empty)
    ];

    public bool CanSelectPlaybackDevice => OperatingSystem.IsWindows();
    public bool ShowPlaybackDeviceValue => !OperatingSystem.IsWindows();

    public PlaybackDeviceChoice? SelectedPlaybackDevice
    {
        get => PlaybackDevices.FirstOrDefault(device => device.Value == ForceDefaultPlaybackDevice)
            ?? PlaybackDevices.FirstOrDefault(device => device.Label == ForceDefaultPlaybackDevice);
        set
        {
            if (value is not null)
                ForceDefaultPlaybackDevice = value.Value;
        }
    }

    public string PlaybackDeviceDisplay => string.IsNullOrWhiteSpace(ForceDefaultPlaybackDevice)
        ? "System default"
        : ForceDefaultPlaybackDevice;

    [ObservableProperty] private bool _forceWdm;
    [ObservableProperty] private bool _forceDirectXSink;
    [ObservableProperty] private bool _dumpAudioLog;
    [ObservableProperty] private decimal _maxOutputBufferSize;
    [ObservableProperty] private bool _realToneCableOnly;
    [ObservableProperty] private bool _rightInputChannel;
    [ObservableProperty] private bool _win32UltraLowLatencyMode;

    public static decimal LatencyBufferMin => RocksmithSettings.AudioSettings.MinLatencyBuffer;
    public static decimal LatencyBufferMax => RocksmithSettings.AudioSettings.MaxLatencyBuffer;

    // --- Renderer.Win32 ---
    [ObservableProperty] private bool _showGamepadUi;
    [ObservableProperty] private decimal _screenWidth;
    [ObservableProperty] private decimal _screenHeight;
    [ObservableProperty] private FullscreenMode _fullscreen;
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(CanEditQualityEffects))]
    private VisualQualityMode _visualQuality;
    [ObservableProperty] private bool _enablePostEffects;
    [ObservableProperty] private bool _enableShadows;
    [ObservableProperty] private bool _enableHighResScope;
    [ObservableProperty] private bool _enableDepthOfField;
    [ObservableProperty] private bool _enablePerPixelLighting;
    [ObservableProperty] private MsaaMode _msaaSamples;
    [ObservableProperty] private bool _disableBrowser;

    public static FullscreenMode[] FullscreenModes { get; } = (FullscreenMode[])Enum.GetValues(typeof(FullscreenMode));

    public static VisualQualityMode[] VisualQualityModes { get; } = (VisualQualityMode[])Enum.GetValues(typeof(VisualQualityMode));

    public static MsaaMode[] MsaaModes { get; } = (MsaaMode[])Enum.GetValues(typeof(MsaaMode));

    /// <summary>The Low, Medium and High presets set post effects, high-res scope and depth of field; Custom frees them.</summary>
    public bool CanEditQualityEffects => VisualQuality == VisualQualityMode.Custom;

    // Picking a preset sets the effects it controls. Loading leaves the file as it is.
    partial void OnVisualQualityChanged(VisualQualityMode value)
    {
        if (_loading || value == VisualQualityMode.Custom)
            return;

        EnablePostEffects = true;
        EnableHighResScope = true;
        EnableDepthOfField = value != VisualQualityMode.Low;
    }

    // --- Net ---
    [ObservableProperty] private bool _useProxy;

    [ObservableProperty]
    private string _statusMessage = string.Empty;

    /// <summary>The VSync switch, which edits the game's cache.psarc rather than Rocksmith.ini.</summary>
    public VSyncCacheViewModel VSync { get; }

    public RocksmithSettingsViewModel(RocksmithSettingsService service, ModCardSource modCards, SettingsWarningPresenter warnings, AutoSaveService autoSave,
        VSyncCacheViewModel vsync)
    {
        this.service = service;
        _modCards = modCards;
        VSync = vsync;
        _warnings = warnings;
        _saver = autoSave.Create(SaveAsync, ex => StatusMessage = $"Couldn't save: {ex.Message}");
    }

    partial void OnFullscreenChanged(FullscreenMode value)
    {
        if (!_loading)
            _modCards.SetExclusiveFullscreen(value == FullscreenMode.Exclusive);
    }

    /// <summary>
    /// First-time load: captures validation warnings raised while reading the snapshot and presents
    /// them. Idempotent; navigating back reuses the already-loaded snapshot.
    /// </summary>
    public async Task InitializeAsync()
    {
        // The game may have been closed or the cache changed since the page was last shown.
        await VSync.RefreshAsync();

        if (_initialized)
            return;
        _initialized = true;

        _modCards.RefreshFullscreen();

        var settings = service.Get();
        var warnings = new List<IniValidationWarning>();
        void Collect(IniValidationWarning warning) => warnings.Add(warning);

        settings.ValidationWarning += Collect;
        try
        {
            Load();
        }
        finally
        {
            settings.ValidationWarning -= Collect;
        }

        if (!settings.SettingsExist)
            StatusMessage = "Rocksmith.ini was not found; showing defaults. Changing a setting will create it.";

        await _warnings.PresentAsync(warnings);
    }

    private void Load()
    {
        var s = service.Get();
        _loading = true;
        try
        {
            PopulatePlaybackDevices(s.Audio.ForceDefaultPlaybackDevice);
            EnableMicrophone = s.Audio.EnableMicrophone;
            ExclusiveMode = s.Audio.ExclusiveMode;
            LatencyBuffer = s.Audio.LatencyBuffer;
            ForceDefaultPlaybackDevice = s.Audio.ForceDefaultPlaybackDevice;
            ForceWdm = s.Audio.ForceWDM;
            ForceDirectXSink = s.Audio.ForceDirectXSink;
            DumpAudioLog = s.Audio.DumpAudioLog;
            MaxOutputBufferSize = s.Audio.MaxOutputBufferSize;
            RealToneCableOnly = s.Audio.RealToneCableOnly;
            RightInputChannel = s.Audio.MonoToStereoChannel;
            Win32UltraLowLatencyMode = s.Audio.Win32UltraLowLatencyMode;

            ShowGamepadUi = s.RendererWin32.ShowGamepadUI;
            ScreenWidth = s.RendererWin32.ScreenWidth;
            ScreenHeight = s.RendererWin32.ScreenHeight;
            Fullscreen = s.RendererWin32.Fullscreen;
            VisualQuality = s.RendererWin32.VisualQuality;
            EnablePostEffects = s.RendererWin32.EnablePostEffects;
            EnableShadows = s.RendererWin32.EnableShadows;
            EnableHighResScope = s.RendererWin32.EnableHighResScope;
            EnableDepthOfField = s.RendererWin32.EnableDepthOfField;
            EnablePerPixelLighting = s.RendererWin32.EnablePerPixelLighting;
            MsaaSamples = s.RendererWin32.MsaaSamples;
            DisableBrowser = s.RendererWin32.DisableBrowser;

            UseProxy = s.Net.UseProxy;
        }
        finally
        {
            _loading = false;
            StatusMessage = string.Empty;
        }
    }

    private void PopulatePlaybackDevices(string savedValue)
    {
        PlaybackDevices.Clear();
        PlaybackDevices.Add(new PlaybackDeviceChoice("System default", string.Empty));

        if (!OperatingSystem.IsWindows())
            return;

        foreach (WasapiOutputDevice device in OutputDevices.ActiveDevices())
        {
            // The game matches the output device by its exact Windows sound name, not its endpoint ID.
            PlaybackDevices.Add(new PlaybackDeviceChoice(device.FriendlyName, device.FriendlyName));
        }

        bool savedValueIsListed = PlaybackDevices.Any(device =>
            device.Value == savedValue || device.Label == savedValue);
        if (!string.IsNullOrWhiteSpace(savedValue) && !savedValueIsListed)
            PlaybackDevices.Add(new PlaybackDeviceChoice($"Saved: {savedValue}", savedValue));
    }

    partial void OnForceDefaultPlaybackDeviceChanged(string value)
    {
        OnPropertyChanged(nameof(SelectedPlaybackDevice));
        OnPropertyChanged(nameof(PlaybackDeviceDisplay));
    }

    // How each saved property is written to the store, keyed by property name.
    private static readonly Dictionary<string, Action<RocksmithSettingsViewModel, RocksmithSettings>> Writers = new()
    {
        [nameof(EnableMicrophone)] = (vm, s) => s.Audio.EnableMicrophone = vm.EnableMicrophone,
        [nameof(ExclusiveMode)] = (vm, s) => s.Audio.ExclusiveMode = vm.ExclusiveMode,
        [nameof(LatencyBuffer)] = (vm, s) => s.Audio.LatencyBuffer = (int)vm.LatencyBuffer,
        [nameof(ForceDefaultPlaybackDevice)] = (vm, s) => s.Audio.ForceDefaultPlaybackDevice = vm.ForceDefaultPlaybackDevice,
        [nameof(ForceWdm)] = (vm, s) => s.Audio.ForceWDM = vm.ForceWdm,
        [nameof(ForceDirectXSink)] = (vm, s) => s.Audio.ForceDirectXSink = vm.ForceDirectXSink,
        [nameof(DumpAudioLog)] = (vm, s) => s.Audio.DumpAudioLog = vm.DumpAudioLog,
        [nameof(MaxOutputBufferSize)] = (vm, s) => s.Audio.MaxOutputBufferSize = (int)vm.MaxOutputBufferSize,
        [nameof(RealToneCableOnly)] = (vm, s) => s.Audio.RealToneCableOnly = vm.RealToneCableOnly,
        [nameof(RightInputChannel)] = (vm, s) => s.Audio.MonoToStereoChannel = vm.RightInputChannel,
        [nameof(Win32UltraLowLatencyMode)] = (vm, s) => s.Audio.Win32UltraLowLatencyMode = vm.Win32UltraLowLatencyMode,

        [nameof(ShowGamepadUi)] = (vm, s) => s.RendererWin32.ShowGamepadUI = vm.ShowGamepadUi,
        [nameof(ScreenWidth)] = (vm, s) => s.RendererWin32.ScreenWidth = (int)vm.ScreenWidth,
        [nameof(ScreenHeight)] = (vm, s) => s.RendererWin32.ScreenHeight = (int)vm.ScreenHeight,
        [nameof(Fullscreen)] = (vm, s) => s.RendererWin32.Fullscreen = vm.Fullscreen,
        [nameof(VisualQuality)] = (vm, s) => s.RendererWin32.VisualQuality = vm.VisualQuality,
        [nameof(EnablePostEffects)] = (vm, s) => s.RendererWin32.EnablePostEffects = vm.EnablePostEffects,
        [nameof(EnableShadows)] = (vm, s) => s.RendererWin32.EnableShadows = vm.EnableShadows,
        [nameof(EnableHighResScope)] = (vm, s) => s.RendererWin32.EnableHighResScope = vm.EnableHighResScope,
        [nameof(EnableDepthOfField)] = (vm, s) => s.RendererWin32.EnableDepthOfField = vm.EnableDepthOfField,
        [nameof(EnablePerPixelLighting)] = (vm, s) => s.RendererWin32.EnablePerPixelLighting = vm.EnablePerPixelLighting,
        [nameof(MsaaSamples)] = (vm, s) => s.RendererWin32.MsaaSamples = vm.MsaaSamples,
        [nameof(DisableBrowser)] = (vm, s) => s.RendererWin32.DisableBrowser = vm.DisableBrowser,

        [nameof(UseProxy)] = (vm, s) => s.Net.UseProxy = vm.UseProxy,
    };

    private async Task SaveAsync()
    {
        string[] changed;
        lock (_changed)
        {
            changed = [.. _changed];
            _changed.Clear();
        }

        try
        {
            // The store's setters persist to disk; run the write off the UI thread. The game rewrites Rocksmith.ini
            // too (resolution, audio), so the file is reread first and only the values changed here are written:
            // writing the whole snapshot would undo the game's changes. SuspendSave coalesces the per-property
            // auto-saves into a single file write on scope dispose instead of one per setter.
            await Task.Run(() =>
            {
                var s = service.Reload();
                using var _ = s.SuspendSave();

                foreach (string property in changed)
                    Writers[property](this, s);
            });
        }
        catch
        {
            lock (_changed)
                _changed.UnionWith(changed); // Not written, so still to save
            throw;
        }

        StatusMessage = $"Saved at {DateTime.Now:HH:mm:ss}";
    }

    protected override void OnPropertyChanged(PropertyChangedEventArgs e)
    {
        base.OnPropertyChanged(e);

        if (_loading || e.PropertyName is null || !Writers.ContainsKey(e.PropertyName))
            return;

        lock (_changed)
            _changed.Add(e.PropertyName);
        _saver.Request();
    }
}
