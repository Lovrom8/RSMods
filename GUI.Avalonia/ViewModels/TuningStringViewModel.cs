using CommunityToolkit.Mvvm.ComponentModel;

namespace RSMods.ViewModels;

/// <summary>One editable string offset and its live note/color presentation.</summary>
internal sealed partial class TuningStringViewModel : ObservableObject
{
    public int Index { get; }
    public string Label { get; }
    public int BaseMidiNote { get; }

    [ObservableProperty]
    private decimal _offset;

    [ObservableProperty]
    private string _noteName = string.Empty;

    [ObservableProperty]
    private string _colorHex = string.Empty;

    public TuningStringViewModel(int index, string label, int baseMidiNote)
    {
        Index = index;
        Label = label;
        BaseMidiNote = baseMidiNote;
        // Only the note name: the page is built with the window, before RSMods.ini has been loaded on a first run.
        RefreshNoteName();
    }

    partial void OnOffsetChanged(decimal value) => RefreshPresentation();

    /// <summary>Refreshes the note name and the settings-backed color. Call it once RSMods.ini has been loaded.</summary>
    public void RefreshPresentation()
    {
        RefreshNoteName();

        int offset = (int)Offset;
        // Rocksmith draws extended-range tunings with the colorblind colors, so the swatch shows those.
        bool extendedRange = RsModsSettings.Toggles.ExtendedRange && RsModsSettings.ModSettings.ExtendedRangeModeAt >= offset;
        ColorHex = RsModsSettings.StringColors.GetStringColor(Index, normal: !extendedRange);
    }

    private void RefreshNoteName()
    {
        string noteName = GuitarSpeak.GuitarSpeakNoteOctaveMath((BaseMidiNote + (int)Offset).ToString());
        NoteName = Index == 5 ? noteName.ToLowerInvariant() : noteName;
    }
}
