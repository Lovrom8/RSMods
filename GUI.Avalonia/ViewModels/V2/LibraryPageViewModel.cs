#nullable enable
using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading.Tasks;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Core.Settings;
using RSMods.Core;
using RSMods.Services;
using RSMods.Util;

namespace RSMods.ViewModels;

/// <summary>
/// The v2 Library &amp; profile page: the mods that load the profile and the song library at startup (Load Profile
/// Automatically, Uplay Login), profile backups with Fast Profile Load/Save, release dates, song scans and
/// screenshots. Mod settings save through the shared settings; the backup count is a GUI setting.
/// </summary>
internal sealed partial class LibraryPageViewModel : ObservableObject, IKeybindOwner
{
    private static readonly IReadOnlySet<string> OwnControls = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
    {
        "FastProfileLoadAndSave", "ProfileToLoad", "AutoProfile",
    };

    private readonly ModCardSource _source;
    private readonly INavigationService _navigation;
    private readonly ProfileService _profiles;
    private readonly SettingsService _settings;
    private readonly DebouncedSaver _saver;
    private readonly ChangeSessionViewModel _changeSession;
    private bool _loaded;

    public LibraryPageViewModel(ModCardSource source, INavigationService navigation, ProfileService profiles,
        SettingsService settings, AutoSaveService autoSave, ChangeSessionViewModel changeSession)
    {
        _source = source;
        _navigation = navigation;
        _profiles = profiles;
        _settings = settings;
        _changeSession = changeSession;
        _saver = autoSave.Create(SaveBackupCountAsync, ex => StatusMessage = $"Couldn't save: {ex.Message}");
    }

    public ChangeSessionViewModel ChangeSession => _changeSession;

    /// <summary>The page's cards in order; the Fast Profile Load/Save card follows the backups card.</summary>
    public List<object> Items { get; } = [];

    [ObservableProperty]
    private string _statusMessage = string.Empty;

    /// <summary>Builds the cards; call once settings are loaded.</summary>
    public void Load()
    {
        if (_loaded)
            return;
        _loaded = true;
        _numberOfBackups = Clamp(RsModsSettings.GUISettings.NumberOfBackups);

        SettingsCoordinator coordinator = _source.ModSettings.Coordinator;
        foreach (ModCard card in _source.Cards.Where(c => c.Placement.Page == ModPage.Library).OrderBy(c => c.Placement.PageOrder))
        {
            var vm = new ModCardViewModel(card, isFull: true, _source, _navigation,
                _changeSession.Tracker, OwnControls);
            Items.Add(vm);

            if (card.ModId == "ProfileAutoLoadMod")
            {
                vm.Extra = new ProfileChoiceViewModel(coordinator, _profiles);
            }
            else if (card.ModId == "ProfileBackupsMod")
            {
                vm.Extra = new BackupRetentionViewModel(this);
                if (coordinator.Find<BoolSettingFieldViewModel>("FastProfileLoadAndSave") is { } fast)
                    Items.Add(new FastProfileCardViewModel(fast));
            }
        }
    }

    public Task<bool> CaptureKeybindAsync(KeybindRowViewModel row, string frameworkKeyName, KeyCapturePhase phase) =>
        _source.ModSettings.CaptureKeybindAsync(row, frameworkKeyName, phase);

    // --- Backup count: [GUI Settings] NumberOfBackups, 0 keeps every backup. Shared by every preset. ---

    private int _numberOfBackups = RsModsLimits.NumberOfBackupsDefault;

    public decimal NumberOfBackups
    {
        get => Math.Max(_numberOfBackups, 1);
        set
        {
            int count = Clamp((int)value);
            if (count != 0)
                SetBackupCount(count);
        }
    }

    public bool KeepEveryBackup
    {
        get => _numberOfBackups == 0;
        set
        {
            if (value == KeepEveryBackup)
                return;
            SetBackupCount(value ? 0 : RsModsLimits.NumberOfBackupsDefault);
        }
    }

    /// <summary>Rereads the backup count after RSMods.ini changed underneath the page.</summary>
    public void ReloadBackupCount()
    {
        _numberOfBackups = Clamp(RsModsSettings.GUISettings.NumberOfBackups);
        OnPropertyChanged(nameof(NumberOfBackups));
        OnPropertyChanged(nameof(KeepEveryBackup));
    }

    private void SetBackupCount(int count)
    {
        if (count == _numberOfBackups)
            return;

        int previous = _numberOfBackups;
        _numberOfBackups = count;
        OnPropertyChanged(nameof(KeepEveryBackup));
        OnPropertyChanged(nameof(NumberOfBackups));
        _saver.Request();
        _changeSession.Tracker.Record(() => SetBackupCount(previous));
    }

