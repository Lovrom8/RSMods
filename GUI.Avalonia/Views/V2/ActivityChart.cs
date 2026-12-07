using System;
using System.Globalization;
using Avalonia;
using Avalonia.Automation;
using Avalonia.Automation.Peers;
using Avalonia.Controls;
using Avalonia.Controls.Documents;
using Avalonia.Data;
using Avalonia.Input;
using Avalonia.Media;
using Avalonia.Media.Immutable;

namespace RSMods.Views.V2;

/// <summary>
/// Song plays by path as three concentric 270 degree rings: Lead outside, then Rhythm, then Bass. Arc length uses
/// <see cref="ActivityScale"/>'s compressed scale; the labels carry the real counts. Clicking a ring or its label, or
/// Enter and Space on a focused ring, selects that path; arrow keys move between rings. Each ring is a child
/// control so it has its own focus and accessible name.
/// </summary>
internal sealed class ActivityChart : Panel
{
    // The drawing is laid out in this box and scaled to the control.
    internal const double DesignWidth = 290;
    internal const double DesignHeight = 250;
    internal const double CenterX = 160;
    internal const double CenterY = 126;
    private const double ChartMaxWidth = 280;

    public static readonly StyledProperty<long> LeadPlaysProperty =
        AvaloniaProperty.Register<ActivityChart, long>(nameof(LeadPlays));

    public static readonly StyledProperty<long> RhythmPlaysProperty =
        AvaloniaProperty.Register<ActivityChart, long>(nameof(RhythmPlays));

    public static readonly StyledProperty<long> BassPlaysProperty =
        AvaloniaProperty.Register<ActivityChart, long>(nameof(BassPlays));

    /// <summary>The path whose scores the page shows; clicking a ring changes it.</summary>
    public static readonly StyledProperty<string> SelectedPathProperty =
        AvaloniaProperty.Register<ActivityChart, string>(nameof(SelectedPath), ProfileStatisticsReader.Lead, defaultBindingMode: BindingMode.TwoWay);

    /// <summary>What the ring under the pointer, or else the focused ring, or else the selected one, stands for.</summary>
    public static readonly DirectProperty<ActivityChart, string> ReadoutProperty =
        AvaloniaProperty.RegisterDirect<ActivityChart, string>(nameof(Readout), o => o.Readout);

    private readonly ChartCenter _center = new();
    private readonly PathRing[] _rings;
    private PathRing? _hovered;
    private PathRing? _focused;
    private string _readout = string.Empty;

    public ActivityChart()
    {
        Background = Brushes.Transparent;
        AutomationProperties.SetName(this, "Song plays by path. Arc lengths use a compressed display scale; labels show actual counts.");

        _rings =
        [
            new PathRing(ProfileStatisticsReader.Lead, 94),
            new PathRing(ProfileStatisticsReader.Rhythm, 69),
            new PathRing(ProfileStatisticsReader.Bass, 44),
        ];
        Children.Add(_center);
        foreach (PathRing ring in _rings)
            Children.Add(ring);
        UpdateRings();
    }

    public long LeadPlays { get => GetValue(LeadPlaysProperty); set => SetValue(LeadPlaysProperty, value); }
    public long RhythmPlays { get => GetValue(RhythmPlaysProperty); set => SetValue(RhythmPlaysProperty, value); }
    public long BassPlays { get => GetValue(BassPlaysProperty); set => SetValue(BassPlaysProperty, value); }
    public string SelectedPath { get => GetValue(SelectedPathProperty); set => SetValue(SelectedPathProperty, value); }
    public string Readout => _readout;

    private long Total => LeadPlays + RhythmPlays + BassPlays;

    protected override void OnPropertyChanged(AvaloniaPropertyChangedEventArgs change)
    {
        base.OnPropertyChanged(change);
        if (change.Property == LeadPlaysProperty || change.Property == RhythmPlaysProperty ||
            change.Property == BassPlaysProperty || change.Property == SelectedPathProperty)
        {
            UpdateRings();
        }
    }

    private void UpdateRings()
    {
        long[] plays = [LeadPlays, RhythmPlays, BassPlays];
        long busiest = Math.Max(1, Math.Max(plays[0], Math.Max(plays[1], plays[2])));
        for (int i = 0; i < _rings.Length; i++)
        {
            PathRing ring = _rings[i];
            ring.Plays = plays[i];
            ring.Sweep = ActivityScale.Sweep(plays[i], busiest);
            ring.IsSelected = ring.PathName == SelectedPath;
            ring.Description = ActivityScale.Describe(ring.PathName, plays[i], Total);
            AutomationProperties.SetName(ring, ring.Description + " · filter scores");
            ring.InvalidateVisual();
        }

        _center.Total = Total;
        UpdateReadout();
    }

