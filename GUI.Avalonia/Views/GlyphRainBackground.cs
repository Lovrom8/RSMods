using System;
using System.Diagnostics;
using System.Globalization;
using Avalonia;
using Avalonia.Controls;
using Avalonia.Media;
using Avalonia.Media.Immutable;
using Avalonia.Media.Imaging;
using Avalonia.Threading;
using Avalonia.VisualTree;
using RSMods.Services;

namespace RSMods.Views;

/// <summary>
/// Columns of guitar glyphs drifting down a band along the bottom of the window, in the theme accent at low opacity and
/// strongest at the bottom edge. Meant to sit behind the shell: it takes no input and no focus. It runs on its own
/// timer (about 20 fps), only while the window is shown and active, and draws one still frame when Windows has
/// animations off. The glyphs (mirrored, as in the film) are drawn once into a small bitmap; a frame copies cells out
/// of it, so the control's own code allocates nothing per frame.
/// </summary>
internal sealed class GlyphRainBackground : Control
{
    public static readonly StyledProperty<bool> EnabledProperty =
        AvaloniaProperty.Register<GlyphRainBackground, bool>(nameof(Enabled), true);

    private const double BandFraction = 0.34;
    private const double CellWidth = 24;
    private const double CellHeight = 22;
    private const double GlyphSize = 15;
    private const double PeakOpacity = 0.5;

    // A glyph's strength is rounded to one of these steps; each step has its own row in the glyph bitmap.
    private const int Levels = 10;
    private const double MaxStep = 0.25;

    private readonly GlyphRainField _field = new(Environment.TickCount);
    private readonly DispatcherTimer _timer;
    private readonly Stopwatch _clock = new();
    private RenderTargetBitmap? _atlas;
    private double _scale;
    private int _cellWidthPx;
    private int _cellHeightPx;
    private Color _color;
    private TimeSpan _last;
    private Window? _window;
    private bool _reducedMotion;

    public GlyphRainBackground()
    {
        IsHitTestVisible = false;
        Focusable = false;
        _timer = new DispatcherTimer(TimeSpan.FromMilliseconds(50), DispatcherPriority.Render, (_, _) => Tick());
    }

    /// <summary>Off draws nothing and stops the timer.</summary>
    public bool Enabled
    {
        get => GetValue(EnabledProperty);
        set => SetValue(EnabledProperty, value);
    }

    static GlyphRainBackground()
    {
        AffectsMeasure<GlyphRainBackground>(EnabledProperty);
        AffectsRender<GlyphRainBackground>(EnabledProperty);
    }

    protected override void OnAttachedToVisualTree(VisualTreeAttachmentEventArgs e)
    {
        base.OnAttachedToVisualTree(e);
        _window = this.GetVisualRoot() as Window;
        if (_window is not null)
        {
            _window.Activated += OnWindowStateChanged;
            _window.Deactivated += OnWindowStateChanged;
            _window.PropertyChanged += OnWindowPropertyChanged;
        }

        if (Application.Current is { } app)
        {
            app.ActualThemeVariantChanged += OnAppearanceChanged;
            app.ResourcesChanged += OnAppearanceChanged;
        }

        Reevaluate();
    }

    protected override void OnDetachedFromVisualTree(VisualTreeAttachmentEventArgs e)
    {
        base.OnDetachedFromVisualTree(e);
        _timer.Stop();
        _atlas?.Dispose();
        _atlas = null;
        if (_window is not null)
        {
            _window.Activated -= OnWindowStateChanged;
            _window.Deactivated -= OnWindowStateChanged;
            _window.PropertyChanged -= OnWindowPropertyChanged;
            _window = null;
        }

        if (Application.Current is { } app)
        {
            app.ActualThemeVariantChanged -= OnAppearanceChanged;
            app.ResourcesChanged -= OnAppearanceChanged;
        }
    }

    protected override void OnPropertyChanged(AvaloniaPropertyChangedEventArgs change)
    {
        base.OnPropertyChanged(change);
        if (change.Property == EnabledProperty)
            Reevaluate();
    }

    private void OnWindowStateChanged(object? sender, EventArgs e) => Reevaluate();

    private void OnWindowPropertyChanged(object? sender, AvaloniaPropertyChangedEventArgs e)
    {
        if (e.Property == WindowBase.IsActiveProperty || e.Property == Window.WindowStateProperty)
            Reevaluate();
    }

    private void OnAppearanceChanged(object? sender, EventArgs e) => InvalidateVisual();

    // The band is a fraction of the window; a short window still gets room for a few glyphs.
    protected override Size MeasureOverride(Size availableSize)
    {
        double height = double.IsInfinity(availableSize.Height) ? 0 : Math.Min(availableSize.Height, Math.Max(CellHeight * 6, availableSize.Height * BandFraction));
        return new Size(double.IsInfinity(availableSize.Width) ? 0 : availableSize.Width, height);
    }

