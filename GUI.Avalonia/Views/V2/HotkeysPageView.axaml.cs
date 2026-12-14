using Avalonia.Controls;

namespace RSMods.Views.V2;

internal sealed partial class HotkeysPageView : UserControl
{
    /// <summary>The width of the hotkey list.</summary>
    public const double ListWidth = 560;

    // Below this the keyboard beside the list would be too small to read, so it moves above the list.
    private const double SideBySideWidth = ListWidth + 32 + 640;

    public HotkeysPageView()
    {
        InitializeComponent();
        Layout.SizeChanged += (_, e) => Arrange(e.NewSize.Width >= SideBySideWidth);
    }

    private void Arrange(bool sideBySide)
    {
        Grid.SetColumn(KeyboardPanel, sideBySide ? 1 : 0);
        Grid.SetColumnSpan(KeyboardPanel, sideBySide ? 1 : 2);
        Grid.SetRow(KeyboardPanel, 1);
        Grid.SetRowSpan(KeyboardPanel, sideBySide ? 2 : 1);

        Grid.SetRow(ListScroller, sideBySide ? 1 : 2);
        Grid.SetRowSpan(ListScroller, sideBySide ? 2 : 1);
        Grid.SetColumnSpan(ListScroller, sideBySide ? 1 : 2);
        ListScroller.Width = sideBySide ? ListWidth : double.NaN;
        ListScroller.HorizontalAlignment = sideBySide ? Avalonia.Layout.HorizontalAlignment.Left : Avalonia.Layout.HorizontalAlignment.Stretch;
        KeyboardPanel.Margin = sideBySide ? new Avalonia.Thickness(0, 0, 0, 28) : new Avalonia.Thickness(0, 0, 0, 18);
    }
}
