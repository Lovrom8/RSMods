using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Platform.Storage;
using RSMods.Core.Settings;
using RSMods.ViewModels;

namespace RSMods.Views.V2;

internal sealed partial class PluginsPageView : UserControl
{
    public PluginsPageView()
    {
        InitializeComponent();
        AddHandler(DragDrop.DragOverEvent, OnDragOver);
        AddHandler(DragDrop.DropEvent, OnDrop);
    }

    private void OnDragOver(object? sender, DragEventArgs e)
    {
        bool canInstall = DataContext is PluginsPageViewModel { CanInstall: true } && DroppedPackage(e) is not null;
        e.DragEffects = canInstall ? DragDropEffects.Copy : DragDropEffects.None;
        e.Handled = true;
    }

    private async void OnDrop(object? sender, DragEventArgs e)
    {
        e.Handled = true;
        if (DataContext is PluginsPageViewModel { CanInstall: true } page && DroppedPackage(e) is { } package)
            await page.InstallFileAsync(package);
    }

    // Null unless it is one file that could be a plugin: each install may have a question of its own.
    private static string? DroppedPackage(DragEventArgs e)
    {
        IStorageItem[]? items = e.DataTransfer.TryGetFiles();
        string? path = items is [IStorageFile file] ? file.TryGetLocalPath() : null;
        return path is not null && PluginPackage.HasPackageName(path) ? path : null;
    }
}
