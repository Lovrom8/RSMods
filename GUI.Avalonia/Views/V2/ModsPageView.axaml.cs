using Avalonia;
using Avalonia.Controls;
using Avalonia.Input;
using Avalonia.Interactivity;
using Avalonia.VisualTree;
using RSMods.Core.Settings;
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
        SectionList.ScrollIntoView(section);
        UpdateLayout();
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

    // Realize the search result before the window looks for its editor.
    public void Reveal(ModCard card)
    {
        if (DataContext is not ModsPageViewModel page)
            return;

        if (page.IsByCategoryView)
        {
            var match = page.Categories.SelectMany(category => category.Mods)
                .FirstOrDefault(mod => mod.Card.Card == card);
            match?.SelectCommand.Execute(null);
            UpdateLayout();
            return;
        }

        bool ContainsCard(object item) => item switch
        {
            ModCardViewModel model => model.Card == card,
            ModGroupBlockViewModel group => group.Cards.Any(model => model.Card == card),
            _ => false,
        };

        var section = page.Sections.FirstOrDefault(section => section.Items.Any(ContainsCard));
        if (section is null)
            return;

        section.IsExpanded = true;
        SectionList.ScrollIntoView(section);
        UpdateLayout();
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
