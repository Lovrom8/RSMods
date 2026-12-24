#nullable enable
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Linq;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using RSMods.Core.Midi;
using RSMods.Util;

namespace RSMods.ViewModels;

/// <summary>A pitch shift in the semitone trigger picker: "-2: 2 semitones down".</summary>
internal sealed record ShiftOption(int Shift)
{
    public string Text => Shift == 0 ? "0: no shift" : $"{(Shift > 0 ? "+" : "")}{Shift}: {PedalTriggers.DescribeShift(Shift)}";
    public override string ToString() => Text;
}

/// <summary>
/// The Software Pedal's MIDI setup, broken out of the four stored strings: for drop tuning (semitones) and for true
/// tuning (A other than 440 Hz), how to send (PC or CC, channel, controller, the value at song end) and a table of
/// what to send for each shift or pitch. Each part writes back only when it changed, so an untouched hand-typed value
/// stays as it was.
/// </summary>
internal sealed class SoftwarePedalViewModel
{
    private const string Section = "[Toggle Switches]";

    public SoftwarePedalViewModel(bool playerTwo = false)
    {
        string suffix = playerTwo ? "P2" : string.Empty;
        Semitones = new PedalSectionViewModel(
            "AutoTuneForSoftwareSemitoneSettings" + suffix, "AutoTuneForSoftwareSemitoneTriggers" + suffix,
            defaultController: 0, isSemitone: true);
        TrueTuning = new PedalSectionViewModel(
            "AutoTuneForSoftwareTrueTuningSettings" + suffix, "AutoTuneForSoftwareTrueTuningTriggers" + suffix,
            defaultController: 1, isSemitone: false);
        Semitones.Changed += (_, _) => Changed?.Invoke(this, EventArgs.Empty);
        TrueTuning.Changed += (_, _) => Changed?.Invoke(this, EventArgs.Empty);
    }

    public PedalSectionViewModel Semitones { get; }
    public PedalSectionViewModel TrueTuning { get; }

    /// <summary>Raised when the user changes anything, so the screen can save.</summary>
    public event EventHandler? Changed;

    public void Load(IniManager ini)
    {
        Semitones.Load(ini, Section);
        TrueTuning.Load(ini, Section);
    }

    public void WriteBack(IniManager ini)
    {
        Semitones.WriteBack(ini, Section);
        TrueTuning.WriteBack(ini, Section);
    }
}

/// <summary>One half of the Software Pedal: how it sends, and the trigger table.</summary>
internal sealed partial class PedalSectionViewModel : ObservableObject
{
    public static IReadOnlyList<string> SendOptions { get; } = ["Off", "Program Change (PC)", "Control Change (CC)"];
    public static IReadOnlyList<ShiftOption> ShiftOptions { get; } = Enumerable.Range(-24, 49).Reverse().Select(s => new ShiftOption(s)).ToList();

    private readonly string _settingsKey;
    private readonly string _triggersKey;
    private readonly int _defaultController;
    private string _loadedSettings = string.Empty;
    private string _loadedTriggers = string.Empty;
    private bool _loading;

    public PedalSectionViewModel(string settingsKey, string triggersKey, int defaultController, bool isSemitone)
    {
        _settingsKey = settingsKey;
        _triggersKey = triggersKey;
        _defaultController = defaultController;
        IsSemitone = isSemitone;
        Rows.CollectionChanged += (_, _) => RowsChanged();
    }

    public bool IsSemitone { get; }
    public bool IsTrueTuning => !IsSemitone;

