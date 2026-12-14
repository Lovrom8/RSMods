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
/// Columns of guitar glyphs drifting down a band along the bottom of the window, in the theme accent at low opacity (a
/// darker, stronger accent in the light theme) and strongest at the bottom edge. Meant to sit behind the shell: it takes no input and no focus. It runs on its own
/// timer (about 10 fps), only while the window is shown and active, and draws one still frame when Windows has
/// animations off. The glyphs (mirrored, or upright when asked) are drawn once into a small bitmap; a frame copies cells out
/// of it, so the control's own code allocates nothing per frame.
/// </summary>
internal sealed class GlyphRainBackground : Control
{
    public static readonly StyledProperty<bool> EnabledProperty =
        AvaloniaProperty.Register<GlyphRainBackground, bool>(nameof(Enabled), true);

    public static readonly StyledProperty<bool> UprightProperty =
        AvaloniaProperty.Register<GlyphRainBackground, bool>(nameof(Upright));

    private const double BandFraction = 0.34;
    private const double CellWidth = 24;
    private const double CellHeight = 22;
    private const double GlyphSize = 15;
    private const double PeakOpacity = 0.5;

    // On a light background the accent at half strength is too faint to read: the glyphs are drawn darker, stronger
    // and bold instead.
    private const double LightPeakOpacity = 0.9;
    private const double LightDarken = 0.6;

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
    private bool _light;
    private bool _upright;
    private TimeSpan _last;
    private Window? _window;
    private GlyphCell?[] _cells = [];
    private Color? _accent;

    public GlyphRainBackground()
    {
        IsHitTestVisible = false;
        Focusable = false;
        _timer = new DispatcherTimer(TimeSpan.FromMilliseconds(100), DispatcherPriority.Render, (_, _) => Tick());
    }

    /// <summary>Off draws nothing and stops the timer.</summary>
    public bool Enabled
    {
        get => GetValue(EnabledProperty);
        set => SetValue(EnabledProperty, value);
    }

    /// <summary>
    /// Off (the default) mirrors every glyph and turns a few; on draws them the right way round so the
    /// fret numbers, note names and tab marks can be read.
    /// </summary>
    public bool Upright
    {
        get => GetValue(UprightProperty);
        set => SetValue(UprightProperty, value);
    }

    static GlyphRainBackground()
    {
        AffectsMeasure<GlyphRainBackground>(EnabledProperty);
    }

