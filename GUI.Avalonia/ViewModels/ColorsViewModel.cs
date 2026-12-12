using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Linq;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Services;
using RSMods.Util;

namespace RSMods.ViewModels;

/// <summary>One string's color in both palettes, shown side by side.</summary>
internal sealed record ColorPairRow(string Label, ColorSwatchViewModel Normal, ColorSwatchViewModel Colorblind);

/// <summary>
/// The Custom Colors screen: the string, note, and highway colors that live in the shared
/// <see cref="RsModsSettings"/> store. Each palette keeps both a normal and a colorblind set (the game
/// picks between them), so both are held in the snapshot and only the cells the user changes are written back,
/// a moment after each change.
/// </summary>
internal sealed partial class ColorsViewModel : ObservableObject
{
    private readonly SettingsService _settings;
    private readonly DebouncedSaver _saver;
    private readonly HashSet<string> _changedToggles = []; // Mode toggles the user changed since they were last saved
    private bool _loading;
    private bool _initialized;

    // Low E through high e; the store keys colors by string index 0..5 in this order.
    private static readonly string[] StringLabels = ["E (low)", "A", "D", "G", "B", "e (high)"];

    public ColorSwatchViewModel[] StringColorsNormal { get; }
    public ColorSwatchViewModel[] StringColorsColorblind { get; }
    public ColorSwatchViewModel[] NoteColorsNormal { get; }
    public ColorSwatchViewModel[] NoteColorsColorblind { get; }
    public ColorPairRow[] StringColorRows { get; }
    public ColorPairRow[] NoteColorRows { get; }

    // A blank highway color is the game's own, which is how Reset leaves them.
    public ColorSwatchViewModel HighwayNumbered { get; } = new("Numbered frets") { AllowsBlank = true };
    public ColorSwatchViewModel HighwayUnNumbered { get; } = new("Un-numbered frets") { AllowsBlank = true };
    public ColorSwatchViewModel HighwayGutter { get; } = new("Noteway sides") { AllowsBlank = true };
    public ColorSwatchViewModel HighwayFretNumbers { get; } = new("Fret numbers") { AllowsBlank = true };
    public ColorSwatchViewModel[] HighwaySwatches { get; }