    public event EventHandler? Changed;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(IsOn), nameof(IsControlChange))]
    private int _sendIndex;

    [ObservableProperty] private decimal? _channel = 1;
    [ObservableProperty] private decimal? _controller;
    [ObservableProperty] private decimal? _endValue = 0;

    public bool IsOn => SendIndex != (int)PedalMessageType.Off;
    public bool IsControlChange => SendIndex == (int)PedalMessageType.ControlChange;

    public ObservableCollection<PedalTriggerRowViewModel> Rows { get; } = [];
    public bool HasRows => Rows.Count > 0;

    /// <summary>A note about the stored value or the table: entries that couldn't be read, or a repeated shift.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(HasWarning))]
    private string? _warning;

    public bool HasWarning => Warning is not null;
    private string? _loadWarning;

    partial void OnSendIndexChanged(int value) => Edited();
    partial void OnChannelChanged(decimal? value) => Edited();
    partial void OnControllerChanged(decimal? value) => Edited();
    partial void OnEndValueChanged(decimal? value) => Edited();

    [RelayCommand]
    private void AddRow()
    {
        var used = Rows.Select(r => r.Key).ToHashSet();
        int key = IsSemitone
            ? Enumerable.Range(1, 24).Select(n => -n).FirstOrDefault(n => !used.Contains(n), 0)
            : new[] { 432, 435, 438, 442, 444, 446 }.FirstOrDefault(n => !used.Contains(n), 441);
        Rows.Add(NewRow(new PedalTrigger(key, 0)));
    }

    public void Load(IniManager ini, string section)
    {
        _loading = true;
        try
        {
            _loadedSettings = ini.TryGetString(section, _settingsKey, out string settings) ? settings : string.Empty;
            _loadedTriggers = ini.TryGetString(section, _triggersKey, out string triggersText) ? triggersText : string.Empty;

            PedalMessage message = PedalMessage.Parse(_loadedSettings, _defaultController);
            SendIndex = (int)message.Type;
            Channel = message.Channel;
            Controller = message.Controller;
            EndValue = message.EndValue;

            foreach (PedalTriggerRowViewModel row in Rows)
                row.PropertyChanged -= OnRowChanged;
            Rows.Clear();
            TableEdited = false;
            List<PedalTrigger> triggers = PedalTriggers.Parse(_loadedTriggers, out bool problems);
            foreach (PedalTrigger trigger in triggers)
                Rows.Add(NewRow(trigger));

            _loadWarning = problems ? "Some saved entries couldn't be read and were left out. They are removed when this table is next changed." : null;
            UpdateWarning();
        }
        finally
        {
            _loading = false;
        }
    }

    /// <summary>Writes a part only if the user changed it since it was loaded.</summary>
    public void WriteBack(IniManager ini, string section)
    {
        string settings = Message().Serialize();
        if (settings != PedalMessage.Parse(_loadedSettings, _defaultController).Serialize())
        {
            ini.SetString(section, _settingsKey, settings);
            _loadedSettings = settings;
        }

        string triggers = PedalTriggers.Serialize(Rows.Select(r => new PedalTrigger(r.Key, r.Value)));
        if (TableEdited && (_loadWarning is not null || triggers != PedalTriggers.Serialize(PedalTriggers.Parse(_loadedTriggers, out _))))
        {
            ini.SetString(section, _triggersKey, triggers);
            _loadedTriggers = triggers;
            _loadWarning = null;
            UpdateWarning();
        }
        TableEdited = false;
    }

    private bool TableEdited { get; set; }

    private PedalMessage Message() => new(
        (PedalMessageType)SendIndex,
        (int)Math.Clamp(Channel ?? 1, 1, 16),
        (int)Math.Clamp(Controller ?? _defaultController, 0, 127),
        (int)Math.Clamp(EndValue ?? 0, 0, 127));

    private PedalTriggerRowViewModel NewRow(PedalTrigger trigger)
    {
        var row = new PedalTriggerRowViewModel(trigger, IsSemitone, r => Rows.Remove(r));
        row.PropertyChanged += OnRowChanged;
        return row;
    }

    private void OnRowChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName is nameof(PedalTriggerRowViewModel.Key) or nameof(PedalTriggerRowViewModel.Value))
        {
            TableEdited = true;
            UpdateWarning();
            Edited();
        }
    }

    private void RowsChanged()
    {
        OnPropertyChanged(nameof(HasRows));
        if (_loading)
            return;
        TableEdited = true;
        UpdateWarning();
        Edited();
    }

    private void UpdateWarning()
    {
        var repeated = Rows.GroupBy(r => r.Key).Where(g => g.Count() > 1).Select(g => g.First().KeyText).ToList();
        Warning = repeated.Count > 0
            ? $"{string.Join(", ", repeated)} is listed more than once. Only the first one is used."
            : _loadWarning;
    }

    private void Edited()
    {
        if (!_loading)
            Changed?.Invoke(this, EventArgs.Empty);
    }
}

/// <summary>One trigger row: when the song needs this shift (or this A pitch), send this value.</summary>
internal sealed partial class PedalTriggerRowViewModel : ObservableObject
{
    private readonly Action<PedalTriggerRowViewModel> _remove;
    private readonly bool _isSemitone;

    public PedalTriggerRowViewModel(PedalTrigger trigger, bool isSemitone, Action<PedalTriggerRowViewModel> remove)
    {
        _isSemitone = isSemitone;
        _remove = remove;
        _shift = PedalSectionViewModel.ShiftOptions.FirstOrDefault(o => o.Shift == trigger.Key) ?? new ShiftOption(trigger.Key);
        _hertz = trigger.Key;
        _midiValue = trigger.Value;
    }

    /// <summary>The semitone shift picked; semitone rows only.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(Key))]
    private ShiftOption _shift;

    /// <summary>The song's A in whole Hz; true-tuning rows only.</summary>
    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(Key))]
    private decimal? _hertz;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(Value))]
    private decimal? _midiValue;

    public int Key => _isSemitone ? Shift.Shift : (int)Math.Clamp(Hertz ?? 440, 0, 10000);
    public int Value => (int)Math.Clamp(MidiValue ?? 0, 0, 127);
    public string KeyText => _isSemitone ? Shift.Text : $"A = {Key} Hz";

    [RelayCommand]
    private void Remove() => _remove(this);
}
