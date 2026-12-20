#nullable enable
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Globalization;
using System.Linq;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;

namespace RSMods.Core.Settings;

/// <summary>
/// The Nonstop Play time list: one row per choice on the game's PLAY TIME slider, each a number of minutes or hours,
/// or no limit. The INI keeps the list in minutes, with 0 for no limit, such as "15, 30, 90, 240, 0".
/// </summary>
public sealed partial class PlayTimeListFieldViewModel : SettingFieldViewModel
{
    /// <summary>The manifest's editor name for this list.</summary>
    public const string EditorName = "PlayTimeList";

    private string _initialValue = "";
    private bool _rebuilding;

    public PlayTimeListFieldViewModel(SettingDescriptor descriptor) : base(descriptor)
    {
        Rows.CollectionChanged += (_, _) => OnRowsChanged();
        SetRows(PlayTimeChoices.GameDefault);
        _initialValue = Value;
        IsDirty = false;
    }

    public ObservableCollection<PlayTimeRowViewModel> Rows { get; } = [];

    /// <summary>The list as saved. Setting it replaces the rows (undo uses this).</summary>
    public string Value
    {
        get => PlayTimeChoices.JoinEntries(Rows.Select(row => row.Text));
        set
        {
            if (string.Equals(value, Value, StringComparison.Ordinal))
                return;
            SetRows(value);
        }
    }

    /// <summary>
    /// Every row as it stands, including one whose amount is being typed, such as "15 minutes;|minutes;0 no limit".
    /// Undo uses this, so it puts back exactly the rows there were.
    /// </summary>
    public string RowsState
    {
        get => string.Join(";", Rows.Select(row =>
            (row.Amount?.ToString(CultureInfo.InvariantCulture) ?? "") + "|" + row.Unit));
        set
        {
            if (string.Equals(value, RowsState, StringComparison.Ordinal))
                return;

            _rebuilding = true;
            try
            {
                Rows.Clear();
                foreach (string state in value.Split(';', StringSplitOptions.RemoveEmptyEntries))
                {
                    string[] parts = state.Split('|');
                    if (parts.Length != 2 || !PlayTimeRowViewModel.Units.Contains(parts[1]))
                        continue;
                    decimal? amount = decimal.TryParse(parts[0], NumberStyles.Number, CultureInfo.InvariantCulture,
                        out decimal parsed) ? parsed : null;
                    Rows.Add(new PlayTimeRowViewModel(this, amount, parts[1]));
                }
            }
            finally
            {
                _rebuilding = false;
            }
            OnRowsChanged();
        }
    }

    public bool CanAdd => Rows.Count < PlayTimeChoices.MaxChoices;

    /// <summary>The choices as the slider will show them, shortest first.</summary>
    public string Summary
    {
        get
        {
            IReadOnlyList<PlayTimeChoice> choices = PlayTimeChoices.Parse(Value);
            return choices.Count == 0
                ? "No times: the game keeps its own 5 to 90 minutes."
                : "In game: " + string.Join(", ", choices.Select(choice => choice.Label));
        }
    }

    /// <summary>What the game will do differently from the rows as written, or empty.</summary>
    public string Note
    {
        get
        {
            List<PlayTimeChoice> written = Rows.Select(row => row.Choice).OfType<PlayTimeChoice>().ToList();
            if (written.Count < Rows.Count)
                return "Rows without a time are skipped.";
            if (written.Count > written.Distinct().Count())
                return "Repeated times are shown once.";
            return "";
        }
    }

    public bool HasNote => Note.Length > 0;

    public bool IsGameDefault => string.Equals(Value, PlayTimeChoices.GameDefault, StringComparison.Ordinal);

    [RelayCommand(CanExecute = nameof(CanAdd))]
    private void Add()
    {
        // A new row starts one step past the longest time, so it doesn't repeat one.
        int longest = Rows.Select(row => row.Choice).OfType<PlayTimeChoice>()
            .Where(choice => !choice.IsNoLimit).Select(choice => choice.Minutes).DefaultIfEmpty(0).Max();
        PlayTimeChoice next = longest < 60
            ? new PlayTimeChoice(Math.Max(5, longest + 5), false)
            : new PlayTimeChoice(Math.Min(PlayTimeChoices.MaxMinutes, (longest / 60 + 1) * 60), false);
        Rows.Add(CreateRow(next));
    }

    [RelayCommand]
    private void ResetToGame() => SetRows(PlayTimeChoices.GameDefault);

    /// <summary>Puts the rows in slider order and drops repeats.</summary>
    [RelayCommand]
    private void Sort() => SetRows(PlayTimeChoices.JoinEntries(PlayTimeChoices.Parse(Value).Select(choice => choice.Text)));

    public override void Load(IniManager ini)
    {
        string stored = TryReadMigrationFallback(ini, out string fallback)
            ? fallback
            : ini.GetString(IniSection, IniKey, Descriptor.Default);
        SetRows(string.IsNullOrWhiteSpace(stored) ? PlayTimeChoices.GameDefault : stored);
        _initialValue = Value;
        IsDirty = false;
    }