    // --- String colors ---
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(CanEditStringColors))]
    private bool _useCustomStringColors;

    // Shades custom colors the way the game shades its own; off keeps the older, lighter look.
    [ObservableProperty]
    private bool _useExactColors;

    // --- Note colors ---
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(CanEditNoteColors), nameof(CanEditNoteSwatches))]
    private bool _useSeparateNoteColors;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(CanEditNoteSwatches))]
    private bool _useRocksmithNoteColors;

    // --- Highway colors ---
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(CanEditHighwayColors))]
    private bool _useCustomHighwayColors;

    public bool CanEditStringColors => UseCustomStringColors;
    public bool CanEditNoteColors => UseSeparateNoteColors;
    // Rocksmith's own note colors mean the custom swatches don't apply, so they grey out.
    public bool CanEditNoteSwatches => UseSeparateNoteColors && !UseRocksmithNoteColors;
    public bool CanEditHighwayColors => UseCustomHighwayColors;

    [ObservableProperty]
    private string _statusMessage = string.Empty;

    public ColorsViewModel(SettingsService settings, AutoSaveService autoSave)
    {
        _settings = settings;
        _saver = autoSave.Create(SaveAsync, ex => StatusMessage = $"Couldn't save: {ex.Message}");

        StringColorsNormal = BuildRow();
        StringColorsColorblind = BuildRow();
        NoteColorsNormal = BuildRow();
        NoteColorsColorblind = BuildRow();
        StringColorRows = Pair(StringColorsNormal, StringColorsColorblind);
        NoteColorRows = Pair(NoteColorsNormal, NoteColorsColorblind);
        HighwaySwatches = [HighwayNumbered, HighwayUnNumbered, HighwayGutter, HighwayFretNumbers];

        foreach (ColorSwatchViewModel swatch in AllSwatches())
            swatch.PropertyChanged += OnSwatchChanged;
    }

    private static ColorSwatchViewModel[] BuildRow() => StringLabels.Select(label => new ColorSwatchViewModel(label)).ToArray();

    private static ColorPairRow[] Pair(ColorSwatchViewModel[] normal, ColorSwatchViewModel[] colorblind) =>
        normal.Zip(colorblind, (n, c) => new ColorPairRow(n.Label, n, c)).ToArray();

    private IEnumerable<ColorSwatchViewModel> AllSwatches() =>
        StringColorsNormal
            .Concat(StringColorsColorblind)
            .Concat(NoteColorsNormal)
            .Concat(NoteColorsColorblind)
            .Concat(HighwaySwatches);

    /// <summary>
    /// Loads the snapshot when the screen is shown. The store is already populated by startup, so this only
    /// reads it.
    /// </summary>
    public Task InitializeAsync()
    {
        // Re-read on each visit (unless an edit here is still waiting to save), so a color changed elsewhere shows up.
        if (_initialized && _saver.HasUnsavedChanges)
            return Task.CompletedTask;
        _initialized = true;

        Load();
        return Task.CompletedTask;
    }

    private void Load()
    {
        _loading = true;
        try
        {
            UseCustomStringColors = RsModsSettings.Toggles.CustomStringColors != CustomStringColorMode.Off;
            UseExactColors = RsModsSettings.Toggles.UseExactColors == OnOffMode.On;
            UseSeparateNoteColors = RsModsSettings.Toggles.SeparateNoteColors == OnOffMode.On;
            UseRocksmithNoteColors = RsModsSettings.ModSettings.SeparateNoteColorsMode == NoteColorMode.RocksmithColors;
            UseCustomHighwayColors = RsModsSettings.HighwayColors.CustomHighwayColors;
            lock (_changedToggles)
                _changedToggles.Clear();

            for (int i = 0; i < StringLabels.Length; i++)
            {
                StringColorsNormal[i].Set(RsModsSettings.StringColors.GetStringColor(i, normal: true));
                StringColorsColorblind[i].Set(RsModsSettings.StringColors.GetStringColor(i, normal: false));
                NoteColorsNormal[i].Set(RsModsSettings.StringColors.GetNoteColor(i, normal: true));
                NoteColorsColorblind[i].Set(RsModsSettings.StringColors.GetNoteColor(i, normal: false));
            }

            HighwayNumbered.Set(RsModsSettings.HighwayColors.CustomHighwayNumbered);
            HighwayUnNumbered.Set(RsModsSettings.HighwayColors.CustomHighwayUnNumbered);
            HighwayGutter.Set(RsModsSettings.HighwayColors.CustomHighwayGutter);
            HighwayFretNumbers.Set(RsModsSettings.HighwayColors.CustomFretNubmers);
        }
        finally
        {
            _loading = false;
            StatusMessage = string.Empty;
        }
    }

    private async Task SaveAsync()
    {
        // Like the colors, only the toggles the user changed are written: the others may have been changed in game
        // since this page loaded, and writing the page's old values would undo that.
        string[] changed;
        lock (_changedToggles)
        {
            changed = [.. _changedToggles];
            _changedToggles.Clear();
        }

        if (changed.Contains(nameof(UseCustomStringColors)))
            RsModsSettings.Toggles.CustomStringColors =
                UseCustomStringColors ? CustomStringColorMode.Custom : CustomStringColorMode.Off;
        if (changed.Contains(nameof(UseExactColors)))
            RsModsSettings.Toggles.UseExactColors = UseExactColors ? OnOffMode.On : OnOffMode.Off;
        if (changed.Contains(nameof(UseSeparateNoteColors)))
            RsModsSettings.Toggles.SeparateNoteColors =
                UseSeparateNoteColors ? OnOffMode.On : OnOffMode.Off;
        if (changed.Contains(nameof(UseSeparateNoteColors)) || changed.Contains(nameof(UseRocksmithNoteColors)))
            RsModsSettings.ModSettings.SeparateNoteColorsMode = !UseSeparateNoteColors
                ? NoteColorMode.Off
                : UseRocksmithNoteColors ? NoteColorMode.RocksmithColors : NoteColorMode.Custom;
        if (changed.Contains(nameof(UseCustomHighwayColors)))
            RsModsSettings.HighwayColors.CustomHighwayColors = UseCustomHighwayColors;

        // Write only complete colors the user changed, so untouched defaults aren't baked into the INI and a
        // half-typed hex waits until it's finished. Each is re-baselined as it's written, before the await, so
        // an edit made while the file is being saved still counts as a change next time.
        for (int i = 0; i < StringLabels.Length; i++)
        {
            int index = i;
            Write(StringColorsNormal[i], hex => RsModsSettings.StringColors.SetStringColor(index, normal: true, hex));
            Write(StringColorsColorblind[i], hex => RsModsSettings.StringColors.SetStringColor(index, normal: false, hex));
            Write(NoteColorsNormal[i], hex => RsModsSettings.StringColors.SetNoteColor(index, normal: true, hex));
            Write(NoteColorsColorblind[i], hex => RsModsSettings.StringColors.SetNoteColor(index, normal: false, hex));
        }

        Write(HighwayNumbered, hex => RsModsSettings.HighwayColors.CustomHighwayNumbered = hex);
        Write(HighwayUnNumbered, hex => RsModsSettings.HighwayColors.CustomHighwayUnNumbered = hex);
        Write(HighwayGutter, hex => RsModsSettings.HighwayColors.CustomHighwayGutter = hex);
        Write(HighwayFretNumbers, hex => RsModsSettings.HighwayColors.CustomFretNubmers = hex);

        await _settings.SaveAsync();
        StatusMessage = $"Saved at {DateTime.Now:HH:mm:ss}";
    }

    private static void Write(ColorSwatchViewModel swatch, Action<string> store)
    {
        if (!swatch.Changed || !swatch.IsSavable)
            return;

        store(Normalize(swatch.Hex));
        swatch.Commit();
    }

    private void OnSwatchChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (_loading)
            return;

        if (e.PropertyName == nameof(ColorSwatchViewModel.Hex) && sender is ColorSwatchViewModel { IsSavable: true })
            _saver.Request();
    }

    /// <summary>Clears the four highway colors, so the game draws its own.</summary>
    [RelayCommand]
    private void ResetHighwayColors()
    {
        foreach (ColorSwatchViewModel swatch in HighwaySwatches)
            swatch.Hex = string.Empty;
    }

    protected override void OnPropertyChanged(PropertyChangedEventArgs e)
    {
        base.OnPropertyChanged(e);

        if (_loading)
            return;

        // Listing what's saved, not what isn't, so a display-only property added later can't start saving.
        if (e.PropertyName is nameof(UseCustomStringColors) or nameof(UseExactColors) or nameof(UseSeparateNoteColors)
            or nameof(UseRocksmithNoteColors) or nameof(UseCustomHighwayColors))
        {
            lock (_changedToggles)
                _changedToggles.Add(e.PropertyName);
            _saver.Request();
        }
    }

    /// <summary>Stores colors as the store expects: 6 upper-case hex digits with no leading #.</summary>
    private static string Normalize(string? hex)
    {
        string trimmed = (hex ?? string.Empty).Trim();
        if (trimmed.StartsWith('#'))
            trimmed = trimmed[1..];
        return trimmed.ToUpperInvariant();
    }
}
