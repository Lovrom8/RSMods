using System.Linq;
using Avalonia.Controls;
using Avalonia.Interactivity;
using Avalonia.VisualTree;
using RSMods.ViewModels;

namespace RSMods.Views.V2;

internal sealed partial class ModCardView : UserControl
{
    public ModCardView() => InitializeComponent();

    // "Choose key" starts capturing on the entry's first key button, as clicking it would.
    private void OnChooseKey(object? sender, RoutedEventArgs e)
    {
        StackPanel? entry = (sender as Control)?.GetVisualAncestors().OfType<StackPanel>().FirstOrDefault(p => p.Classes.Contains("entryrow"));
        KeyCaptureButton? key = entry?.GetVisualDescendants().OfType<KeyCaptureButton>().FirstOrDefault();
        if (key?.DataContext is not KeybindRowViewModel row)
            return;

        key.Focus();
        row.IsCapturing = true;
    }
}
