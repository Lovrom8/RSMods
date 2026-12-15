using System;
using System.Threading.Tasks;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Core.Settings;
using RSMods.Services;

namespace RSMods.ViewModels;

internal sealed partial class ChangeSessionViewModel : ObservableObject
{
    private readonly AutoSaveService _autoSave;
    private bool _savedOnce;
    private string _saveStatus = string.Empty;

    public ChangeSessionViewModel(ChangeTracker tracker, AutoSaveService autoSave)
    {
        Tracker = tracker;
        _autoSave = autoSave;
        tracker.Changed += OnTrackerChanged;
    }

    public ChangeTracker Tracker { get; }

    public int ChangeCount => Tracker.ChangeCount;

    public bool HasChanges => ChangeCount > 0;

    public string CountText
    {
        get
        {
            string unit = ChangeCount == 1 ? "change" : "changes";
            string baseline = _savedOnce ? "since the last Save" : "since you opened RSMods";
            return $"{ChangeCount} {unit} {baseline}.";
        }
    }

    public string SaveStatus
    {
        get => _saveStatus;
        private set
        {
            if (SetProperty(ref _saveStatus, value))
                OnPropertyChanged(nameof(HasSaveStatus));
        }
    }

    public bool HasSaveStatus => SaveStatus.Length > 0;

    [RelayCommand(CanExecute = nameof(HasChanges))]
    private void Undo() => Tracker.Undo();

    public bool CanRedo => Tracker.CanRedo;

    [RelayCommand(CanExecute = nameof(CanRedo))]
    private void Redo() => Tracker.Redo();

    [RelayCommand(CanExecute = nameof(HasChanges))]
    private async Task SaveAsync()
    {
        SaveStatus = string.Empty;
        if (!await _autoSave.FlushAllAsync())
        {
            SaveStatus = "Couldn't save all changes. Fix the save error, then try again.";
            return;
        }

        _savedOnce = true;
        Tracker.MarkSaved();
        OnPropertyChanged(nameof(CountText));
    }

    private void OnTrackerChanged(object? sender, EventArgs e)
    {
        SaveStatus = string.Empty;
        OnPropertyChanged(nameof(ChangeCount));
        OnPropertyChanged(nameof(HasChanges));
        OnPropertyChanged(nameof(CountText));
        UndoCommand.NotifyCanExecuteChanged();
        OnPropertyChanged(nameof(CanRedo));
        RedoCommand.NotifyCanExecuteChanged();
        SaveCommand.NotifyCanExecuteChanged();
    }
}
