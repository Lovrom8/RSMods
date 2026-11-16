#nullable enable
using System.Collections.Generic;
using System.ComponentModel;
using System.Linq;
using CommunityToolkit.Mvvm.ComponentModel;

namespace RSMods.Core.Settings;

/// <summary>Something the v2 pages show as one switch: a mod entry, a whole mod, or a group of mods.</summary>
public interface IModSwitch : INotifyPropertyChanged
{
    bool IsOn { get; set; }
}

/// <summary>
/// One switch over several parts that keep their own switches (the Riff Repeater card, Scene &amp; highway cleanup).
/// It has no INI key of its own: it is on while any part is on. Turning it off remembers which parts were on, for
/// this session only; turning it on restores those, or every part when nothing is remembered.
/// </summary>
public sealed class ModSwitchGroup : ObservableObject, IModSwitch
{
    private readonly IReadOnlyList<IModSwitch> _parts;
    private List<IModSwitch>? _remembered;
    private bool _isOn;

    public ModSwitchGroup(IReadOnlyList<IModSwitch> parts)
    {
        _parts = parts;
        _isOn = parts.Any(p => p.IsOn);
        foreach (IModSwitch part in parts)
            part.PropertyChanged += OnPartChanged;
    }

    public IReadOnlyList<IModSwitch> Parts => _parts;

    public bool IsOn
    {
        get => _isOn;
        set
        {
            if (value == _parts.Any(p => p.IsOn))
                return;

            if (!value)
            {
                _remembered = _parts.Where(p => p.IsOn).ToList();
                foreach (IModSwitch part in _parts)
                    part.IsOn = false;
            }
            else
            {
                IReadOnlyList<IModSwitch> restore = _remembered is { Count: > 0 } ? _remembered : _parts;
                _remembered = null;
                foreach (IModSwitch part in _parts)
                    part.IsOn = restore.Contains(part);
            }
        }
    }

    private void OnPartChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName != nameof(IModSwitch.IsOn))
            return;

        bool isOn = _parts.Any(p => p.IsOn);
        if (isOn == _isOn)
            return;
        _isOn = isOn;
        OnPropertyChanged(nameof(IsOn));
    }
}