    private void UpdateReadout()
    {
        PathRing? shown = _hovered ?? _focused ?? Array.Find(_rings, r => r.IsSelected);
        SetAndRaise(ReadoutProperty, ref _readout, shown?.Description ?? string.Empty);
    }

    internal void Select(PathRing ring) => SelectedPath = ring.PathName;

    /// <summary>Focuses the ring <paramref name="step"/> places after <paramref name="from"/>, wrapping around.</summary>
    internal void MoveFocus(PathRing from, int step)
    {
        int next = (Array.IndexOf(_rings, from) + step + _rings.Length) % _rings.Length;
        _rings[next].Focus(NavigationMethod.Directional);
    }

    protected override Size MeasureOverride(Size availableSize)
    {
        double width = double.IsInfinity(availableSize.Width) ? ChartMaxWidth : Math.Min(availableSize.Width, ChartMaxWidth);
        var size = new Size(width, width * DesignHeight / DesignWidth);
        _center.Measure(size);
        foreach (PathRing ring in _rings)
            ring.Measure(size);
        return size;
    }

    protected override Size ArrangeOverride(Size finalSize)
    {
        _center.Arrange(new Rect(finalSize));
        foreach (PathRing ring in _rings)
            ring.Arrange(new Rect(finalSize));
        return finalSize;
    }

    // ---- Pointer: the rings don't take pointer input themselves, so one hit test decides which one is meant.

    protected override void OnPointerMoved(PointerEventArgs e)
    {
        base.OnPointerMoved(e);
        SetHovered(RingAt(e.GetPosition(this)));
    }

    protected override void OnPointerExited(PointerEventArgs e)
    {
        base.OnPointerExited(e);
        SetHovered(null);
    }

    protected override void OnPointerPressed(PointerPressedEventArgs e)
    {
        base.OnPointerPressed(e);
        if (!e.GetCurrentPoint(this).Properties.IsLeftButtonPressed || RingAt(e.GetPosition(this)) is not { } ring)
            return;

        Select(ring);
        ring.Focus(NavigationMethod.Pointer);
        e.Handled = true;
    }

    private PathRing? RingAt(Point point)
    {
        if (Bounds.Width <= 0)
            return null;
        double scale = DesignWidth / Bounds.Width;
        var design = new Point(point.X * scale, point.Y * scale);
        return Array.Find(_rings, r => r.Contains(design));
    }

    private void SetHovered(PathRing? ring)
    {
        if (ring == _hovered)
            return;
        if (_hovered is not null)
            _hovered.IsHovered = false;
        _hovered = ring;
        if (ring is not null)
            ring.IsHovered = true;
        Cursor = ring is null ? null : new Cursor(StandardCursorType.Hand);
        UpdateReadout();
    }

    // ---- Focus: keyboard focus shows the ring's readout the way hovering does.

    protected override void OnGotFocus(Avalonia.Input.GotFocusEventArgs e)
    {
        base.OnGotFocus(e);
        _focused = e.Source as PathRing;
        UpdateReadout();
    }

    protected override void OnLostFocus(Avalonia.Interactivity.RoutedEventArgs e)
    {
        base.OnLostFocus(e);
        if (e.Source is PathRing ring && ring == _focused)
            _focused = null;
        UpdateReadout();
    }
}

/// <summary>The total plays and "plays" under it, in the middle of the rings.</summary>
internal sealed class ChartCenter : Control
{
    public static readonly StyledProperty<long> TotalProperty = AvaloniaProperty.Register<ChartCenter, long>(nameof(Total));
    public static readonly StyledProperty<IBrush?> CaptionBrushProperty = AvaloniaProperty.Register<ChartCenter, IBrush?>(nameof(CaptionBrush));

    static ChartCenter()
    {
        IsHitTestVisibleProperty.OverrideDefaultValue<ChartCenter>(false);
        AffectsRender<ChartCenter>(TotalProperty, CaptionBrushProperty);
    }

    public long Total { get => GetValue(TotalProperty); set => SetValue(TotalProperty, value); }
    public IBrush? CaptionBrush { get => GetValue(CaptionBrushProperty); set => SetValue(CaptionBrushProperty, value); }

