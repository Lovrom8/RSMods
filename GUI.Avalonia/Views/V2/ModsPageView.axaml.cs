using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.VisualTree;
using RSMods.ViewModels;

namespace RSMods.Views.V2;

internal sealed partial class ModsPageView : UserControl
{
    // Keep jumped-to headings away from the top edge.
    private const double JumpHeadroom = 16;

    private double HeadingInset => JumpHeadroom;

    public ModsPageView()
    {
        InitializeComponent();
        PageContent.AddHandler(RequestBringIntoViewEvent, OnRequestBringIntoView);
    }

    // A control reached with Tab starts below the top edge.
    private void OnRequestBringIntoView(object? sender, RequestBringIntoViewEventArgs e)
    {
        e.TargetRect = e.TargetRect.Inflate(new Thickness(0, HeadingInset, 0, 0));
    }

    private void OnJumpCategorySelected(object? sender, SelectionChangedEventArgs e)
    {
        if (sender is not ComboBox comboBox || comboBox.SelectedItem is not ModSectionViewModel section)
            return;

        comboBox.SelectedIndex = -1;
        JumpToSection(section);
    }

    // A category jump moves focus into the section and places its heading near the top.
    private void JumpToSection(ModSectionViewModel section)
    {
        Control? heading = SectionList.ContainerFromItem(section);
        Point? top = heading?.TranslatePoint(new Point(0, 0), PageContent);
        if (top is null)
            return;

        // Focus first: taking the focus scrolls a control into view, and the heading's position has to win over that.
        heading!.GetVisualDescendants().OfType<InputElement>()
            .FirstOrDefault(e => e.Focusable && e.IsTabStop && e.IsEffectivelyEnabled && e.IsEffectivelyVisible)
            ?.Focus(NavigationMethod.Tab);

        double offset = top.Value.Y - HeadingInset;
        Scroller.Offset = new Vector(Scroller.Offset.X, Math.Max(0, offset));
    }

    private void OnScrollChanged(object? sender, ScrollChangedEventArgs e)
    {
        Point? bottom = JumpLinks.TranslatePoint(new Point(0, JumpLinks.Bounds.Height), Scroller);
        bool scrolledPastTop = JumpLinks.IsVisible && bottom?.Y <= 0;
        BackToTopButton.IsVisible = scrolledPastTop;
    }

    private void OnBackToTop(object? sender, RoutedEventArgs e)
    {
        ModSearch.Focus(NavigationMethod.Tab);
        Scroller.Offset = new Vector(Scroller.Offset.X, 0);
    }
}
