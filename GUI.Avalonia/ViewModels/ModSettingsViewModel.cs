#nullable enable
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Media;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Core;
using RSMods.Core.Settings;
using RSMods.Services;
using RSMods.Util;

namespace RSMods.ViewModels;

/// <summary>How an input was captured, so the shared key policy can accept the right phase per key type.</summary>
internal enum KeyCapturePhase
{
    KeyDown,
    KeyUp,
    Mouse,
}

/// <summary>
/// Settings screen driven by the declarative settings schema manifest (<see cref="SettingsCoordinator"/>): a list
/// of mods, and the selected mod's settings, key binds and helpers beside it. Holds editable field view models
/// loaded from <see cref="RsModsSettings"/> and saves each change a moment after it's made, as the WinForms
/// configurator did, preserving round-trip comments and unknown entries.
/// </summary>
internal sealed partial class ModSettingsViewModel : ObservableObject, IKeybindOwner
{
    private readonly SettingsService _settingsService;
    private readonly IDialogService _dialogs;
    private readonly INavigationService _navigation;
    private readonly SetupAppRunner _setupApp;
    private readonly DebouncedSaver _saver;
    private bool _loading;
    private bool _saving;

    public SettingsCoordinator Coordinator { get; }

    // --- Mod list ---
    private readonly List<ModItemViewModel> _allMods = [];

    /// <summary>The mods matching <see cref="Filter"/>, under their category headings.</summary>
    public ObservableCollection<ModListRow> Rows { get; } = [];

    [ObservableProperty]
    private bool _showModList = true;

    /// <summary>The list's selection; headings can't be selected, so this is a mod or nothing.</summary>
    [ObservableProperty]
    private ModListRow? _selectedRow;

    [ObservableProperty]
    private ModItemViewModel? _selectedMod;

    [ObservableProperty]
    private string _filter = string.Empty;

    // --- On-screen text font preview ---
    public FontFamily OnScreenFontPreview
    {
        get
        {
            var fontName = Coordinator.Find<EnumSettingFieldViewModel>("OnScreenFont")?.SelectedValue;
            return string.IsNullOrWhiteSpace(fontName) ? FontFamily.Default : new FontFamily(fontName);
        }
    }

    public double OnScreenFontSizePreview =>
        Math.Clamp((double)(Coordinator.Find<NumericSettingFieldViewModel>("OnScreenFontSize")?.Value ?? 16), 8, 80);

    // --- Secondary monitor helper ---
    public bool SecondaryMonitorEnabled =>
        Coordinator.Find<BoolSettingFieldViewModel>("SecondaryMonitor")?.Value ?? false;

    public string SecondaryMonitorPositionText
    {
        get
        {
            var x = Coordinator.Find<NumericSettingFieldViewModel>("SecondaryMonitorXPosition")?.Value ?? 0;
            var y = Coordinator.Find<NumericSettingFieldViewModel>("SecondaryMonitorYPosition")?.Value ?? 0;
            return $"Start position: {x}, {y}";
        }
    }

    // --- Guitar Speak ---
    public bool GuitarSpeakEnabled =>
        Coordinator.Find<BoolSettingFieldViewModel>("GuitarSpeak")?.Value ?? false;

    public ObservableCollection<GuitarSpeakRowViewModel> GuitarSpeakMappings { get; } = [];

    // --- MIDI Software Pedal ---
    private readonly SoftwarePedalViewModel _softwarePedal = new();
    private readonly SoftwarePedalViewModel _softwarePedalP2 = new(playerTwo: true);

    public SoftwarePedalViewModel? SelectedSoftwarePedal => SoftwarePedalFor(SelectedMod?.Entry.Key);

    // TuningPedal's stored value for the Software Pedal.
    private const int SoftwarePedalValue = 4;

    public SoftwarePedalViewModel? SoftwarePedalFor(string? entryKey) => entryKey switch
    {
        "AutoTuneForSong" => ActiveSoftwarePedal(entryKey, "TuningPedal", _softwarePedal),
        "AutoTuneForSongP2" => ActiveSoftwarePedal(entryKey, "TuningPedalP2", _softwarePedalP2),
        _ => null,
    };

    private SoftwarePedalViewModel? ActiveSoftwarePedal(string entryKey, string pedalKey, SoftwarePedalViewModel editor)
    {
        bool enabled = Coordinator.Find<BoolSettingFieldViewModel>(entryKey)?.Value == true;
        bool selected = Coordinator.Find<LabelledIntSettingFieldViewModel>(pedalKey)?.SelectedChoice?.Value == SoftwarePedalValue;
        return enabled && selected ? editor : null;
    }