    public override void Render(DrawingContext context)
    {
        double scale = Bounds.Width / ActivityChart.DesignWidth;
        using var _ = context.PushTransform(Matrix.CreateScale(scale, scale));
        FontFamily font = TextElement.GetFontFamily(this);

        var total = new FormattedText(ActivityScale.FormatCount(Total), CultureInfo.InvariantCulture, FlowDirection.LeftToRight,
            new Typeface(font, FontStyle.Normal, FontWeight.SemiBold), 21, TextElement.GetForeground(this));
        context.DrawText(total, new Point(ActivityChart.CenterX - total.Width / 2, ActivityChart.CenterY + 1 - total.Baseline));

        var caption = new FormattedText("plays", CultureInfo.InvariantCulture, FlowDirection.LeftToRight,
            new Typeface(font, FontStyle.Normal, FontWeight.Medium), 17, CaptionBrush);
        context.DrawText(caption, new Point(ActivityChart.CenterX - caption.Width / 2, ActivityChart.CenterY + 21 - caption.Baseline));
    }
}

/// <summary>One path's ring: a track, the arc over it and the label with its count. Drawn in the chart's design box.</summary>
internal sealed class PathRing : Control
{
    private const double StrokeWidth = 16;
    private const double LabelRight = 148;

    public static readonly StyledProperty<bool> IsSelectedProperty = AvaloniaProperty.Register<PathRing, bool>(nameof(IsSelected));
    public static readonly StyledProperty<IBrush?> ArcBrushProperty = AvaloniaProperty.Register<PathRing, IBrush?>(nameof(ArcBrush));
    public static readonly StyledProperty<IBrush?> LabelBrushProperty = AvaloniaProperty.Register<PathRing, IBrush?>(nameof(LabelBrush));
    public static readonly StyledProperty<IBrush?> TrackBrushProperty = AvaloniaProperty.Register<PathRing, IBrush?>(nameof(TrackBrush));
    public static readonly StyledProperty<IBrush?> SelectedTrackBrushProperty = AvaloniaProperty.Register<PathRing, IBrush?>(nameof(SelectedTrackBrush));
    public static readonly StyledProperty<IBrush?> FocusBrushProperty = AvaloniaProperty.Register<PathRing, IBrush?>(nameof(FocusBrush));
    public static readonly StyledProperty<double> UnselectedLabelOpacityProperty = AvaloniaProperty.Register<PathRing, double>(nameof(UnselectedLabelOpacity), 1);

    private bool _showFocus;

    static PathRing()
    {
        FocusableProperty.OverrideDefaultValue<PathRing>(true);
        IsHitTestVisibleProperty.OverrideDefaultValue<PathRing>(false);
        AffectsRender<PathRing>(IsSelectedProperty, ArcBrushProperty, LabelBrushProperty, TrackBrushProperty,
            SelectedTrackBrushProperty, FocusBrushProperty, UnselectedLabelOpacityProperty);
    }

    public PathRing(string pathName, double radius)
    {
        PathName = pathName;
        Radius = radius;
        Classes.Add(pathName.ToLowerInvariant());
        // The ring shows its own focus; the default adorner would box the whole chart.
        FocusAdorner = null;
    }

    public string PathName { get; }
    public double Radius { get; }
    public long Plays { get; set; }

    /// <summary>The arc's sweep in degrees, from <see cref="ActivityScale.Sweep"/>.</summary>
    public double Sweep { get; set; }

    /// <summary>"Lead: 1,161 plays · 64.8% of plays".</summary>
    public string Description { get; set; } = string.Empty;

    internal bool IsHovered
    {
        get => _hovered;
        set
        {
            _hovered = value;
            InvalidateVisual();
        }
    }

    private bool _hovered;

    public bool IsSelected { get => GetValue(IsSelectedProperty); set => SetValue(IsSelectedProperty, value); }
    public IBrush? ArcBrush { get => GetValue(ArcBrushProperty); set => SetValue(ArcBrushProperty, value); }
    public IBrush? LabelBrush { get => GetValue(LabelBrushProperty); set => SetValue(LabelBrushProperty, value); }
    public IBrush? TrackBrush { get => GetValue(TrackBrushProperty); set => SetValue(TrackBrushProperty, value); }
    public IBrush? SelectedTrackBrush { get => GetValue(SelectedTrackBrushProperty); set => SetValue(SelectedTrackBrushProperty, value); }
    public IBrush? FocusBrush { get => GetValue(FocusBrushProperty); set => SetValue(FocusBrushProperty, value); }
    public double UnselectedLabelOpacity { get => GetValue(UnselectedLabelOpacityProperty); set => SetValue(UnselectedLabelOpacityProperty, value); }

    protected override AutomationPeer OnCreateAutomationPeer() => new PathRingPeer(this);

    // ---- Geometry

