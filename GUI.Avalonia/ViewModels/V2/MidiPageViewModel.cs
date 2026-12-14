#nullable enable
using System.Collections.Generic;
using System.ComponentModel;
using System.Linq;
using CommunityToolkit.Mvvm.ComponentModel;
using RSMods.Core.Settings;
using RSMods.Services;

namespace RSMods.ViewModels;

internal sealed class MidiPageViewModel : ObservableObject
{
    private readonly ModSettingsViewModel _modSettings;

    public IReadOnlyList<ModCardViewModel> Cards { get; }

    public SoftwarePedalViewModel SoftwarePedal => _modSettings.SoftwarePedal;

    public bool ShowSoftwarePedal => _modSettings.ShowSoftwarePedal;

    public bool HasCards => Cards.Count > 0;

    public MidiPageViewModel(ModCardSource source, INavigationService navigation, ModSettingsViewModel modSettings,
        ChangeSessionViewModel changeSession)
    {
        _modSettings = modSettings;
        Cards = source.Cards
            .Where(card => card.Placement.Page == ModPage.Midi)
            .Select(card => new ModCardViewModel(card, isFull: true, source, navigation, changeSession.Tracker))
            .ToList();

        _modSettings.PropertyChanged += OnModSettingsPropertyChanged;
    }

    private void OnModSettingsPropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(ModSettingsViewModel.ShowSoftwarePedal))
            OnPropertyChanged(nameof(ShowSoftwarePedal));
    }
}