    private async Task SaveBackupCountAsync()
    {
        RsModsSettings.GUISettings.NumberOfBackups = _numberOfBackups;
        await _settings.SaveAsync();
        StatusMessage = $"Saved at {DateTime.Now:HH:mm:ss}";
    }

    private static int Clamp(int count) => Math.Clamp(count, RsModsLimits.NumberOfBackupsMin, RsModsLimits.NumberOfBackupsMax);
}

/// <summary>How many backups to keep, inside the Backup Player Profiles card.</summary>
internal sealed class BackupRetentionViewModel(LibraryPageViewModel page)
{
    public LibraryPageViewModel Page { get; } = page;
}

/// <summary>Fast Profile Load/Save as its own card; it only works with Backup Player Profiles on.</summary>
internal sealed class FastProfileCardViewModel(BoolSettingFieldViewModel field)
{
    public BoolSettingFieldViewModel Field { get; } = field;
    public string Name => ModPresentation.Entries["FastProfileLoadAndSave"].Name;
    public string Description => ModPresentation.Entries["FastProfileLoadAndSave"].Description;
    public string? Hint => Field.Hint;
}

/// <summary>
/// The profile Load Profile Automatically picks: a named profile, or the one picked last. Writes the same
/// ProfileToLoad and AutoProfile values the DLL reads.
/// </summary>
internal sealed partial class ProfileChoiceViewModel : ObservableObject
{
    private const string PickedLastLabel = "The profile picked last";

    private readonly StringSettingFieldViewModel? _profileToLoad;
    private readonly StringSettingFieldViewModel? _autoProfile;
    private readonly Dictionary<string, string> _profilesByName;

    public ProfileChoiceViewModel(SettingsCoordinator coordinator, ProfileService profiles)
    {
        _profileToLoad = coordinator.Find<StringSettingFieldViewModel>("ProfileToLoad");
        _autoProfile = coordinator.Find<StringSettingFieldViewModel>("AutoProfile");

        // Names come from LocalProfiles.json in the save folder; empty when it isn't known yet.
        try
        {
            _profilesByName = profiles.GetAvailableProfiles();
        }
        catch (Exception)
        {
            _profilesByName = [];
        }

        var choices = new List<ProfileChoice> { new(string.Empty, PickedLastLabel) };
        choices.AddRange(_profilesByName.Keys.OrderBy(n => n, StringComparer.CurrentCultureIgnoreCase).Select(n => new ProfileChoice(n, n)));
        string current = _profileToLoad?.Value ?? string.Empty;
        if (current.Length > 0 && !choices.Any(c => c.Value == current))
            choices.Add(new ProfileChoice(current, current + " (not found)", "No profile with this name in this save folder."));
        Choices = choices;

        // The box edits the setting, so it opens on the saved value; the backing field keeps opening from writing it.
        _selected = choices.FirstOrDefault(c => c.Value == current) ?? choices[0];

        if (_autoProfile is not null)
        {
            _autoProfile.ValueChanged += (_, _) =>
            {
                OnPropertyChanged(nameof(PickedLastText));
                ClearPickedLastCommand.NotifyCanExecuteChanged();
            };
        }
    }

    public StringSettingFieldViewModel? ProfileToLoadField => _profileToLoad;
    public StringSettingFieldViewModel? AutoProfileField => _autoProfile;
    public bool IsAvailable => _profileToLoad is not null;
    public string? ProfileToLoadHint => _profileToLoad?.Hint;
    public string? AutoProfileHint => _autoProfile?.Hint;

    public IReadOnlyList<ProfileChoice> Choices { get; }

    [ObservableProperty]
    private ProfileChoice _selected;

    partial void OnSelectedChanged(ProfileChoice value)
    {
        if (_profileToLoad is not null && value is not null)
            _profileToLoad.Value = value.Value;
    }

    /// <summary>The remembered profile by name when the save folder knows its id.</summary>
    public string PickedLastText
    {
        get
        {
            string id = _autoProfile?.Value ?? string.Empty;
            if (id.Length == 0)
                return "None yet";
            string? name = _profilesByName.FirstOrDefault(p => ProfileIds.Matches(p.Value, id)).Key;
            return name ?? id;
        }
    }

    [RelayCommand(CanExecute = nameof(CanClearPickedLast))]
    private void ClearPickedLast()
    {
        if (_autoProfile is not null)
            _autoProfile.Value = string.Empty;
    }

    private bool CanClearPickedLast() => !string.IsNullOrEmpty(_autoProfile?.Value);
}

internal sealed record ProfileChoice(string Value, string Label, string? Note = null)
{
    public override string ToString() => Label;
}
