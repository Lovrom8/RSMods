#nullable enable
using System.Collections.Generic;
using System.Linq;
using CommunityToolkit.Mvvm.ComponentModel;
using RSMods.Core.Settings;
using RSMods.Services;

namespace RSMods.ViewModels;

internal sealed class AudioPageViewModel : ObservableObject
{
    public IReadOnlyList<ModCardViewModel> Cards { get; }

    public bool HasCards => Cards.Count > 0;

    public AudioPageViewModel(ModCardSource source, INavigationService navigation, ChangeSessionViewModel changeSession)
    {
        Cards = source.Cards
            .Where(card => card.Placement.Page == ModPage.Audio)
            .OrderBy(card => card.Placement.PageOrder)
            .Select(card => new ModCardViewModel(card, isFull: true, source, navigation, changeSession.Tracker))
            .ToList();
    }
}
