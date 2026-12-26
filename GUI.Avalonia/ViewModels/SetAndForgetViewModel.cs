using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Core;
using RSMods.SetAndForget;
using RSMods.SetAndForget.Models;
using RSMods.Services;
using RSMods.Util;

namespace RSMods.ViewModels;

/// <summary>
/// Action-oriented Set-and-Forget cache-mod screen. All archive and filesystem work runs away from
/// the UI thread behind a shared busy gate; this view-model owns prompts and result presentation.
/// </summary>
internal sealed partial class SetAndForgetViewModel(
    IDialogService dialogs,
    SongCatalogService songCatalog,
    CachePsarcService cache,
    TuningService tuning,
    ProfileToneService profileTones,
    FastLoadService fastLoad) : ObservableObject
{
    private const string NewTuningName = "<New>";
    private readonly TuningService _tuning = tuning;
    private bool _initialized;

    // Set while a move re-selects the moved tuning, so the fields keep edits that aren't saved yet.
    private bool _keepTuningFields;
    private IReadOnlyList<SongData> _songs = [];

    public ObservableCollection<string> TuningNames { get; } = [];

    /// <summary>The songs Rocksmith would show as Custom Tuning, under a heading for each tuning.</summary>
    public ObservableCollection<CustomTuningRow> CustomTuningRows { get; } = [];

    /// <summary>The tuning of the song picked in the Custom Tuning list, if any.</summary>
    private TuningSongGroup? SelectedCustomTuning => (SelectedCustomTuningRow as CustomTuningSongRow)?.Group;
    public ObservableCollection<string> ProfileTones { get; } = [];
    public static IReadOnlyList<ToneTargetOption> DefaultToneTargets { get; } =
    [
        new("Rhythm", 0),
        new("Lead", 1),
        new("Bass", 2)
    ];
    public static IReadOnlyList<ToneTargetOption> GuitarcadeToneTargets { get; } =
    [
        new("Temple of Bends", 0),
        new("Scale Warriors", 1),
        new("String Skip Saloon", 2),
        new("Scale Racer", 3),
        new("Ninja Slide N", 4),
        new("Hurtlin' Hurdles", 5),
        new("Harmonic Heist", 6),
        new("Ducks Redux", 7),
        new("Rainbow Laser", 8),
        new("Gone Wailin'", 9)
    ];
    public ObservableCollection<TuningStringViewModel> TuningStrings { get; } =
    [
        new(0, "Low E", 40),
        new(1, "A", 45),
        new(2, "D", 50),
        new(3, "G", 55),
        new(4, "B", 59),
        new(5, "High E", 64)
    ];

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(ShowIndeterminateBusy))]
    [NotifyCanExecuteChangedFor(
        nameof(AddCustomTuningsCommand), nameof(IncreaseVolumeCommand), nameof(AddExitGameCommand),
        nameof(AddDirectConnectCommand), nameof(AddArrangementScrollingCommand), nameof(ApplyFastLoadCommand), nameof(RestoreDefaultsCommand),
        nameof(ResetCacheCommand), nameof(RemoveTempFoldersCommand),
        nameof(ImportExistingSettingsCommand), nameof(AddTuningCommand), nameof(SaveTuningCommand),
        nameof(RemoveTuningCommand), nameof(MoveTuningUpCommand), nameof(MoveTuningDownCommand),
        nameof(LoadSongsCommand), nameof(LoadCustomTuningFromSongCommand),
        nameof(LoadProfileTonesCommand), nameof(AssignDefaultToneCommand), nameof(AssignGuitarcadeToneCommand)
    )]
    private bool _isBusy;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(ShowIndeterminateBusy))]
    private bool _isLoadingSongs;

    [ObservableProperty]
    private int _songLoadProgress;

    [ObservableProperty]
    private bool _hasLoadedSongs;

    [ObservableProperty]
    [NotifyCanExecuteChangedFor(nameof(LoadCustomTuningFromSongCommand))]
    private CustomTuningRow? _selectedCustomTuningRow;

    [ObservableProperty]
    [NotifyCanExecuteChangedFor(nameof(AssignDefaultToneCommand), nameof(AssignGuitarcadeToneCommand))]
    private string? _selectedProfileTone;

    [ObservableProperty]
    [NotifyCanExecuteChangedFor(nameof(AssignDefaultToneCommand))]
    private ToneTargetOption? _selectedDefaultToneTarget = DefaultToneTargets[1]; // WinForms defaults to Lead.

    [ObservableProperty]
    [NotifyCanExecuteChangedFor(nameof(AssignGuitarcadeToneCommand))]
    private ToneTargetOption? _selectedGuitarcadeToneTarget = GuitarcadeToneTargets[0];

    [ObservableProperty]
    private string _statusMessage = string.Empty;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(IsNewTuning))]
    [NotifyCanExecuteChangedFor(
        nameof(AddTuningCommand), nameof(SaveTuningCommand), nameof(RemoveTuningCommand),
        nameof(MoveTuningUpCommand), nameof(MoveTuningDownCommand))]
    private string? _selectedTuningName;

    [ObservableProperty]
    private string _internalTuningName = string.Empty;

    [ObservableProperty]
    private string _uiName = string.Empty;

    [ObservableProperty]
    private decimal _uiIndex;

    public bool IsNewTuning => SelectedTuningName == NewTuningName;
    public bool ShowIndeterminateBusy => IsBusy && !IsLoadingSongs;

    /// <summary>Extracts the stock working files and loads the tuning database on first navigation.</summary>
    public async Task InitializeAsync()
    {
        // Every visit, the first included: the string colors can't be read before RSMods.ini has been loaded.
        RefreshTuningStringPresentations();
        if (_initialized)
            return;

        _initialized = true;
        IsBusy = true;
        StatusMessage = "Preparing Set-and-Forget files...";
        try
        {
            await Task.Run(() =>
            {
                cache.RemoveTempFolders(); // Older versions kept an unpacked cache between sessions.
                cache.LoadDefaultFiles();
                _tuning.Load();
            });
            ReloadTuningNames();
            StatusMessage = "Ready.";
        }
        catch (Exception ex)
        {
            _initialized = false;
            StatusMessage = "Preparation failed.";
            await dialogs.ShowErrorAsync($"Unable to prepare Set-and-Forget files.{Environment.NewLine}Error: {ex.Message}");
        }
        finally
        {
            IsBusy = false;
        }
    }

    private bool CanRun => !IsBusy && _initialized;
    private bool CanAddTuning => CanRun && IsNewTuning;
    private bool CanModifyTuning => CanRun && SelectedTuningName is not null && !IsNewTuning;
    private bool CanMoveTuningUp => CanModifyTuning && _tuning.CanMove(SelectedTuningName!, -1);
    private bool CanMoveTuningDown => CanModifyTuning && _tuning.CanMove(SelectedTuningName!, 1);
    private bool CanLoadCustomTuningFromSong => CanRun && HasLoadedSongs && SelectedCustomTuning is not null;
    private bool CanAssignDefaultTone => CanRun && !string.IsNullOrEmpty(SelectedProfileTone) && SelectedDefaultToneTarget is not null;
    private bool CanAssignGuitarcadeTone => CanRun && !string.IsNullOrEmpty(SelectedProfileTone) && SelectedGuitarcadeToneTarget is not null;

    partial void OnSelectedTuningNameChanged(string? value)
    {
        if (!_keepTuningFields)
            LoadSelectedTuning(value);
    }

    private void ClearCurrentTuning()
    {
        InternalTuningName = string.Empty;
        UiName = string.Empty;
        UiIndex = 0;
        foreach (TuningStringViewModel tuningString in TuningStrings)
        {
            tuningString.Offset = 0;
        }

        RefreshTuningStringPresentations();
    }

    private void LoadSelectedTuning(string? tuningName)
    {
        if (string.IsNullOrEmpty(tuningName) || tuningName == NewTuningName)
        {
            ClearCurrentTuning();
            return;
        }

        if (!_tuning.Tunings.TryGetValue(tuningName, out TuningDefinitionInfo? tuning) || tuning is null)
            return;

        var (index, name) = TuningService.SplitUiName(tuning.UIName);
        InternalTuningName = tuningName;
        UiName = name ?? string.Empty;
        UiIndex = int.TryParse(index, out int parsedIndex) ? parsedIndex : 0;

        foreach (TuningStringViewModel tuningString in TuningStrings)
        {
            string key = $"string{tuningString.Index}";
            tuningString.Offset = tuning.Strings is not null && tuning.Strings.TryGetValue(key, out int offset)
                ? offset
                : 0;
        }

        RefreshTuningStringPresentations();
    }

    private void ReloadTuningNames(string? preferredSelection = null)
    {
        string selection = preferredSelection ?? SelectedTuningName ?? NewTuningName;

        TuningNames.Clear();
        TuningNames.Add(NewTuningName);
        foreach (string tuningName in _tuning.Tunings.Keys)
            TuningNames.Add(tuningName);

        // Clear first so the setter fires even when the resolved selection equals the current one,
        // forcing the dependent presentation (string offsets, matching songs) to rebuild against
        // the freshly reloaded tuning set rather than keeping stale values.
        SelectedTuningName = null;
        SelectedTuningName = TuningNames.Contains(selection) ? selection : NewTuningName;

        // Unknown-tuning keys are derived from the tuning set, so recompute them whenever it reloads.
        if (HasLoadedSongs)
            RefreshCustomTuningRows();
    }

    private void RefreshTuningStringPresentations()
    {
        foreach (TuningStringViewModel tuningString in TuningStrings)
            tuningString.RefreshPresentation();
    }

    private TuningDefinitionInfo CreateTuningDefinition()
    {
        Dictionary<string, int> strings = TuningStrings.ToDictionary(
            tuningString => $"string{tuningString.Index}",
            tuningString => (int)tuningString.Offset);

        return new TuningDefinitionInfo
        {
            UIName = $"$[{(int)UiIndex}]{UiName}",
            Strings = strings
        };
    }

    [RelayCommand(CanExecute = nameof(CanRun))]
    private async Task LoadSongsAsync()
    {
        IsLoadingSongs = true;
        IsBusy = true;
        SongLoadProgress = 0;
        StatusMessage = "Loading songs from your library...";
        try
        {
            var progress = new Progress<int>(value => SongLoadProgress = value);
            SongCatalogResult catalog = await songCatalog.GetSongsAsync(forceRefresh: HasLoadedSongs, progress: progress);
            _songs = catalog.Songs;

            HasLoadedSongs = true;
            RefreshCustomTuningRows();

            string warning = catalog.Warnings.Count == 0 ? string.Empty : $" Skipped {catalog.Warnings.Count} unreadable archive(s).";
            StatusMessage = $"Loaded {_songs.Count} songs and their arrangements.{warning}";
        }
        catch (Exception ex)
        {
            _songs = [];
            HasLoadedSongs = false;
            CustomTuningRows.Clear();
            SelectedCustomTuningRow = null;

            StatusMessage = "Failed to load songs.";
            await dialogs.ShowErrorAsync($"Failed to load songs:{Environment.NewLine}{ex.Message}");
        }
        finally
        {
            IsBusy = false;
            IsLoadingSongs = false;
        }
    }

    private void RefreshCustomTuningRows()
    {
        CustomTuningRows.Clear();
        SelectedCustomTuningRow = null;

        if (!HasLoadedSongs)
            return;

        foreach (TuningSongGroup group in _tuning.GetCustomTuningGroups(_songs))
        {
            CustomTuningRows.Add(new CustomTuningHeaderRow(group.Label));
            foreach (string song in group.Songs)
                CustomTuningRows.Add(new CustomTuningSongRow(song, group));
        }
    }

    [RelayCommand(CanExecute = nameof(CanLoadCustomTuningFromSong))]
    private async Task LoadCustomTuningFromSongAsync()
    {
        try
        {
            SelectedTuningName = NewTuningName;

            TuningStrings strings = SelectedCustomTuning!.Strings;
            TuningStrings[0].Offset = strings.String0;
            TuningStrings[1].Offset = strings.String1;
            TuningStrings[2].Offset = strings.String2;
            TuningStrings[3].Offset = strings.String3;
            TuningStrings[4].Offset = strings.String4;
            TuningStrings[5].Offset = strings.String5;

            StatusMessage = "Loaded the selected custom tuning into a new tuning.";
        }
        catch (Exception ex)
        {
            await dialogs.ShowErrorAsync($"Unable to load the selected custom tuning.{Environment.NewLine}Error: {ex.Message}");
        }
    }

    [RelayCommand(CanExecute = nameof(CanRun))]
    private async Task LoadProfileTonesAsync()
    {
        IsBusy = true;
        StatusMessage = "Loading tones from Steam profiles...";
        try
        {
            ProfileToneScan scan = await Task.Run(() => profileTones.LoadProfileTones());

            ProfileTones.Clear();
            foreach (string tone in scan.ToneNames.OrderBy(tone => tone, StringComparer.OrdinalIgnoreCase))
            {
                ProfileTones.Add(tone);
            }

            SelectedProfileTone = ProfileTones.FirstOrDefault();
            string skipped = scan.UnreadableProfiles.Count switch
            {
                0 => string.Empty,
                1 => " One profile couldn't be read and was skipped.",
                int count => $" {count} profiles couldn't be read and were skipped.",
            };
            StatusMessage = (ProfileTones.Count == 0 ? "No profile tones were found." : $"Loaded {ProfileTones.Count} profile tones.") + skipped;

            if (ProfileTones.Count == 0)
            {
                await dialogs.ShowInfoAsync("No tones were found in the available Rocksmith profiles.", "No profile tones");
            }
        }
        catch (Exception ex)
        {
            StatusMessage = "Failed to load profile tones.";
            await dialogs.ShowErrorAsync($"Unable to load tones from Steam profiles.{Environment.NewLine}Error: {ex.Message}");
        }
        finally
        {
            IsBusy = false;
        }
    }

    [RelayCommand(CanExecute = nameof(CanAssignDefaultTone))]
    private async Task AssignDefaultToneAsync()
    {
        string toneName = SelectedProfileTone!;
        int targetIndex = SelectedDefaultToneTarget!.Index;
        await AssignToneAsync(
            () => profileTones.SetDefaultTone(toneName, targetIndex),
            $"Assigning {toneName} as the default {SelectedDefaultToneTarget.Label.ToLowerInvariant()} tone...");
    }

    [RelayCommand(CanExecute = nameof(CanAssignGuitarcadeTone))]
    private async Task AssignGuitarcadeToneAsync()
    {
        string toneName = SelectedProfileTone!;
        int targetIndex = SelectedGuitarcadeToneTarget!.Index;
        await AssignToneAsync(
            () => profileTones.SetGuitarcadeTone(toneName, targetIndex),
            $"Assigning {toneName} to {SelectedGuitarcadeToneTarget.Label}...");
    }

    private async Task AssignToneAsync(Func<(bool IsSuccess, string Message)> assignTone, string busyMessage)
    {
        IsBusy = true;
        StatusMessage = busyMessage;

        try
        {
            (bool IsSuccess, string Message) result = await Task.Run(assignTone);
            StatusMessage = result.Message;
            if (result.IsSuccess)
                await dialogs.ShowInfoAsync(result.Message, "Assignment result");
            else
                await dialogs.ShowErrorAsync(result.Message, "Assignment failed");
        }
        catch (Exception ex)
        {
            StatusMessage = "Tone assignment failed.";
            await dialogs.ShowErrorAsync(
                $"Unable to assign the selected tone.{Environment.NewLine}Error: {ex.Message}");
        }
        finally
        {
            IsBusy = false;
        }
    }

    [RelayCommand(CanExecute = nameof(CanAddTuning))]
    private async Task AddTuningAsync()
    {
        string internalName = InternalTuningName.Trim();
        if (internalName.Length == 0)
        {
            await dialogs.ShowErrorAsync("You cannot have a blank internal name.", "Invalid tuning");
            return;
        }

        if (_tuning.Tunings.ContainsKey(internalName))
        {
            await dialogs.ShowErrorAsync(
                "You already have a tuning with the same internal name.", "Duplicate tuning");
            return;
        }

        TuningDefinitionInfo definition = CreateTuningDefinition();
        await RunModActionAsync(
            () => MutateTuningsAndSave(
                () => _tuning.Append(internalName, definition),
                () => _tuning.Tunings.Remove(internalName)),
            "Adding tuning...",
            "Tuning added. Use Add custom tunings when you are ready to inject it into the game.",
            "Unable to add tuning",
            () => ReloadTuningNames(internalName));
    }

    [RelayCommand(CanExecute = nameof(CanModifyTuning))]
    private async Task SaveTuningAsync()
    {
        string internalName = SelectedTuningName!;
        TuningDefinitionInfo oldDefinition = _tuning.Tunings[internalName];
        TuningDefinitionInfo newDefinition = CreateTuningDefinition();

        await RunModActionAsync(
            () => MutateTuningsAndSave(
                () => _tuning.Tunings[internalName] = newDefinition,
                () => _tuning.Tunings[internalName] = oldDefinition),
            "Saving tuning...",
            "Tuning saved. Use Add custom tunings when you are ready to inject it into the game.",
            "Unable to save tuning",
            () => ReloadTuningNames(internalName));
    }

    [RelayCommand(CanExecute = nameof(CanModifyTuning))]
    private async Task RemoveTuningAsync()
    {
        string internalName = SelectedTuningName!;
        TuningDefinitionInfo removedDefinition = _tuning.Tunings[internalName];

        await RunModActionAsync(
            () => MutateTuningsAndSave(
                () => _tuning.Tunings.Remove(internalName),
                () => _tuning.Tunings[internalName] = removedDefinition),
            "Removing tuning...",
            "Tuning removed.",
            "Unable to remove tuning",
            () => ReloadTuningNames());
    }

    [RelayCommand(CanExecute = nameof(CanMoveTuningUp))]
    private Task MoveTuningUpAsync() => MoveTuningAsync(-1);

    [RelayCommand(CanExecute = nameof(CanMoveTuningDown))]
    private Task MoveTuningDownAsync() => MoveTuningAsync(1);

    // Saves the new order straight away, without the success dialog the other tuning buttons show, so a tuning can be
    // walked several places with repeated clicks.
    private async Task MoveTuningAsync(int direction)
    {
        string internalName = SelectedTuningName!;
        IsBusy = true;
        StatusMessage = "Saving tuning order...";

        try
        {
            bool moved = await Task.Run(() => MoveAndSave(internalName, direction));
            if (!moved)
                return;

            ShowTuningMoved(internalName, direction);
            StatusMessage = "Tuning order saved. Song lists follow it after a game restart when "
                + "Sort Tunings in Tuning File Order is on.";
        }
        catch (Exception ex)
        {
            StatusMessage = "Operation failed.";
            await dialogs.ShowErrorAsync($"Unable to move tuning.{Environment.NewLine}Error: {ex.Message}");
        }
        finally
        {
            IsBusy = false;
        }
    }

    // The move is undone when the file can't be written, so the list and the file never disagree.
    private bool MoveAndSave(string internalName, int direction)
    {
        if (!_tuning.Move(internalName, direction))
            return false;

        try
        {
            _tuning.Save();
        }
        catch
        {
            _tuning.Move(internalName, -direction);
            throw;
        }

        return true;
    }

    // Moves the name in the list in place, so the fields keep any edits that aren't saved yet.
    private void ShowTuningMoved(string internalName, int direction)
    {
        int from = TuningNames.IndexOf(internalName);
        _keepTuningFields = true;
        try
        {
            TuningNames.Move(from, from + direction);
            SelectedTuningName = internalName;
        }
        finally
        {
            _keepTuningFields = false;
        }
    }

    [RelayCommand(CanExecute = nameof(CanRun))]
    private Task AddCustomTuningsAsync() => RunModActionAsync(
        () => cache.AddCustomTunings(_tuning),
        "Adding custom tunings...",
        "Game files updated successfully.",
        "Unable to add custom tunings");

    [RelayCommand(CanExecute = nameof(CanRun))]
    private Task IncreaseVolumeAsync() => RunModActionAsync(
        cache.AddIncreasedVolumeWwiseBank,
        "Increasing game volume...",
        "Game files updated successfully.",
        "Unable to update the game's files");

    [RelayCommand(CanExecute = nameof(CanRun))]
    private Task AddExitGameAsync() => RunModActionAsync(
        cache.AddExitGameMenuOption,
        "Adding the Exit Game menu option...",
        "Game files updated successfully.",
        "Unable to update the game's files");

    [RelayCommand(CanExecute = nameof(CanRun))]
    private Task AddArrangementScrollingAsync() => RunModActionAsync(
        cache.AddArrangementScrolling,
        "Adding arrangement scrolling...",
        "Game files updated successfully.",
        "Unable to update the game's files");

    [RelayCommand(CanExecute = nameof(CanRun))]
    private Task AddDirectConnectAsync() => RunModActionAsync(
        cache.AddDirectConnectModeOption,
        "Adding Direct Connect mode...",
        "Game files updated successfully.",
        "Unable to update the game's files");

    [RelayCommand(CanExecute = nameof(CanRun))]
    private async Task ApplyFastLoadAsync()
    {
        IsBusy = true;
        StatusMessage = "Detecting the Rocksmith drive type...";

        try
        {
            bool? useNvmeFastLoad = await ResolveFastLoadChoiceAsync();
            if (useNvmeFastLoad is null)
            {
                StatusMessage = "Fast Load canceled.";
                return;
            }

            StatusMessage = "Applying Fast Load...";
            await Task.Run(() => fastLoad.Apply(useNvmeFastLoad.Value));

            StatusMessage = "Fast Load applied.";
            await dialogs.ShowInfoAsync("Game files updated successfully.", "Success");
        }
        catch (Exception ex)
        {
            StatusMessage = "Fast Load failed.";
            await dialogs.ShowErrorAsync($"Unable to modify required files.{Environment.NewLine}Error: {ex.Message}");
        }
        finally
        {
            IsBusy = false;
        }
    }

    /// <summary>
    /// Detects the Rocksmith drive and asks for whatever confirmation the drive type warrants.
    /// Returns whether to use the fastest (NVMe) path, or <c>null</c> if the user canceled.
    /// </summary>
    private async Task<bool?> ResolveFastLoadChoiceAsync()
    {
        FastLoadDrivePrompt prompt = await Task.Run(fastLoad.GetDrivePrompt);

        return prompt switch
        {
            FastLoadDrivePrompt.ConfirmHddRisk => await dialogs.ShowConfirmAsync(
                "It appears as though Rocksmith is installed on a hard disk drive. HDDs are " +
                "normally too slow to support the fast load mod and will likely result in a " +
                "crash.\n\nDo you wish to proceed?",
                "Drive too slow for fast load")
                ? false
                : null,

            FastLoadDrivePrompt.ConfirmNvme => await dialogs.ShowConfirmAsync(
                "Can you confirm Rocksmith is installed on an NVMe drive?\nIf you are unsure, " +
                "press No, because Rocksmith is likely to crash if you pick the fastest option!",
                "Is Rocksmith on an NVMe drive?"),

            FastLoadDrivePrompt.ConfirmUnknown => await dialogs.ShowConfirmAsync(
                "We were unable to detect the drive type on which Rocksmith is installed.\nIs it " +
                "on an NVMe drive? If it is not, the fastest loading option is likely to crash your game!",
                "Fast drive?"),

            _ => false
        };
    }

    [RelayCommand(CanExecute = nameof(CanRun))]
    private async Task RestoreDefaultsAsync()
    {
        if (!await dialogs.ShowConfirmAsync("Do you wish to restore the game's files to their original state?", "Restore original files?"))
        {
            return;
        }

        await RunModActionAsync(
            () =>
            {
                if (!cache.RestoreDefaults())
                    throw new FileNotFoundException("No backup of the game's files was found.");

                _tuning.Load();
            },
            "Restoring the original files...",
            "Original files restored!",
            "Problems restoring backup",
            () => ReloadTuningNames());
    }

    [RelayCommand(CanExecute = nameof(CanRun))]
    private async Task ResetCacheAsync()
    {
        if (!await dialogs.ShowConfirmAsync(
                "Woah, hang on there!\nHave you tried Restore original files first? This should be a last " +
                "resort. Steam will redownload all modified game files. This only removes mods from this " +
                "section; your other RSMods settings are unaffected.",
                "Verify game files with Steam?"))
        {
            return;
        }

        await RunModActionAsync(
            () =>
            {
                Process.Start(new ProcessStartInfo("steam://validate/221680") { UseShellExecute = true });
                cache.RemoveTempFolders();
            },
            "Starting Steam validation...",
            "Steam file validation started.",
            "Unable to start Steam validation");
    }

    [RelayCommand(CanExecute = nameof(CanRun))]
    private Task<bool> RemoveTempFoldersAsync() => RunModActionAsync(
        cache.RemoveTempFolders,
        "Removing temporary files...",
        "Temporary folders removed.",
        "Unable to remove temporary folders");

    [RelayCommand(CanExecute = nameof(CanRun))]
    private Task ImportExistingSettingsAsync() => RunModActionAsync(
        () =>
        {
            if (!cache.ImportExistingSettings())
                throw new IOException("Could not import the game's existing settings.");
            _tuning.Load();
        },
        "Importing the game's existing settings...",
        "Existing settings imported.",
        "Unable to import existing settings",
        () => ReloadTuningNames());

    /// <summary>
    /// Applies an in-memory change to the tuning set and persists it, rolling the change back
    /// if the save throws so the on-disk database and in-memory state never diverge.
    /// </summary>
    private void MutateTuningsAndSave(Action mutate, Action rollback)
    {
        mutate();
        try
        {
            _tuning.Save();
        }
        catch
        {
            rollback();
            throw;
        }
    }

    private async Task<bool> RunModActionAsync(
        Action action,
        string busyMessage,
        string successMessage,
        string errorPrefix,
        Action? onSuccess = null)
    {
        IsBusy = true;
        StatusMessage = busyMessage;

        try
        {
            await Task.Run(action);

            onSuccess?.Invoke();
            StatusMessage = successMessage;
            await dialogs.ShowInfoAsync(successMessage, "Success");

            return true;
        }
        catch (Exception ex)
        {
            StatusMessage = "Operation failed.";
            await dialogs.ShowErrorAsync($"{errorPrefix}.{Environment.NewLine}Error: {ex.Message}");

            return false;
        }
        finally
        {
            IsBusy = false;
        }
    }
}

/// <summary>A user-facing tone target and the index expected by the shared cache operation.</summary>
internal sealed record ToneTargetOption(string Label, int Index);