    public override void Save(IniManager ini)
    {
        ini.SetString(IniSection, IniKey, Value);
        _initialValue = Value;
        IsDirty = false;
    }

    public override string GetCurrentStringValue() => Value;

    internal void Remove(PlayTimeRowViewModel row) => Rows.Remove(row);

    internal void OnRowChanged()
    {
        if (!_rebuilding)
            OnRowsChanged();
    }

    // Rows keep the order they were written in, so a time doesn't jump while it is being typed. Entries the game
    // can't read and repeats are dropped. A list longer than the slider is cut the way the DLL cuts it: the shortest
    // choices are kept, in slider order.
    private void SetRows(string text)
    {
        List<PlayTimeChoice> choices = [];
        foreach (string entry in PlayTimeChoices.SplitEntries(text))
        {
            if (PlayTimeChoices.TryParseEntry(entry, out PlayTimeChoice choice) && !choices.Contains(choice))
                choices.Add(choice);
        }
        if (choices.Count > PlayTimeChoices.MaxChoices)
            choices = [.. PlayTimeChoices.Parse(text)];

        _rebuilding = true;
        try
        {
            Rows.Clear();
            foreach (PlayTimeChoice choice in choices)
                Rows.Add(CreateRow(choice));
        }
        finally
        {
            _rebuilding = false;
        }
        OnRowsChanged();
    }

    private PlayTimeRowViewModel CreateRow(PlayTimeChoice choice) => new(this, choice);

    private void OnRowsChanged()
    {
        if (_rebuilding)
            return;

        IsDirty = !string.Equals(Value, _initialValue, StringComparison.Ordinal);
        OnPropertyChanged(nameof(Value));
        OnPropertyChanged(nameof(RowsState));
        OnPropertyChanged(nameof(Summary));
        OnPropertyChanged(nameof(Note));
        OnPropertyChanged(nameof(HasNote));
        OnPropertyChanged(nameof(IsGameDefault));
        OnPropertyChanged(nameof(CanAdd));
        AddCommand.NotifyCanExecuteChanged();
        NotifyValueChanged();
    }

}

/// <summary>One row of the Nonstop Play time list: an amount and its unit, or no limit.</summary>
public sealed partial class PlayTimeRowViewModel : ObservableObject
{
    public const string MinutesUnit = "minutes";
    public const string HoursUnit = "hours";
    public const string NoLimitUnit = "no limit";

    private readonly PlayTimeListFieldViewModel _owner;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(Choice), nameof(Text), nameof(Label))]
    private decimal? _amount;

    [ObservableProperty]
    [NotifyPropertyChangedFor(nameof(Choice), nameof(Text), nameof(Label), nameof(HasAmount), nameof(Maximum))]
    private string _unit;

    internal PlayTimeRowViewModel(PlayTimeListFieldViewModel owner, decimal? amount, string unit)
    {
        _owner = owner;
        _unit = unit;
        // A no-limit row keeps the amount it had, hidden, for when its unit is switched back.
        _amount = amount;
    }

    internal PlayTimeRowViewModel(PlayTimeListFieldViewModel owner, PlayTimeChoice choice)
    {
        _owner = owner;
        if (choice.IsNoLimit)
        {
            _unit = NoLimitUnit;
            _amount = null;
        }
        else if (choice.Minutes >= 120 && choice.Minutes % 60 == 0)
        {
            _unit = HoursUnit;
            _amount = choice.Minutes / 60;
        }
        else
        {
            _unit = MinutesUnit;
            _amount = choice.Minutes;
        }
    }

    public static IReadOnlyList<string> Units { get; } = [MinutesUnit, HoursUnit, NoLimitUnit];

    public bool HasAmount => Unit != NoLimitUnit;

    public decimal Maximum => Unit == HoursUnit ? PlayTimeChoices.MaxMinutes / 60 : PlayTimeChoices.MaxMinutes;

    /// <summary>The play time this row stands for, or null while its amount is empty or out of range.</summary>
    public PlayTimeChoice? Choice =>
        PlayTimeChoices.TryParseEntry(Text, out PlayTimeChoice choice) ? choice : null;

    /// <summary>The row as saved: minutes, "0" for no limit; empty while it has no amount.</summary>
    public string Text
    {
        get
        {
            if (Unit == NoLimitUnit)
                return "0";
            if (Amount is not { } amount || amount != decimal.Truncate(amount) || amount < 1)
                return "";
            long minutes = Unit == HoursUnit ? (long)amount * 60 : (long)amount;
            return minutes.ToString(CultureInfo.InvariantCulture);
        }
    }

    /// <summary>How the slider shows this row.</summary>
    public string Label => Choice?.Label ?? "Not a play time";

    [RelayCommand]
    private void Remove() => _owner.Remove(this);

    partial void OnAmountChanged(decimal? value) => _owner.OnRowChanged();

    partial void OnUnitChanged(string value)
    {
        // Switching to no limit and back keeps a sensible amount.
        if (value != NoLimitUnit && Amount is null)
            Amount = value == HoursUnit ? 2 : 30;
        else if (Amount is { } amount && amount > Maximum)
            Amount = Maximum;
        _owner.OnRowChanged();
    }
}
