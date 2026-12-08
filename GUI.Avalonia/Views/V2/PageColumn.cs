using Avalonia;
using Avalonia.Controls;

namespace RSMods.Views.V2;

/// <summary>
/// The one container every v2 page sits in: its content is as wide as the window allows up to
/// <see cref="ContentMaxWidth"/> and stays at the left edge, so a wide window leaves empty space on the right
/// instead of stretching rows or centring the page.
/// </summary>
internal sealed class PageColumn : Decorator
{
    public static readonly StyledProperty<double> ContentMaxWidthProperty =
        AvaloniaProperty.Register<PageColumn, double>(nameof(ContentMaxWidth), 1100);

    public double ContentMaxWidth
    {
        get => GetValue(ContentMaxWidthProperty);
        set => SetValue(ContentMaxWidthProperty, value);
    }

    static PageColumn() => AffectsMeasure<PageColumn>(ContentMaxWidthProperty);

    protected override Size MeasureOverride(Size availableSize)
    {
        if (Child is null)
            return default;
        Child.Measure(new Size(System.Math.Min(availableSize.Width, ContentMaxWidth), availableSize.Height));
        double width = double.IsInfinity(availableSize.Width) ? Child.DesiredSize.Width : System.Math.Min(availableSize.Width, ContentMaxWidth);
        return new Size(width, Child.DesiredSize.Height);
    }

    protected override Size ArrangeOverride(Size finalSize)
    {
        if (Child is null)
            return finalSize;
        Child.Arrange(new Rect(0, 0, System.Math.Min(finalSize.Width, ContentMaxWidth), finalSize.Height));
        return finalSize;
    }
}
