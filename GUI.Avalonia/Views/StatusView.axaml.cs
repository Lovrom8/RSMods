using Avalonia.Controls;
using Avalonia.Interactivity;
using RSMods.ViewModels;

namespace RSMods.Views;

internal sealed partial class StatusView : UserControl
{
    public StatusView()
    {
        InitializeComponent();
    }

    private async void OnCopyBuildHashClick(object? sender, RoutedEventArgs e)
    {
        if (DataContext is not StatusViewModel vm || vm.BuildBadge is not { ShowUnknownHash: true } badge)
            return;

        if (TopLevel.GetTopLevel(this)?.Clipboard is { } clipboard)
        {
            await clipboard.SetTextAsync(badge.UnknownHash);
            vm.StatusMessage = "Executable SHA-256 hash copied to clipboard.";
        }
    }
}
