#nullable enable
using RSMods.Core.Settings;

namespace RSMods.Core.Tests;

public sealed class PlayTimeListTests
{
    private const string Manifest = """
        [
          { "key": "NonStopPlayLengthEnabled", "ini": { "section": "Toggle Switches", "name": "NonStopPlayLengthEnabled" },
            "type": "Bool", "default": "off", "label": "Custom Nonstop Play Times", "category": "Practice" },
          { "key": "NonStopPlayLengthOptions", "ini": { "section": "Mod Settings", "name": "NonStopPlayLengthOptions" },
            "type": "String", "default": "5, 10, 15, 20, 25, 30, 35, 40, 45, 50, 55, 60, 65, 70, 75, 80, 85, 90",
            "label": "Play time choices", "category": "Practice", "editor": "PlayTimeList",
            "visibleWhen": { "key": "NonStopPlayLengthEnabled", "equals": "on" } }
        ]
        """;

    private static (SettingsCoordinator Coordinator, PlayTimeListFieldViewModel Field) Create()
    {
        var coordinator = new SettingsCoordinator(new ManifestService(Manifest));
        var field = coordinator.Find<PlayTimeListFieldViewModel>("NonStopPlayLengthOptions");
        Assert.NotNull(field);
        return (coordinator, field);
    }

    private static IniManager Ini(TemporaryDirectory directory, string text)
    {
        string path = directory.File("RSMods.ini");
        File.WriteAllText(path, text);
        var ini = new IniManager(path);
        ini.Load();
        return ini;
    }

    private static string Stored(IniManager ini) => ini.GetString("[Mod Settings]", "NonStopPlayLengthOptions", "<missing>");

    // The same cases as the DLL's NonStopPlayLengthPolicyTests, so the GUI shows what the game will.
    [Fact]
    public void ParsesTheListLikeTheGame()
    {
        Assert.Equal(
            new PlayTimeChoice[] { new(15, false), new(90, false), new(120, false), new(150, false), PlayTimeChoice.NoLimit },
            PlayTimeChoices.Parse(" 0, 120 ,15, 150, 90"));
        Assert.Equal(new[] { new PlayTimeChoice(30, false), new PlayTimeChoice(45, false) },
            PlayTimeChoices.Parse("abc, -5, 30, 99999, 1441, 2h, 1 5, no limit, , 45, 30"));
        Assert.Equal(new[] { new PlayTimeChoice(1440, false) }, PlayTimeChoices.Parse("1440"));
        Assert.Equal(new[] { PlayTimeChoice.NoLimit }, PlayTimeChoices.Parse("0, 0"));
        Assert.Empty(PlayTimeChoices.Parse(""));
        Assert.Equal(18, PlayTimeChoices.Parse(PlayTimeChoices.GameDefault).Count);
        Assert.Equal(PlayTimeChoices.MaxChoices, PlayTimeChoices.Parse(string.Join(",", Enumerable.Range(1, 40))).Count);
    }

    [Fact]
    public void LabelsMatchTheSlider()
    {
        Assert.Equal("45 minutes", new PlayTimeChoice(45, false).Label);
        Assert.Equal("90 minutes", new PlayTimeChoice(90, false).Label);
        Assert.Equal("2 hours", new PlayTimeChoice(120, false).Label);
        Assert.Equal("150 minutes", new PlayTimeChoice(150, false).Label);
        Assert.Equal("No limit", PlayTimeChoice.NoLimit.Label);
    }

    [Fact]
    public void IsAnInPlaceListNotAnEditorButton()
    {
        var (_, field) = Create();

        Assert.IsType<PlayTimeListFieldViewModel>(field);
    }

    [Fact]
    public void StartsCleanBeforeLoading()
    {
        var (coordinator, field) = Create();

        Assert.False(field.IsDirty);
        Assert.False(coordinator.IsDirty);
    }

    [Fact]
    public void TheShippedManifestUsesTheInPlaceList()
    {
        var coordinator = new SettingsCoordinator(new ManifestService());

        Assert.IsType<PlayTimeListFieldViewModel>(coordinator.Find("NonStopPlayLengthOptions"));
    }