    public event EventHandler? SoftwarePedalSelectionChanged;

    [ObservableProperty]
    private string _statusMessage = string.Empty;

    public ModSettingsViewModel(
        SettingsCoordinator coordinator,
        SettingsService settings,
        IDialogService dialogs,
        INavigationService navigation,
        AutoSaveService autoSave,
        SetupAppRunner setupApp)
    {
        Coordinator = coordinator;
        _settingsService = settings;
        _dialogs = dialogs;
        _navigation = navigation;
        _setupApp = setupApp;
        _saver = autoSave.Create(SaveAsync, ex => StatusMessage = $"Couldn't save: {ex.Message}");

        WireCustomEditors();
        _softwarePedal.Changed += OnSoftwarePedalChanged;
        _softwarePedalP2.Changed += OnSoftwarePedalChanged;

        foreach (ModEntryViewModel entry in Coordinator.Mods)
            _allMods.Add(new ModItemViewModel(entry, []));
        ApplyFilter();

        Coordinator.StateChanged += (_, _) =>
        {
            if (_loading)
                return;

            RefreshAuxiliaryProperties();

            // Saving clears each field's dirty flag, which raises this too; only a real edit should save.
            if (!_saving && Coordinator.IsDirty)
                _saver.Request();
        };
    }

    private void WireCustomEditors()
    {
        foreach (var field in Coordinator.AllFields)
        {
            if (field is CustomEditorFieldViewModel customEditor)
            {
                customEditor.EditorRequested += editor => OnCustomEditorRequested(editor, customEditor.Descriptor.SetupFolder);
            }
        }
    }

    private async void OnCustomEditorRequested(string editorType, string? setupFolder)
    {
        try
        {
            switch (editorType)
            {
                case "HighwayColors":
                case "StringColors":
                    await _navigation.NavigateToAsync(NavigationTarget.Colors, editorType);
                    break;

                case "Twitch":
                    await _navigation.NavigateToAsync(NavigationTarget.Twitch);
                    break;

                case var exe when SetupApp.IsSetupApp(exe):
                    await RunSetupAppAsync(exe, setupFolder);
                    break;
            }
        }
        catch (Exception ex)
        {
            // async void: nothing awaits this, so an error opening the page is reported here.
            CrashReporter.Report(ex, fatal: false);
        }
    }

    // A mod's own setup program, which reads and writes its settings itself; what it saved shows here once it exits.
    // A plugin's is in the plugin's folder, an external mod's next to RSMods.exe.
    private async Task RunSetupAppAsync(string editor, string? setupFolder)
    {
        string? path = SetupApp.Resolve(editor, setupFolder ?? AppContext.BaseDirectory);
        if (path is null || !File.Exists(path))
        {
            string fileName = editor.Substring(SetupApp.EditorPrefix.Length);
            string place = setupFolder is null ? "next to RSMods.exe" : "in the plugin's folder";
            await _dialogs.ShowErrorAsync($"{fileName} isn't {place}. Reinstall the mod that came with it.", "Open setup");
            return;
        }

        string name = SelectedMod?.Entry.SetupProgram?.Label ?? Path.GetFileNameWithoutExtension(path);
        if (await _setupApp.RunAsync(path, name))
            Load();
    }

    partial void OnFilterChanged(string value) => ApplyFilter();

    partial void OnSelectedRowChanged(ModListRow? value)
    {
        if (value is ModItemViewModel mod)
            SelectedMod = mod;
    }

    private void ApplyFilter()
    {
        ModItemViewModel? selected = SelectedMod;

        Rows.Clear();
        // _allMods is already in category order (see ModCatalog), so a heading goes wherever the category changes.
        string? category = null;
        foreach (ModItemViewModel mod in _allMods.Where(m => m.Matches(Filter)))
        {
            if (mod.Entry.Category != category)
            {
                category = mod.Entry.Category;
                Rows.Add(new ModCategoryHeader(category));
            }
            Rows.Add(mod);
        }

        // Clearing the list drops the selection; keep it when the mod still shows, else show the first match.
        SelectedRow = selected is not null && Rows.Contains(selected) ? selected : Rows.OfType<ModItemViewModel>().FirstOrDefault();
        if (SelectedRow is null)
            SelectedMod = null;
    }

    private void RefreshAuxiliaryProperties()
    {
        OnPropertyChanged(nameof(OnScreenFontPreview));
        OnPropertyChanged(nameof(OnScreenFontSizePreview));
        OnPropertyChanged(nameof(SecondaryMonitorEnabled));
        OnPropertyChanged(nameof(SecondaryMonitorPositionText));
        OnPropertyChanged(nameof(GuitarSpeakEnabled));
        OnPropertyChanged(nameof(SelectedSoftwarePedal));
        SoftwarePedalSelectionChanged?.Invoke(this, EventArgs.Empty);
    }

