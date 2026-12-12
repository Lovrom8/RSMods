using Avalonia;
using Avalonia.Automation;
using Avalonia.Controls;
using Avalonia.Controls.Shapes;
using Avalonia.Layout;
using Avalonia.Media;
using RSMods.Util;

namespace RSMods.Views.V2;

/// <summary>
/// The Hotkeys page keyboard: one ordinary control per key, placed from <see cref="KeyboardLayout"/>. A key's look
/// comes from its classes in V2Styles (hotkey, game, shared), and each state has a mark besides colour: a dot for an
/// RSMods hotkey, hatching and a lock for a key something else uses, a count for a key several commands share. Hover
/// shows the key's tooltip. Nothing here is clickable.
/// </summary>
internal sealed class KeyboardCanvas : Canvas
{
    /// <summary>One key width in pixels before the keyboard is scaled to fit.</summary>
    public const double Unit = 36;
    private const double Gap = 3;

    public static readonly StyledProperty<KeyboardMapResult?> MapProperty =
        AvaloniaProperty.Register<KeyboardCanvas, KeyboardMapResult?>(nameof(Map));

    public KeyboardMapResult? Map
    {
        get => GetValue(MapProperty);
        set => SetValue(MapProperty, value);
    }

    public KeyboardCanvas()
    {
        Width = KeyboardLayout.Width * Unit;
        Height = KeyboardLayout.Height * Unit;
    }

    protected override void OnPropertyChanged(AvaloniaPropertyChangedEventArgs change)
    {
        base.OnPropertyChanged(change);
        if (change.Property == MapProperty)
            Rebuild();
    }

    private void Rebuild()
    {
        Children.Clear();
        if (Map is null)
            return;

        foreach (MappedKey key in Map.Keys)
        {
            Control control = BuildKey(key);
            SetLeft(control, key.Cap.X * Unit);
            SetTop(control, key.Cap.Y * Unit);
            Children.Add(control);
        }
    }

    private static Control BuildKey(MappedKey key)
    {
        var face = new Grid();
        face.Children.Add(new TextBlock
        {
            Classes = { "kblabel" },
            Text = key.Cap.Label,
            HorizontalAlignment = HorizontalAlignment.Left,
            VerticalAlignment = VerticalAlignment.Top,
        });

        // Marks sit bottom right, under the label: the lock, then the dot or the count.
        var marks = new StackPanel
        {
            Orientation = Orientation.Horizontal,
            Spacing = 2,
            HorizontalAlignment = HorizontalAlignment.Right,
            VerticalAlignment = VerticalAlignment.Bottom,
        };
        if (key.IsGame)
            marks.Children.Add(new Avalonia.Controls.Shapes.Path { Classes = { "kblock" }, Data = LockGeometry });
        if (key.IsShared)
            marks.Children.Add(new Border
            {
                Classes = { "kbcount" },
                Child = new TextBlock { Text = key.Commands.Count.ToString() },
            });
        else if (key.IsBound)
            marks.Children.Add(new Ellipse { Classes = { "kbdot" }, VerticalAlignment = VerticalAlignment.Center });
        face.Children.Add(marks);

        var border = new Border
        {
            Classes = { "kbkey" },
            Width = key.Cap.Width * Unit - Gap,
            Height = key.Cap.Height * Unit - Gap,
            Child = face,
        };
        border.Classes.Set("hotkey", key.IsBound);
        border.Classes.Set("game", key.IsGame);
        border.Classes.Set("shared", key.IsShared);
        ToolTip.SetTip(border, key.Tooltip);
        ToolTip.SetShowDelay(border, 150);
        AutomationProperties.SetName(border, key.Tooltip.Replace('\n', ' '));

        if (!key.IsGame)
            return border;

        // The hatching sits over the key's fill, under its label and marks.
        face.Children.Insert(0, new Border { Classes = { "kbhatch" }, Margin = new Thickness(-4, -2) });
        return border;
    }

    private static readonly Geometry LockGeometry = Geometry.Parse(
        "M2.5,6 L2.5,4 C2.5,1.6 7.5,1.6 7.5,4 L7.5,6 M1,6 L9,6 L9,12 L1,12 Z");
}
