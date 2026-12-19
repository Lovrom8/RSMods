#nullable enable
using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Linq;
using RSMods.Core.Settings;
using RSMods.ViewModels;

namespace RSMods.Services;

/// <summary>
/// The v2 mod cards, built once from the manifest and shared by every v2 page, so a switch flipped on one page
/// shows on the other and a group remembers its parts across pages. Each entry follows the key bind rows of
/// Mod Settings, which own the keys and save them.
/// </summary>
internal sealed class ModCardSource(IManifestService manifest, SettingsCoordinator coordinator,
    ModSettingsViewModel modSettings, RocksmithSettingsService rocksmithSettings)
{
    private IReadOnlyList<ModCard>? _cards;
    private bool _isExclusiveFullscreen;

    public event EventHandler? FullscreenChanged;

    public bool IsExclusiveFullscreen => _isExclusiveFullscreen;

    /// <summary>Call once settings are loaded: the key rows only hold their values from then on.</summary>
    public IReadOnlyList<ModCard> Cards => _cards ??= Build();

    public ModSettingsViewModel ModSettings => modSettings;

    public void RefreshFullscreen() =>
        SetExclusiveFullscreen(rocksmithSettings.IsExclusiveFullscreenConfigured());

    public void SetExclusiveFullscreen(bool value)
    {
        if (_isExclusiveFullscreen == value)
            return;

        _isExclusiveFullscreen = value;
        FullscreenChanged?.Invoke(this, EventArgs.Empty);
    }

    private IReadOnlyList<ModCard> Build()
    {
        IReadOnlyList<ModCard> cards = ModCardCatalog.Build(manifest.AllSettings, coordinator.Mods);
        foreach (ModCardEntry entry in cards.SelectMany(c => c.Entries))
        {
            if (entry.HasKeybinds)
                Follow(entry, modSettings.KeybindsFor(entry.Key));
        }
        return cards;
    }

    private static void Follow(ModCardEntry entry, ObservableCollection<KeybindRowViewModel> rows)
    {
        void Update() => entry.SetKeyValues(rows.Select(r => r.Vkey).ToList());

        void OnRowChanged(object? sender, PropertyChangedEventArgs e)
        {
            if (e.PropertyName == nameof(KeybindRowViewModel.Vkey))
                Update();
        }

        void Subscribe()
        {
            foreach (KeybindRowViewModel row in rows)
            {
                row.PropertyChanged -= OnRowChanged;
                row.PropertyChanged += OnRowChanged;
            }
        }

        rows.CollectionChanged += (_, e) =>
        {
            if (e.OldItems is not null)
            {
                foreach (KeybindRowViewModel row in e.OldItems)
                    row.PropertyChanged -= OnRowChanged;
            }
            Subscribe();
            Update();
        };

        Subscribe();
        if (rows.Count > 0)
            Update();
    }
}