    protected override void OnAttachedToVisualTree(VisualTreeAttachmentEventArgs e)
    {
        base.OnAttachedToVisualTree(e);
        _window = this.GetVisualRoot() as Window;
        _accent = null;
        if (_window is not null)
        {
            _window.ScalingChanged += OnAppearanceChanged;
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
        VisualChildren.Clear();
        _cells = [];
        if (_window is not null)
        {
            _window.ScalingChanged -= OnAppearanceChanged;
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
        if (change.Property == EnabledProperty || change.Property == IsEnabledProperty)
            Reevaluate();
        else if (change.Property == UprightProperty)
            Refresh();
    }

    private void OnWindowStateChanged(object? sender, EventArgs e) => Reevaluate();

    private void OnWindowPropertyChanged(object? sender, AvaloniaPropertyChangedEventArgs e)
    {
        if (e.Property == WindowBase.IsActiveProperty || e.Property == Window.WindowStateProperty)
            Reevaluate();
    }

    private void OnAppearanceChanged(object? sender, EventArgs e)
    {
        _accent = null;
        Refresh();
    }

    // The band is a fraction of the window; a short window still gets room for a few glyphs.
    protected override Size MeasureOverride(Size availableSize)
    {
        double height = double.IsInfinity(availableSize.Height) ? 0 : Math.Min(availableSize.Height, Math.Max(CellHeight * 6, availableSize.Height * BandFraction));
        return new Size(double.IsInfinity(availableSize.Width) ? 0 : availableSize.Width, height);
    }

    private bool ShouldRun =>
        Enabled && IsEnabled && _window is { IsActive: true, WindowState: not WindowState.Minimized };

    // One place decides whether the timer runs: the window is active and shown, the switch is on.
    private void Reevaluate()
    {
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

        Refresh();
    }

    private void Tick()
    {
        TimeSpan now = _clock.Elapsed;
        double seconds = Math.Min((now - _last).TotalSeconds, MaxStep);
        _last = now;
        _field.Step(seconds);
        Refresh();
    }

    // Every glyph at every strength step is drawn once into one small bitmap in the accent color; a frame only copies
    // cells out of it. Rebuilt when the accent, the theme or the display scale changes.
    private void EnsureAtlas(Color accent, bool light, bool upright, double scale)
    {
        if (_atlas is not null && accent == _color && light == _light && upright == _upright && scale == _scale)
            return;

        _atlas?.Dispose();
        _color = accent;
        _light = light;
        _upright = upright;
        _scale = scale;
        Color color = light
            ? Color.FromArgb(accent.A, (byte)(accent.R * LightDarken), (byte)(accent.G * LightDarken), (byte)(accent.B * LightDarken))
            : accent;
        double peak = light ? LightPeakOpacity : PeakOpacity;
        int glyphs = GlyphRainField.Glyphs.Length;
        _cellWidthPx = (int)Math.Ceiling(CellWidth * scale);
        _cellHeightPx = (int)Math.Ceiling(CellHeight * scale);
        _atlas = new RenderTargetBitmap(new PixelSize(glyphs * _cellWidthPx, Levels * _cellHeightPx), new Vector(96 * scale, 96 * scale));
        var typeface = new Typeface(new FontFamily("Cascadia Mono, Consolas, monospace"), weight: light ? FontWeight.Bold : FontWeight.Normal);
        using DrawingContext context = _atlas.CreateDrawingContext();

        // Subpixel (ClearType) text needs an opaque background to blend against; into this transparent bitmap it comes
        // out as broken specks once the atlas is copied over a light theme. Plain greyscale edges survive the copy.
        using var textMode = context.PushRenderOptions(new RenderOptions { TextRenderingMode = TextRenderingMode.Antialias });
        for (int level = 0; level < Levels; level++)
        {
            var brush = new ImmutableSolidColorBrush(Color.FromArgb((byte)(color.A * peak * (level + 1) / Levels), color.R, color.G, color.B));
            for (int g = 0; g < glyphs; g++)
            {
                var text = new FormattedText(GlyphRainField.Glyphs[g], CultureInfo.InvariantCulture, FlowDirection.LeftToRight, typeface, GlyphSize, brush);
                double cellLeft = g * _cellWidthPx / scale;
                double cellTop = level * _cellHeightPx / scale;
                double centreX = cellLeft + (CellWidth / 2);
                double centreY = cellTop + (CellHeight / 2);
                var origin = new Point(centreX - (text.Width / 2), centreY - (text.Height / 2));
                if (upright)
                {
                    context.DrawText(text, origin);
                    continue;
                }

                // Mirrored about the glyph's own centre, and a few turned a quarter or half turn, for the Matrix feel.
                Matrix flip = Matrix.CreateTranslation(-centreX, -centreY)
                    * Matrix.CreateScale(-1, 1)
                    * Matrix.CreateRotation((GlyphRainField.Glyphs[g].Length == 1 ? GlyphRainField.QuarterTurns(g) : 0) * Math.PI / 2)
                    * Matrix.CreateTranslation(centreX, centreY);
                using (context.PushTransform(flip))
                    context.DrawText(text, origin);
            }
        }
    }

    protected override Size ArrangeOverride(Size finalSize)
    {
        Refresh(finalSize);
        return finalSize;
    }

    private void Refresh() => Refresh(Bounds.Size);

    private void Refresh(Size size)
    {
        if (_window is null)
            return;

        if (_accent is null && this.TryFindResource("SystemAccentColor", ActualThemeVariant, out object? found))
            _accent = found as Color?;

        int columns = (int)(size.Width / CellWidth);
        int rows = (int)(size.Height / CellHeight);
        if (!Enabled || columns == 0 || rows == 0 || _accent is not Color accent)
        {
            VisualChildren.Clear();
            _cells = [];
            return;
        }

        EnsureAtlas(accent, ActualThemeVariant == Avalonia.Styling.ThemeVariant.Light, Upright, _window.RenderScaling);
        if (columns != _field.Columns || rows != _field.Rows)
            _field.Resize(columns, rows);

        int count = columns * GlyphRainField.MaxLength;
        if (_cells.Length != count)
        {
            VisualChildren.Clear();
            _cells = new GlyphCell[count];
        }

        double left = (size.Width - columns * CellWidth) / 2;
        double top = size.Height - rows * CellHeight;
        for (int c = 0; c < columns; c++)
            UpdateColumn(c, left + c * CellWidth, top);
    }

    private void UpdateColumn(int column, double x, double top)
    {
        double head = _field.Head(column);
        int length = _field.IsFalling(column) ? _field.Length(column) : 0;
        for (int i = 0; i < GlyphRainField.MaxLength; i++)
        {
            int index = column * GlyphRainField.MaxLength + i;
            int row = (int)Math.Floor(head) - i;
            int level = 0;
            if (i < length && row >= 0 && row < _field.Rows)
            {
                double fade = GlyphRainField.Fade((head - i + 0.5) / _field.Rows);
                level = (int)(fade * GlyphRainField.TrailStrength(i, length) * Levels);
            }

            if (level == 0)
            {
                if (_cells[index] is { IsVisible: true } previous)
                    previous.IsVisible = false;
                continue;
            }

            if (_cells[index] is not { } cell)
            {
                cell = new GlyphCell();
                _cells[index] = cell;
                VisualChildren.Add(cell);
            }

            int glyph = GlyphRainField.GlyphIndex(column, _field.Salt(column), row);
            var source = new Rect(glyph * _cellWidthPx, (Math.Min(level, Levels) - 1) * _cellHeightPx, _cellWidthPx, _cellHeightPx);
            double y = Math.Round(top + (head - i) * CellHeight);
            cell.Show(_atlas!, source, new Rect(x, y, CellWidth, CellHeight));
        }
    }

    // Moving a cell reuses its drawing until its glyph or brightness changes.
    private sealed class GlyphCell : Visual
    {
        private RenderTargetBitmap? _bitmap;
        private Rect _source;

        public void Show(RenderTargetBitmap bitmap, Rect source, Rect bounds)
        {
            IsVisible = true;
            Bounds = bounds;
            if (_bitmap == bitmap && _source == source)
                return;

            _bitmap = bitmap;
            _source = source;
            InvalidateVisual();
        }

        public override void Render(DrawingContext context)
        {
            if (_bitmap is not null)
                context.DrawImage(_bitmap, _source, new Rect(Bounds.Size));
        }
    }
}
