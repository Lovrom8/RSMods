using Avalonia;
using Avalonia.Controls;

namespace RSMods.Views.V2;

/// <summary>
/// The one container every v2 page sits in: its content is as wide as the window allows up to
/// <see cref="ContentMaxWidth"/> and is centred horizontally, so a wide window splits the empty space evenly
/// left and right instead of stretching rows.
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
        double width = double.IsInfinity(availableSize.Width) ? Child.DesiredSize.Width : availableSize.Width;
        return new Size(width, Child.DesiredSize.Height);
    }

    protected override Size ArrangeOverride(Size finalSize)
    {
        if (Child is null)
            return finalSize;
        double width = System.Math.Min(finalSize.Width, ContentMaxWidth);
        Child.Arrange(new Rect((finalSize.Width - width) / 2, 0, width, finalSize.Height));
        return finalSize;
    }
}