    partial void OnSelectedModChanged(ModItemViewModel? value) => OnPropertyChanged(nameof(SelectedSoftwarePedal));

    private void OnSoftwarePedalChanged(object? sender, EventArgs e)
    {
        if (!_loading)
            _saver.Request();
    }

    /// <summary>Loads the editable snapshot from the settings store. Call after settings are loaded.</summary>
    public void Load()
    {
        _loading = true;
        try
        {
            if (RsModsSettings.Ini is { } ini)
                Coordinator.Load(ini);

            LoadGuitarSpeakRows();
            if (RsModsSettings.Ini is { } pedalIni)
            {
                _softwarePedal.Load(pedalIni);
                _softwarePedalP2.Load(pedalIni);
            }

            if (RsModsSettings.Ini is { } keyIni)
            {
                foreach (ModItemViewModel mod in _allMods)
                    LoadKeybindRows(mod.Keybinds, mod.Entry.Keybinds.Select(d => ManifestKeybinds.Create(d, keyIni)));
            }

            RefreshKeyConflicts();

            RefreshAuxiliaryProperties();
        }
        finally
        {
            _loading = false;
            StatusMessage = string.Empty;
        }

        // A field that loaded a non-canonical value (e.g. a toggle stored as 1) is dirty; write the fix straight away.
        if (Coordinator.IsDirty)
            _saver.Request();
    }

    // Runs on the UI thread via the debounced saver; the file write and the game ping happen off it.
    private async Task SaveAsync()
    {
        _saving = true;
        try
        {
            if (RsModsSettings.Ini is { } ini)
                Coordinator.Save(ini);

            // Rows write only when they changed, so they can't overwrite an edit made to the same key elsewhere.
            foreach (GuitarSpeakRowViewModel row in GuitarSpeakMappings)
                row.WriteBack();
            if (RsModsSettings.Ini is { } pedalIni)
            {
                _softwarePedal.WriteBack(pedalIni);
                _softwarePedalP2.WriteBack(pedalIni);
            }
            foreach (KeybindRowViewModel row in _allMods.SelectMany(m => m.Keybinds))
                row.WriteBack();
        }
        finally
        {
            _saving = false;
        }

        await _settingsService.SaveAsync();
        StatusMessage = $"Saved at {DateTime.Now:HH:mm:ss}";
    }

    [RelayCommand]
    private static void OpenLink(string url) => Process.Start(new ProcessStartInfo(url) { UseShellExecute = true });

    [RelayCommand]
    private void CaptureSecondaryMonitorPosition(Window? window)
    {
        if (window is null)
            return;

        PixelPoint position = window.Position;
        if (Coordinator.Find<NumericSettingFieldViewModel>("SecondaryMonitorXPosition") is { } xField)
            xField.Value = position.X;
        if (Coordinator.Find<NumericSettingFieldViewModel>("SecondaryMonitorYPosition") is { } yField)
            yField.Value = position.Y;
    }

    // --- Keybinding capture ---

    /// <summary>
    /// Offers a captured key to a row waiting for one. Returns false when the key isn't accepted in this phase,
    /// so the row keeps waiting.
    /// </summary>
    public async Task<bool> CaptureKeybindAsync(KeybindRowViewModel row, string frameworkKeyName, KeyCapturePhase phase)
    {
        RocksmithInputClassification classification = RocksmithKeys.Classify(frameworkKeyName);

        bool accepted = phase switch
        {
            KeyCapturePhase.KeyDown => classification is RocksmithInputClassification.KeyDown or RocksmithInputClassification.Reserved,
            KeyCapturePhase.KeyUp => classification is RocksmithInputClassification.KeyUp,
            KeyCapturePhase.Mouse => classification is RocksmithInputClassification.MouseButton,
            _ => false,
        };

        if (!accepted)
            return false;

        // Done waiting before the prompt, so the key that answers it isn't captured too.
        row.IsCapturing = false;

        string vkey = KeyConversion.VirtualKey(frameworkKeyName);
        if (string.Equals(vkey, row.Vkey, StringComparison.OrdinalIgnoreCase))
            return true;

        if (classification == RocksmithInputClassification.Reserved)
        {
            bool useAnyway = await _dialogs.ShowConfirmAsync(
                "That key is normally used by Rocksmith and may interfere with playing the game. Use it as a keybind anyway?",
                "Keybinding warning");
            if (!useAnyway)
                return true;
        }

        await AssignKeyAsync(row, vkey);
        return true;
    }

