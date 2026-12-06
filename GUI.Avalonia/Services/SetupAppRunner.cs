#nullable enable
using System;
using System.Diagnostics;
using System.Threading.Tasks;
using CommunityToolkit.Mvvm.ComponentModel;
using RSMods.Core;

namespace RSMods.Services;

/// <summary>
/// Runs a mod's own setup program, which writes RSMods.ini itself. The configurator saves everything before it
/// starts and rereads the file once it exits. In between nothing here may write the file, or the program's changes
/// would be lost: the main window is covered, and settings changed in game are left for the game to write.
/// </summary>
internal sealed partial class SetupAppRunner(AutoSaveService autoSave, SettingsService settings, IDialogService dialogs)
    : ObservableObject
{
    /// <summary>The open program's name as the mod labels it; null while none is open.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(IsRunning))]
    private string? _runningName;

    public bool IsRunning => RunningName is not null;

    /// <summary>
    /// Starts the program at <paramref name="path"/> and waits for it to exit. Returns true once RSMods.ini has been
    /// reread, so the caller can reload its screens; false when it never started.
    /// </summary>
    public async Task<bool> RunAsync(string path, string name)
    {
        if (IsRunning)
            return false;

        // The program reads the file when it starts, so it has to see every change made here first.
        if (!await autoSave.FlushAllAsync())
        {
            await dialogs.ShowErrorAsync($"RSMods couldn't save your settings, so {name} wasn't opened.", "Open setup");
            return false;
        }

        using Process? process = Process.Start(new ProcessStartInfo(path)
        {
            UseShellExecute = false,
            WorkingDirectory = AppContext.BaseDirectory,
        });
        if (process is null)
            return false;

        RunningName = name;
        try
        {
            await process.WaitForExitAsync();
            await settings.ReloadAsync();
        }
        finally
        {
            RunningName = null;
        }

        return true;
    }
}
