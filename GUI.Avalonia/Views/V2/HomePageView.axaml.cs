using Avalonia;
using Avalonia.Controls;

namespace RSMods.Views.V2;

internal sealed partial class HomePageView : UserControl
{
    // The stats column (560) and the chart column (280) with their gap, plus the page gutters.
    private const double SideBySideWidth = 560 + 20 + 280 + 64;

    public HomePageView()
    {
        InitializeComponent();
        SizeChanged += (_, e) => StatsGrid.Classes.Set("narrow", e.NewSize.Width < SideBySideWidth);
    }
}