    /// <summary>Sets a bind after asking when another bind already uses the key.</summary>
    public async Task AssignKeyAsync(KeybindRowViewModel row, string vkey)
    {
        // A key bound twice triggers both mods, which is rarely what's meant; the other bind keeps its key either way.
        List<string> sharing = BindsUsing(vkey, except: row);
        if (sharing.Count > 0)
        {
            string list = string.Join("\n", sharing.Select(name => $"• {name}"));
            bool useAnyway = await _dialogs.ShowChoiceAsync(
                $"{KeyConversion.VKeyToUI(vkey)} is already the keybind for:\n{list}\n\n" +
                $"Pressing it will trigger both. Use it for {row.DisplayName} too?",
                "Key already in use",
                "Use anyway",
                "Cancel");
            if (!useAnyway)
                return;
        }

        row.Vkey = vkey;
    }

    /// <summary>The key bind rows of the entry whose root setting is <paramref name="entryKey"/>; shared by every page.</summary>
    public ObservableCollection<KeybindRowViewModel> KeybindsFor(string entryKey) =>
        _allMods.FirstOrDefault(m => string.Equals(m.Entry.Key, entryKey, StringComparison.OrdinalIgnoreCase))?.Keybinds ?? [];

    /// <summary>Every key bind row, to tell whether a key is already taken.</summary>
    public IEnumerable<KeybindRowViewModel> AllKeybinds => _allMods.SelectMany(m => m.Keybinds);

    /// <summary>Shows the mod whose entry starts with <paramref name="entryKey"/>, clearing a search that hides it.</summary>
    public void Select(string entryKey)
    {
        ModItemViewModel? mod = _allMods.FirstOrDefault(m => string.Equals(m.Entry.Key, entryKey, StringComparison.OrdinalIgnoreCase));
        if (mod is null)
            return;
        if (!mod.Matches(Filter))
            Filter = string.Empty;
        SelectedRow = mod;
    }

    /// <summary>The other binds set to <paramref name="vkey"/>, named by their mod, e.g. "Loop (Loop Start)".</summary>
    private List<string> BindsUsing(string vkey, KeybindRowViewModel except) =>
        string.IsNullOrEmpty(vkey) ? [] : _allMods
            .SelectMany(mod => mod.Keybinds
                .Where(other => other != except && string.Equals(other.Vkey, vkey, StringComparison.OrdinalIgnoreCase))
                .Select(other => string.Equals(other.DisplayName, mod.Title, StringComparison.OrdinalIgnoreCase)
                    ? mod.Title
                    : $"{mod.Title} ({other.DisplayName})"))
            .ToList();

    // Two mods can ship the same default key, so a shared key is flagged on its rows, not only when it's captured.
    private void RefreshKeyConflicts()
    {
        foreach (ModItemViewModel mod in _allMods)
        {
            foreach (KeybindRowViewModel row in mod.Keybinds)
            {
                List<string> sharing = BindsUsing(row.Vkey, except: row);
                row.Conflict = sharing.Count == 0 ? string.Empty : $"Also the key for {string.Join(", ", sharing)}";
            }

            mod.RefreshKeyConflict();
        }
    }

    private void LoadKeybindRows(ObservableCollection<KeybindRowViewModel> target, IEnumerable<KeybindItem> source)
    {
        foreach (KeybindRowViewModel existing in target)
            existing.PropertyChanged -= OnKeybindRowChanged;
        target.Clear();

        foreach (KeybindItem item in source)
        {
            var row = new KeybindRowViewModel(item);
            row.PropertyChanged += OnKeybindRowChanged;
            target.Add(row);
        }
    }

    private void OnKeybindRowChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (_loading || e.PropertyName != nameof(KeybindRowViewModel.Vkey))
            return;

        RefreshKeyConflicts();
        _saver.Request();
    }

    private void LoadGuitarSpeakRows()
    {
        foreach (GuitarSpeakRowViewModel existing in GuitarSpeakMappings)
            existing.PropertyChanged -= OnChildRowChanged;
        GuitarSpeakMappings.Clear();

        foreach (KeybindItem item in Dictionaries.GuitarSpeakKeybinds)
        {
            var row = new GuitarSpeakRowViewModel(item);
            row.PropertyChanged += OnChildRowChanged;
            GuitarSpeakMappings.Add(row);
        }
    }

    private void OnChildRowChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (!_loading && e.PropertyName == nameof(GuitarSpeakRowViewModel.Value))
            _saver.Request();
    }
}
