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
        PageContent.AddHandler(Button.ClickEvent, OnButtonClick);
    }

    // A control reached with Tab starts below the top edge.
    private void OnRequestBringIntoView(object? sender, RequestBringIntoViewEventArgs e)
    {
        e.TargetRect = e.TargetRect.Inflate(new Thickness(0, HeadingInset, 0, 0));
    }

    // Raised before the card is hidden. Its button would take the keyboard focus with it, so the next card's gets it.
    private void OnButtonClick(object? sender, RoutedEventArgs e)
    {
        if (e.Source is not Button { DataContext: ModCardViewModel { IsHidden: false } } hide || !hide.Classes.Contains("hidemod"))
            return;

        bool usedKeyboard = hide.Classes.Contains(":focus-visible");
        bool cardStays = DataContext is ModsPageViewModel { ShowsHiddenMods: true };
        if (!usedKeyboard || cardStays)
            return;

        List<Button> hideButtons = PageContent.GetVisualDescendants().OfType<Button>()
            .Where(button => button.Classes.Contains("hidemod") && button.IsEffectivelyVisible)
            .ToList();
        int index = hideButtons.IndexOf(hide);
        Button? neighbour = hideButtons.ElementAtOrDefault(index + 1) ?? hideButtons.ElementAtOrDefault(index - 1);
        neighbour?.Focus(NavigationMethod.Tab);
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

    // Show the search result's card before the window looks for its editor.
    public void Reveal(ModCard card)
    {
        if (DataContext is not ModsPageViewModel page)
            return;

        page.RevealHidden(card);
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
        UpdateLayout();
    }

}
