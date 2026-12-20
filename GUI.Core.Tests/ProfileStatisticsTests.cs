namespace RSMods.Core.Tests;

public sealed class ProfileStatisticsTests
{
    // A small made-up profile: the counters the Home page reads, three score attack arrangements and two
    // Guitarcade games.
    private const string Profile = """
        {
          "Stats": {
            "TimePlayed": 7200.0,
            "TimePlayedAndLesson": 12600.5,
            "NumSongsMastered": 14,
            "LessonsCompletedCnt": 4,
            "ConsecutiveDays": 2.0,
            "MaxConsecutiveDays": 13.0,
            "ConsecutiveWeeks": 39.0,
            "MaxConsecutiveWeeks": 39.0,
            "UniqueChordsPlayed": 71.0,
            "GuitarcadePlayedTotal": 9.0,
            "SANumSongsClearedHard": 10.0,
            "SASongsPlayedEasyAndMore": 9.0,
            "SongsLeadPlayedCount": 1161,
            "SongsRhythmPlayedCount": 70,
            "SongsBassPlayedCount": 560
          },
          "Songs": { "AAAA": {}, "BBBB": {}, "CCCC": {} },
          "FavoritesListRoot": { "FavoritesList": ["SongA", "SongB"] },
          "SongListsRoot": { "SongLists": [[], [], []] },
          "Guitarcade": {
            "GuitarcadeGames": {
              "GC_DucksPlus": { "Guitar": { "HighScore": 2438500 }, "Bass": { "HighScore": 0 } },
              "GC_StringSkipSaloon": { "Guitar": { "HighScore": 14 }, "Bass": { "HighScore": 900 } },
              "GC_Broken": "not an object"
            }
          },
          "SongsSA": {
            "11111111-1111-1111-1111-111111111111": { "HighScores": { "Easy": 0, "Hard": 801796, "Master": 5 } },
            "22222222222222222222222222222222": { "HighScores": { "Hard": 1000 } },
            "33333333-3333-3333-3333-333333333333": { "HighScores": { "Hard": 70, "Medium": 40 } },
            "44444444-4444-4444-4444-444444444444": { "HighScores": { "Hard": 999999 } }
          }
        }
        """;

    private static readonly Dictionary<string, string> Paths = new()
    {
        ["11111111111111111111111111111111"] = "Lead",
        ["22222222222222222222222222222222"] = "Lead",
        ["33333333333333333333333333333333"] = "Bass",
    };

    [Fact]
    public void ReadsTheCountersTheHomePageShows()
    {
        ProfileStatistics stats = ProfileStatisticsReader.Read(Profile, Paths);

        Assert.Equal(12600.5, stats.TotalPlayingSeconds);
        Assert.Equal(7200.0, stats.TimePlayedSeconds);
        Assert.Equal(14, stats.MasteredSongs);
        Assert.Equal(4, stats.LessonsCompleted);
        Assert.Equal(2, stats.ConsecutiveDays);
        Assert.Equal(13, stats.MaxConsecutiveDays);
        Assert.Equal(39, stats.ConsecutiveWeeks);
        Assert.Equal(39, stats.MaxConsecutiveWeeks);
        Assert.Equal(71, stats.UniqueChordsPlayed);
        Assert.Equal(9, stats.GuitarcadePlayedTotal);
        Assert.Equal(10, stats.ScoreAttackHardClears);
        Assert.Equal(9, stats.ScoreAttackPlaysEasyAndMore);
        Assert.Equal(3, stats.ArrangementRecords);
        Assert.Equal(2, stats.FavouriteSongs);
        Assert.Equal(3, stats.SongLists);
    }

    [Fact]
    public void CountsPlaysPerPath()
    {
        ProfileStatistics stats = ProfileStatisticsReader.Read(Profile, Paths);

        Assert.Equal(1161, stats.PlaysFor("Lead"));
        Assert.Equal(70, stats.PlaysFor("Rhythm"));
        Assert.Equal(560, stats.PlaysFor("Bass"));
        Assert.Equal(0, stats.PlaysFor("Vocals"));
        Assert.Equal(1791, stats.TotalPlays);
    }

    [Fact]
    public void PlayTimeFallsBackToTimePlayedWhenTheTotalIsMissing()
    {
        Assert.Equal(7200.0, ProfileStatisticsReader.Read("""{ "Stats": { "TimePlayed": 7200.0 } }""", null).TotalPlayingSeconds);
        Assert.Equal(900.0, ProfileStatisticsReader.Read("""{ "Stats": { "TimePlayed": 7200.0, "TimePlayedAndLesson": 900 } }""", null).TotalPlayingSeconds);
        Assert.Null(ProfileStatisticsReader.Read("""{ "Stats": { "TimePlayedAndLesson": "x" } }""", null).TotalPlayingSeconds);
    }