    [Fact]
    public void LoadsRowsAsMinutesHoursAndNoLimit()
    {
        using var directory = new TemporaryDirectory();
        IniManager ini = Ini(directory, "[Mod Settings]\nNonStopPlayLengthOptions = 15, 90, 180, bogus, 0\n");
        var (coordinator, field) = Create();

        coordinator.Load(ini);

        Assert.Equal(
            new[] { ("15", PlayTimeRowViewModel.MinutesUnit), ("90", PlayTimeRowViewModel.MinutesUnit), ("3", PlayTimeRowViewModel.HoursUnit), ("", PlayTimeRowViewModel.NoLimitUnit) },
            field.Rows.Select(row => (row.Amount?.ToString(System.Globalization.CultureInfo.InvariantCulture) ?? "", row.Unit)).ToArray());
        Assert.Equal("15, 90, 180, 0", field.Value);
        Assert.False(field.IsDirty);
    }

    [Fact]
    public void AMissingListShowsTheGamesTimes()
    {
        using var directory = new TemporaryDirectory();
        IniManager ini = Ini(directory, "[Mod Settings]\n");
        var (coordinator, field) = Create();

        coordinator.Load(ini);

        Assert.Equal(18, field.Rows.Count);
        Assert.True(field.IsGameDefault);
        Assert.False(field.IsDirty);
    }

    [Fact]
    public void EditingARowSavesTheList()
    {
        using var directory = new TemporaryDirectory();
        IniManager ini = Ini(directory, "[Mod Settings]\nNonStopPlayLengthOptions = 15, 30\n");
        var (coordinator, field) = Create();
        coordinator.Load(ini);

        field.Rows[1].Unit = PlayTimeRowViewModel.HoursUnit;
        field.Rows[1].Amount = 4;

        Assert.True(field.IsDirty);
        Assert.Equal("In game: 15 minutes, 4 hours", field.Summary);
        coordinator.Save(ini);
        Assert.Equal("15, 240", Stored(ini));
        Assert.False(field.IsDirty);
    }

    [Fact]
    public void SwitchingToHoursKeepsTheAmountInRange()
    {
        var (_, field) = Create();
        field.Value = "1000";

        field.Rows[0].Unit = PlayTimeRowViewModel.HoursUnit;

        Assert.Equal(24, field.Rows[0].Amount);
        Assert.Equal("1440", field.Value);
    }

    [Fact]
    public void NoLimitAndBackGivesTheRowAnAmount()
    {
        var (_, field) = Create();
        field.Value = "0";

        field.Rows[0].Unit = PlayTimeRowViewModel.HoursUnit;

        Assert.Equal("120", field.Value);
    }

    [Fact]
    public void AddRemoveSortAndReset()
    {
        var (_, field) = Create();
        field.Value = "30, 120";

        field.AddCommand.Execute(null);
        Assert.Equal("30, 120, 180", field.Value);

        field.Rows[0].RemoveCommand.Execute(null);
        Assert.Equal("120, 180", field.Value);

        field.Value = "180, 0, 15, 15";
        Assert.Equal("Repeated times are shown once.", field.Note);
        field.SortCommand.Execute(null);
        Assert.Equal("15, 180, 0", field.Value);
        Assert.False(field.HasNote);

        field.ResetToGameCommand.Execute(null);
        Assert.Equal(PlayTimeChoices.GameDefault, field.Value);
        Assert.True(field.IsGameDefault);
    }

    [Fact]
    public void AnEmptyAmountIsSkippedAndSaid()
    {
        var (_, field) = Create();
        field.Value = "15, 30";

        field.Rows[1].Amount = null;

        Assert.Equal("15", field.Value);
        Assert.Equal("Rows without a time are skipped.", field.Note);
    }

    [Fact]
    public void AddStopsAtTheSlidersLimit()
    {
        var (_, field) = Create();
        field.Value = string.Join(", ", Enumerable.Range(1, PlayTimeChoices.MaxChoices));

        Assert.False(field.CanAdd);
        Assert.False(field.AddCommand.CanExecute(null));
    }

    [Fact]
    public void RemovingEveryRowFallsBackToTheGamesTimesInGame()
    {
        var (_, field) = Create();
        field.Value = "15";

        field.Rows[0].RemoveCommand.Execute(null);

        Assert.Equal("", field.Value);
        Assert.Equal("No times: the game keeps its own 5 to 90 minutes.", field.Summary);
    }

    [Fact]
    public void GreysOutUntilTheModIsOn()
    {
        using var directory = new TemporaryDirectory();
        IniManager ini = Ini(directory, "[Toggle Switches]\nNonStopPlayLengthEnabled = off\n");
        var (coordinator, field) = Create();
        coordinator.Load(ini);

        Assert.False(field.IsEnabled);
        coordinator.Find<BoolSettingFieldViewModel>("NonStopPlayLengthEnabled")!.Value = true;
        Assert.True(field.IsEnabled);
    }
}
