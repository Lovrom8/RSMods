namespace RSMods.ViewModels;

public sealed record PlaybackDeviceChoice(string Label, string Value)
{
    public override string ToString() => Label;
}