    [Fact]
    public void AMissingCounterIsNullNotZero()
    {
        ProfileStatistics stats = ProfileStatisticsReader.Read("""{ "Stats": { "NumSongsMastered": "many", "TimePlayed": null } }""", null);

        Assert.Null(stats.TimePlayedSeconds);
        Assert.Null(stats.TotalPlayingSeconds);
        Assert.Null(stats.MasteredSongs);
        Assert.Null(stats.ConsecutiveWeeks);
        Assert.Null(stats.LeadPlays);
        Assert.Equal(0, stats.TotalPlays);
    }

    [Fact]
    public void AProfileWithoutStatsOrCollectionsStillReads()
    {
        ProfileStatistics stats = ProfileStatisticsReader.Read("{}", Paths);

        Assert.Null(stats.MasteredSongs);
        Assert.Equal(0, stats.ArrangementRecords);
        Assert.Equal(0, stats.FavouriteSongs);
        Assert.Equal(0, stats.SongLists);
        Assert.Empty(stats.Guitarcade);
        Assert.All(ProfileStatisticsReader.Paths, p => Assert.All(stats.ScoreAttackByPath![p], r => Assert.Null(r.Score)));
    }

    [Fact]
    public void GuitarcadeListsPlayedGamesBestFirst()
    {
        ProfileStatistics stats = ProfileStatisticsReader.Read(Profile, Paths);

        Assert.Equal(
            [("Ducks ReDux", "Guitar", 2438500L), ("String Skip Saloon", "Bass", 900L), ("String Skip Saloon", "Guitar", 14L)],
            stats.Guitarcade.Select(r => (r.Game, r.Instrument, r.Score)));
    }

    [Theory]
    [InlineData("GC_DucksPlus", "Ducks ReDux")]
    [InlineData("GC_ScaleRacer", "Scale Racer")]
    [InlineData("GC_WhaleRider", "Gone Wailin")]
    [InlineData("GC_StringSkipSaloon", "String Skip Saloon")]
    [InlineData("Something", "Something")]
    public void GuitarcadeGamesGetReadableNames(string key, string name) =>
        Assert.Equal(name, ProfileStatisticsReader.GameName(key));

    [Fact]
    public void ScoreAttackKeepsTheBestScorePerPathAndDifficulty()
    {
        ProfileStatistics stats = ProfileStatisticsReader.Read(Profile, Paths);
        IReadOnlyDictionary<string, IReadOnlyList<ScoreAttackRecord>> byPath = stats.ScoreAttackByPath!;

        Assert.Equal(
            [new ScoreAttackRecord("Easy", null, 0), new ScoreAttackRecord("Medium", null, 0),
             new ScoreAttackRecord("Hard", 801796, 2), new ScoreAttackRecord("Master", 5, 1)],
            byPath["Lead"]);
        Assert.Equal(
            [new ScoreAttackRecord("Easy", null, 0), new ScoreAttackRecord("Medium", 40, 1),
             new ScoreAttackRecord("Hard", 70, 1), new ScoreAttackRecord("Master", null, 0)],
            byPath["Bass"]);
        Assert.All(byPath["Rhythm"], r => Assert.Null(r.Score));
    }

    [Fact]
    public void ScoreAttackNeedsTheArrangementPaths()
    {
        Assert.Null(ProfileStatisticsReader.Read(Profile, null).ScoreAttackByPath);
    }

    [Fact]
    public void ReadingAProfileFileLeavesTheFileAndTheActiveProfileAlone()
    {
        using var temporary = new TemporaryDirectory();
        const ulong profileId = 0x0110000078563412;
        ProfileCodec.Encode("""{"Profiles":[{"PlayerName":"Player","UniqueID":"profile-id"}]}""", temporary.File("LocalProfiles.json"), profileId);
        string profilePath = temporary.File("profile-id_PRFLDB");
        ProfileCodec.Encode(Profile, profilePath, profileId);
        byte[] before = File.ReadAllBytes(profilePath);
        var service = new ProfileService(() => temporary.Path);

        ProfileStatistics stats = service.ReadStatistics("Player", Paths);

        Assert.Equal(14, stats.MasteredSongs);
        Assert.Null(service.ActiveProfile);
        Assert.Equal(before, File.ReadAllBytes(profilePath));
    }

    [Fact]
    public void ReadingAProfileThatIsNotThereThrows()
    {
        using var temporary = new TemporaryDirectory();
        var service = new ProfileService(() => temporary.Path);

        Assert.ThrowsAny<Exception>(() => service.ReadStatistics("Nobody", Paths));
    }
}

