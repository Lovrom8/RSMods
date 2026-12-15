using System;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Data;
using RSMods.SetAndForget;

namespace RSMods.ViewModels;

/// <summary>
/// The VSync switch. VSync lives in pkgconfig.ini inside the game's cache.psarc; the toolkit library changes only
/// that key, on Windows and Mac caches alike. The switch is only usable when the service says a change is possible.
/// </summary>
internal sealed partial class VSyncCacheViewModel : ObservableObject
{
    private readonly FrameRateCacheService _cache;
    private FrameRateCacheStatus? _status;
    private bool _syncing;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(CanToggle), nameof(CanRecheck))]
    [NotifyCanExecuteChangedFor(nameof(RefreshCommand))]
    private bool _isBusy;

    [ObservableProperty] private bool _isOn = true;
    [ObservableProperty] private string _message = "Checking cache.psarc...";

    public VSyncCacheViewModel(FrameRateCacheService cache)
    {
        _cache = cache;
    }

    public bool IsSupportedPlatform => true;

    /// <summary>True when the switch can be flipped: no work is running and the cache allows a change.</summary>
    public bool CanToggle => !IsBusy && _status is { CanApply: true } or { CanRestore: true };

    public bool CanRecheck => !IsBusy;

    /// <summary>Reads the cache state again, for example after the game was closed.</summary>
    [RelayCommand(CanExecute = nameof(CanRecheck))]
    public async Task RefreshAsync()
    {
        IsBusy = true;
        try
        {
            await LoadStatusAsync();
        }
        catch (Exception ex)
        {
            ShowFailure(ex);
        }
        finally
        {
            IsBusy = false;
        }
    }

    partial void OnIsOnChanged(bool value)
    {
        if (_syncing)
            return;

        _ = ChangeAsync(restore: value);
    }

    private async Task ChangeAsync(bool restore)
    {
        IsBusy = true;
        Message = restore ? "Turning VSync on in cache.psarc..." : "Turning VSync off in cache.psarc...";
        string folder = Constants.RSFolder;

        try
        {
            await Task.Run(() =>
            {
                if (restore)
                    _cache.Restore(folder);
                else
                    _cache.Apply(folder);
            });
            await LoadStatusAsync();
        }
        catch (Exception ex)
        {
            ShowFailure(ex);
            await ReloadAfterFailureAsync();
        }
        finally
        {
            IsBusy = false;
        }
    }

    private async Task LoadStatusAsync()
    {
        string folder = Constants.RSFolder;
        FrameRateCacheStatus status = await Task.Run(() => _cache.Inspect(folder));
        ApplyStatus(status);
    }

    // The switch must show what is on disk, not what the user just asked for.
    private async Task ReloadAfterFailureAsync()
    {
        string failure = Message;

        try
        {
            string folder = Constants.RSFolder;
            FrameRateCacheStatus status = await Task.Run(() => _cache.Inspect(folder));
            ApplyStatus(status);
        }
        catch
        {
            SetOn(!IsOn);
            _status = null;
        }

        Message = failure;
    }

    private void ApplyStatus(FrameRateCacheStatus status)
    {
        _status = status;
        SetOn(!status.IsUncapped);
        Message = status.Message;
        OnPropertyChanged(nameof(CanToggle));
    }

    private void ShowFailure(Exception ex)
    {
        Message = $"VSync was not changed: {ex.Message}";
        OnPropertyChanged(nameof(CanToggle));
    }

    private void SetOn(bool value)
    {
        _syncing = true;
        try
        {
            IsOn = value;
        }
        finally
        {
            _syncing = false;
        }
    }
}