    /// <summary>The arc from twelve o'clock clockwise by <paramref name="degrees"/> on this ring's radius.</summary>
    private StreamGeometry ArcGeometry(double degrees)
    {
        double angle = (degrees - 90) * Math.PI / 180;
        var geometry = new StreamGeometry();
        using (StreamGeometryContext context = geometry.Open())
        {
            context.BeginFigure(new Point(ActivityChart.CenterX, ActivityChart.CenterY - Radius), false);
            context.ArcTo(
                new Point(ActivityChart.CenterX + Radius * Math.Cos(angle), ActivityChart.CenterY + Radius * Math.Sin(angle)),
                new Size(Radius, Radius), 0, degrees > 180, SweepDirection.Clockwise);
            context.EndFigure(false);
        }
        return geometry;
    }

    private FormattedText Label()
    {
        string count = ActivityScale.FormatCount(Plays);
        var text = new FormattedText($"{PathName} {count}", CultureInfo.InvariantCulture, FlowDirection.LeftToRight,
            new Typeface(TextElement.GetFontFamily(this), FontStyle.Normal, FontWeight.Medium), 20, LabelBrush);
        text.SetFontWeight(FontWeight.SemiBold, PathName.Length + 1, count.Length);
        return text;
    }

    /// <summary>Whether a point in the design box is on this ring's stroke or its label.</summary>
    internal bool Contains(Point point)
    {
        double dx = point.X - ActivityChart.CenterX;
        double dy = point.Y - ActivityChart.CenterY;
        double angle = Math.Atan2(dx, -dy) * 180 / Math.PI;
        if (angle < 0)
            angle += 360;
        if (Math.Abs(Math.Sqrt(dx * dx + dy * dy) - Radius) <= StrokeWidth / 2 + 3 &&
            (angle <= ActivityScale.TrackSweep + 4 || angle >= 356))
        {
            return true;
        }

        FormattedText label = Label();
        double top = ActivityChart.CenterY + 6 - Radius - label.Baseline;
        return new Rect(LabelRight - label.Width - 4, top - 2, label.Width + 8, label.Height + 4).Contains(point);
    }

    // ---- Drawing

    public override void Render(DrawingContext context)
    {
        double scale = Bounds.Width / ActivityChart.DesignWidth;
        using var _ = context.PushTransform(Matrix.CreateScale(scale, scale));

        IBrush? track = IsSelected ? SelectedTrackBrush : TrackBrush;
        var trackPen = new Pen(_showFocus ? FocusBrush : track, StrokeWidth, lineCap: PenLineCap.Round);
        using (context.PushOpacity(_showFocus ? 0.6 : 1))
            context.DrawGeometry(null, trackPen, ArcGeometry(ActivityScale.TrackSweep));

        if (Plays > 0)
        {
            var arcPen = new Pen(IsHovered ? Brighter(ArcBrush) : ArcBrush, StrokeWidth, lineCap: PenLineCap.Round);
            context.DrawGeometry(null, arcPen, ArcGeometry(Sweep));
        }

        FormattedText label = Label();
        using (context.PushOpacity(IsSelected ? 1 : UnselectedLabelOpacity))
            context.DrawText(label, new Point(LabelRight - label.Width, ActivityChart.CenterY + 6 - Radius - label.Baseline));
    }

    // The hover cue: a tenth brighter.
    private static IBrush? Brighter(IBrush? brush)
    {
        if (brush is not ISolidColorBrush solid)
            return brush;
        static byte Up(byte channel) => (byte)Math.Min(255, channel * 1.1);
        Color c = solid.Color;
        return new ImmutableSolidColorBrush(Color.FromArgb(c.A, Up(c.R), Up(c.G), Up(c.B)));
    }

    // ---- Keyboard

    protected override void OnGotFocus(GotFocusEventArgs e)
    {
        base.OnGotFocus(e);
        _showFocus = e.NavigationMethod != NavigationMethod.Pointer;
        InvalidateVisual();
    }

    protected override void OnLostFocus(Avalonia.Interactivity.RoutedEventArgs e)
    {
        base.OnLostFocus(e);
        _showFocus = false;
        InvalidateVisual();
    }

    protected override void OnKeyDown(KeyEventArgs e)
    {
        base.OnKeyDown(e);
        if (Parent is not ActivityChart chart)
            return;

        switch (e.Key)
        {
            case Key.Enter or Key.Space:
                chart.Select(this);
                break;
            case Key.Right or Key.Down:
                chart.MoveFocus(this, 1);
                break;
            case Key.Left or Key.Up:
                chart.MoveFocus(this, -1);
                break;
            default:
                return;
        }

        e.Handled = true;
    }

    /// <summary>A ring reads as a button: it filters the scores to its path.</summary>
    private sealed class PathRingPeer(PathRing owner) : ControlAutomationPeer(owner)
    {
        protected override AutomationControlType GetAutomationControlTypeCore() => AutomationControlType.Button;
        protected override bool IsContentElementCore() => true;
        protected override bool IsControlElementCore() => true;
    }
}