    private bool ShouldRun =>
        Enabled && !_reducedMotion && _window is { IsActive: true, WindowState: not WindowState.Minimized };

    // One place decides whether the timer runs: the window is active and shown, the switch is on, animations are on.
    private void Reevaluate()
    {
        _reducedMotion = !SystemAnimations.AreEnabled();
        if (ShouldRun)
        {
            if (!_timer.IsEnabled)
            {
                _clock.Start();
                _last = _clock.Elapsed;
                _timer.Start();
            }
        }
        else
        {
            _timer.Stop();
        }

        InvalidateVisual();
    }

    private void Tick()
    {
        TimeSpan now = _clock.Elapsed;
        double seconds = Math.Min((now - _last).TotalSeconds, MaxStep);
        _last = now;
        _field.Step(seconds);
        InvalidateVisual();
    }

    // Every glyph at every strength step is drawn once into one small bitmap in the accent color; a frame only copies
    // cells out of it. Rebuilt when the accent or the display scale changes.
    private void EnsureAtlas(Color color, double scale)
    {
        if (_atlas is not null && color == _color && scale == _scale)
            return;

        _atlas?.Dispose();
        _color = color;
        _scale = scale;
        int glyphs = GlyphRainField.Glyphs.Length;
        _cellWidthPx = (int)Math.Ceiling(CellWidth * scale);
        _cellHeightPx = (int)Math.Ceiling(CellHeight * scale);
        _atlas = new RenderTargetBitmap(new PixelSize(glyphs * _cellWidthPx, Levels * _cellHeightPx), new Vector(96 * scale, 96 * scale));
        var typeface = new Typeface(new FontFamily("Cascadia Mono, Consolas, monospace"));
        using DrawingContext context = _atlas.CreateDrawingContext();
        for (int level = 0; level < Levels; level++)
        {
            var brush = new ImmutableSolidColorBrush(Color.FromArgb((byte)(color.A * PeakOpacity * (level + 1) / Levels), color.R, color.G, color.B));
            for (int g = 0; g < glyphs; g++)
            {
                var text = new FormattedText(GlyphRainField.Glyphs[g], CultureInfo.InvariantCulture, FlowDirection.LeftToRight, typeface, GlyphSize, brush);
                double cellLeft = g * _cellWidthPx / scale;
                double cellTop = level * _cellHeightPx / scale;
                double centreX = cellLeft + (CellWidth / 2);
                double centreY = cellTop + (CellHeight / 2);

                // Mirrored about the glyph's own centre, and a few turned a quarter or half turn, for the Matrix feel.
                Matrix flip = Matrix.CreateTranslation(-centreX, -centreY)
                    * Matrix.CreateScale(-1, 1)
                    * Matrix.CreateRotation((GlyphRainField.Glyphs[g].Length == 1 ? GlyphRainField.QuarterTurns(g) : 0) * Math.PI / 2)
                    * Matrix.CreateTranslation(centreX, centreY);
                using (context.PushTransform(flip))
                    context.DrawText(text, new Point(centreX - (text.Width / 2), centreY - (text.Height / 2)));
            }
        }
    }

    public override void Render(DrawingContext context)
    {
        if (!Enabled || Bounds.Width < CellWidth || Bounds.Height < CellHeight)
            return;

        if (!this.TryFindResource("SystemAccentColor", ActualThemeVariant, out object? found) || found is not Color accent)
            return;

        EnsureAtlas(accent, (this.GetVisualRoot() as TopLevel)?.RenderScaling ?? 1);
        int columns = (int)(Bounds.Width / CellWidth);
        int rows = (int)(Bounds.Height / CellHeight);
        if (columns != _field.Columns || rows != _field.Rows)
            _field.Resize(columns, rows);

        double left = (Bounds.Width - (columns * CellWidth)) / 2;
        double bandHeight = rows * CellHeight;
        double top = Bounds.Height - bandHeight;
        for (int c = 0; c < columns; c++)
        {
            if (!_field.IsFalling(c))
                continue;

            double head = _field.Head(c);
            int length = _field.Length(c);
            int salt = _field.Salt(c);
            int headRow = (int)Math.Floor(head);
            double offset = (head - headRow) * CellHeight;
            for (int i = 0; i < length; i++)
            {
                int row = headRow - i;
                if (row < 0 || row >= rows)
                    continue;

                double y = top + (row * CellHeight) + offset;
                double strength = GlyphRainField.Fade((y + (CellHeight / 2) - top) / bandHeight) * GlyphRainField.TrailStrength(i, length);
                int level = (int)(strength * Levels);
                if (level <= 0)
                    continue;

                int glyph = GlyphRainField.GlyphIndex(c, salt, row);
                context.DrawImage(
                    _atlas!,
                    new Rect(glyph * _cellWidthPx, (Math.Min(level, Levels) - 1) * _cellHeightPx, _cellWidthPx, _cellHeightPx),
                    new Rect(left + (c * CellWidth), Math.Round(y), CellWidth, CellHeight));
            }
        }
    }
}