public sealed class ArrangementPathsTests
{
    private static SongData Song(params (string Name, string? Id)[] arrangements) => new()
    {
        Arrangements = arrangements.Select(a => new SongArrangement { Name = a.Name, PersistentId = a.Id }).ToList(),
    };

    [Fact]
    public void MapsLeadRhythmAndBassByNormalizedId()
    {
        IReadOnlyDictionary<string, string> paths = ArrangementPaths.Build(
        [
            Song(("Lead", "aaaaaaaa-0000-0000-0000-000000000001"), ("Rhythm", "AAAAAAAA000000000000000000000002"), ("Bass", "AAAAAAAA-0000-0000-0000-000000000003")),
        ]);

        Assert.Equal("Lead", paths["AAAAAAAA000000000000000000000001"]);
        Assert.Equal("Rhythm", paths["AAAAAAAA000000000000000000000002"]);
        Assert.Equal("Bass", paths["AAAAAAAA000000000000000000000003"]);
    }

    [Fact]
    public void SkipsArrangementsWithoutAPathOrAnId()
    {
        IReadOnlyDictionary<string, string> paths = ArrangementPaths.Build(
        [
            Song(("Vocals", "AAAAAAAA-0000-0000-0000-000000000001"), ("Lead", null), ("Combo", "AAAAAAAA-0000-0000-0000-000000000002")),
        ]);

        Assert.Empty(paths);
    }

    [Fact]
    public void LeavesOutAnIdTwoPathsClaim()
    {
        IReadOnlyDictionary<string, string> paths = ArrangementPaths.Build(
        [
            Song(("Lead", "AAAAAAAA-0000-0000-0000-000000000001"), ("Bass", "AAAAAAAA-0000-0000-0000-000000000002")),
            Song(("Rhythm", "AAAAAAAA-0000-0000-0000-000000000001")),
        ]);

        Assert.Equal(["AAAAAAAA000000000000000000000002"], paths.Keys);
    }

    [Fact]
    public void ManifestsCarryTheirPersistentId()
    {
        ArrangementManifest? manifest = ArrangementManifest.Parse(
            """{"Entries":{"X":{"Attributes":{"SongKey":"Key","ArtistName":"A","SongName":"T","ArrangementName":"Lead","PersistentID":"ABCDEF01-0000-0000-0000-000000000000"}}}}""");

        Assert.Equal("ABCDEF01-0000-0000-0000-000000000000", manifest!.Arrangement.PersistentId);
    }
}

public sealed class SteamPlaytimeTests
{
    private const string Vdf = """
        "UserLocalConfigStore"
        {
            "Software"
            {
                "Valve"
                {
                    "Steam"
                    {
                        "apps"
                        {
                            "400" { "playtime" "12" }
                            "221680"
                            {
                                "LastPlayed" "1700000000"
                                "Playtime" "27618"
                            }
                        }
                    }
                }
            }
        }
        """;

    [Fact]
    public void ReadsRocksmithMinutesAsHours() => Assert.Equal(460.3, SteamPlaytime.HoursFrom(Vdf));

    [Theory]
    [InlineData("")]
    [InlineData("not vdf at all")]
    [InlineData("\"UserLocalConfigStore\" { \"Software\" { \"Valve\" { \"Steam\" { \"apps\" { \"400\" { \"playtime\" \"5\" } } } } } }")]
    [InlineData("\"UserLocalConfigStore\" { \"Software\" { \"Valve\" { \"Steam\" { \"apps\" { \"221680\" { \"playtime\" \"-3\" } } } } } }")]
    [InlineData("\"UserLocalConfigStore\" { \"Software\" { \"Valve\" { \"Steam\" { \"apps\" { \"221680\" { \"playtime\" \"lots\" } } } } } }")]
    public void ReturnsNullWithoutUsablePlaytime(string vdf) => Assert.Null(SteamPlaytime.HoursFrom(vdf));

    [Fact]
    public void FindsTheConfigNextToTheSaveFolderAccount()
    {
        using var temporary = new TemporaryDirectory();
        string remote = Path.Combine(temporary.Path, "userdata", "123", "221680", "remote");
        Directory.CreateDirectory(remote);
        Directory.CreateDirectory(Path.Combine(temporary.Path, "userdata", "123", "config"));
        File.WriteAllText(Path.Combine(temporary.Path, "userdata", "123", "config", "localconfig.vdf"), Vdf);

        Assert.Equal(460.3, SteamPlaytime.ReadHours(remote));
        Assert.Null(SteamPlaytime.ReadHours(Path.Combine(temporary.Path, "elsewhere", "remote")));
        Assert.Null(SteamPlaytime.ReadHours(null));
    }
}
