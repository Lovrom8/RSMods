using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.VisualTree;
using RSMods.ViewModels;

namespace RSMods.Views.V2;

internal sealed partial class ModsPageView : UserControl
{
    // Room left above a heading the page jumps to, so it doesn't sit flush against the category bar.
    private const double JumpHeadroom = 16;

    private double HeadingInset => CategoryBar.Bounds.Height + JumpHeadroom;

    public ModsPageView()
    {
        InitializeComponent();
        PageContent.AddHandler(RequestBringIntoViewEvent, OnRequestBringIntoView);
    }

    // A control scrolled into view, such as the next one Tab reaches, lands below the category bar instead of under it.
    private void OnRequestBringIntoView(object? sender, RequestBringIntoViewEventArgs e)
    {
        e.TargetRect = e.TargetRect.Inflate(new Thickness(0, HeadingInset, 0, 0));
    }

    // A category link scrolls that category's heading to just under the category bar, and hands the keyboard focus
    // to its first control so the next Tab carries on from there instead of back at the links.
    private void OnJumpToSection(object? sender, RoutedEventArgs e)
    {
        if ((sender as Control)?.DataContext is not ModSectionViewModel section)
            return;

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
        string? category = scrolledPastTop ? CategoryUnderBar() : null;

        CurrentCategory.Text = category;

        // Keep the bar measured so even the first jump can reserve its height.
        bool show = category is not null;
        CategoryBar.Opacity = show ? 1 : 0;
        CategoryBar.IsEnabled = show;
        CategoryBar.IsHitTestVisible = show;
    }

    // The last category whose heading has scrolled up under the category bar.
    private string? CategoryUnderBar()
    {
        string? current = null;
        foreach (ModSectionViewModel section in SectionList.Items.OfType<ModSectionViewModel>())
        {
            if (!section.HasTitle)
                continue;

            Point? top = SectionList.ContainerFromItem(section)?.TranslatePoint(new Point(0, 0), Scroller);
            if (top is null || top.Value.Y > HeadingInset)
                break;

            current = section.Title;
        }

        return current;
    }

    private void OnBackToTop(object? sender, RoutedEventArgs e)
    {
        ModSearch.Focus(NavigationMethod.Tab);
        Scroller.Offset = new Vector(Scroller.Offset.X, 0);
    }
}
