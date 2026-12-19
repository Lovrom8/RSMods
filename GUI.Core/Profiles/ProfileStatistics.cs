#nullable enable
using Newtonsoft.Json.Linq;
using System;
using System.Collections.Generic;
using System.Linq;
using System.Text.RegularExpressions;

namespace RSMods
{
    /// <summary>One Guitarcade game's high score on one instrument.</summary>
    public sealed record GuitarcadeRecord(string Game, string Instrument, long Score);

    /// <summary>The best Score Attack score at one difficulty, and how many arrangements have one.</summary>
    public sealed record ScoreAttackRecord(string Difficulty, long? Score, int Records);

    /// <summary>
    /// What the Home page shows from a profile's counters. A value the profile doesn't hold is null, so the page can
    /// show "-" instead of a made-up zero.
    /// </summary>
    public sealed record ProfileStatistics(
        double? TotalPlayingSeconds,
        double? TimePlayedSeconds,
        long? MasteredSongs,
        long? LessonsCompleted,
        long? ConsecutiveDays,
        long? MaxConsecutiveDays,
        long? ConsecutiveWeeks,
        long? MaxConsecutiveWeeks,
        long? UniqueChordsPlayed,
        long? GuitarcadePlayedTotal,
        long? ScoreAttackHardClears,
        long? ScoreAttackPlaysEasyAndMore,
        long? LeadPlays,
        long? RhythmPlays,
        long? BassPlays,
        int ArrangementRecords,
        int FavouriteSongs,
        int SongLists,
        IReadOnlyList<GuitarcadeRecord> Guitarcade,
        IReadOnlyDictionary<string, IReadOnlyList<ScoreAttackRecord>>? ScoreAttackByPath)
    {
        public long TotalPlays => (LeadPlays ?? 0) + (RhythmPlays ?? 0) + (BassPlays ?? 0);

        public long PlaysFor(string path) => path switch
        {
            ProfileStatisticsReader.Lead => LeadPlays ?? 0,
            ProfileStatisticsReader.Rhythm => RhythmPlays ?? 0,
            ProfileStatisticsReader.Bass => BassPlays ?? 0,
            _ => 0,
        };
    }

    /// <summary>Reads <see cref="ProfileStatistics"/> from decoded profile JSON. Never changes the profile.</summary>
    public static class ProfileStatisticsReader
    {
        public const string Lead = "Lead";
        public const string Rhythm = "Rhythm";
        public const string Bass = "Bass";

        public static readonly IReadOnlyList<string> Paths = [Lead, Rhythm, Bass];
        public static readonly IReadOnlyList<string> Difficulties = ["Easy", "Medium", "Hard", "Master"];

        private static readonly Dictionary<string, string> GameNames = new()
        {
            ["GC_DucksPlus"] = "Ducks ReDux",
            ["GC_ScaleRacer"] = "Scale Racer",
            ["GC_WhaleRider"] = "Gone Wailin",
        };

        /// <summary>
        /// <paramref name="arrangementPaths"/> maps an arrangement id (see <see cref="ArrangementPaths"/>) to its path;
        /// without it Score Attack can't be split by path and <see cref="ProfileStatistics.ScoreAttackByPath"/> is null.
        /// </summary>
        public static ProfileStatistics Read(string profileJson, IReadOnlyDictionary<string, string>? arrangementPaths)
        {
            var profile = JObject.Parse(profileJson);
            JObject? stats = profile["Stats"] as JObject;

            return new ProfileStatistics(
                // The game's "Total Playing Time" is TimePlayedAndLesson; its "Time in Learn a Song" is TimePlayed.
                Number(stats, "TimePlayedAndLesson") ?? Number(stats, "TimePlayed"),
                Number(stats, "TimePlayed"),
                Count(stats, "NumSongsMastered"),
                Count(stats, "LessonsCompletedCnt"),
                Count(stats, "ConsecutiveDays"),
                Count(stats, "MaxConsecutiveDays"),
                Count(stats, "ConsecutiveWeeks"),
                Count(stats, "MaxConsecutiveWeeks"),
                Count(stats, "UniqueChordsPlayed"),
                Count(stats, "GuitarcadePlayedTotal"),
                Count(stats, "SANumSongsClearedHard"),
                Count(stats, "SASongsPlayedEasyAndMore"),
                Count(stats, "SongsLeadPlayedCount"),
                Count(stats, "SongsRhythmPlayedCount"),
                Count(stats, "SongsBassPlayedCount"),
                (profile["Songs"] as JObject)?.Count ?? 0,
                (profile["FavoritesListRoot"]?["FavoritesList"] as JArray)?.Count ?? 0,
                (profile["SongListsRoot"]?["SongLists"] as JArray)?.Count ?? 0,
                ReadGuitarcade(profile),
                arrangementPaths is null ? null : ReadScoreAttack(profile, arrangementPaths));
        }

        private static IReadOnlyList<GuitarcadeRecord> ReadGuitarcade(JObject profile)
        {
            var records = new List<GuitarcadeRecord>();
            if (profile["Guitarcade"]?["GuitarcadeGames"] is not JObject games)
                return records;

            foreach (JProperty game in games.Properties())
            {
                if (game.Value is not JObject instruments)
                    continue;
                foreach (JProperty instrument in instruments.Properties())
                {
                    if (Number(instrument.Value as JObject, "HighScore") is double score && score > 0)
                        records.Add(new GuitarcadeRecord(GameName(game.Name), instrument.Name, (long)score));
                }
            }

            return records.OrderByDescending(r => r.Score).ToList();
        }

        /// <summary>"GC_DucksPlus" is Ducks ReDux; other games lose the prefix and split at each capital.</summary>
        public static string GameName(string key) =>
            GameNames.TryGetValue(key, out string? name)
                ? name
                : Regex.Replace(key.StartsWith("GC_", StringComparison.Ordinal) ? key[3..] : key, "([a-z])([A-Z])", "$1 $2");

        private static IReadOnlyDictionary<string, IReadOnlyList<ScoreAttackRecord>> ReadScoreAttack(
            JObject profile, IReadOnlyDictionary<string, string> arrangementPaths)
        {
            var scores = new List<(string Path, JObject Scores)>();
            if (profile["SongsSA"] is JObject songs)
            {
                foreach (JProperty song in songs.Properties())
                {
                    if (arrangementPaths.TryGetValue(ArrangementPaths.NormalizeId(song.Name), out string? path) &&
                        (song.Value as JObject)?["HighScores"] is JObject highScores)
                    {
                        scores.Add((path, highScores));
                    }
                }
            }

            var byPath = new Dictionary<string, IReadOnlyList<ScoreAttackRecord>>();
            foreach (string path in Paths)
            {
                var records = new List<ScoreAttackRecord>();
                foreach (string difficulty in Difficulties)
                {
                    List<double> valid = scores
                        .Where(s => s.Path == path)
                        .Select(s => Number(s.Scores, difficulty))
                        .OfType<double>()
                        .Where(v => v > 0)
                        .ToList();
                    records.Add(new ScoreAttackRecord(difficulty, valid.Count > 0 ? (long)valid.Max() : null, valid.Count));
                }
                byPath[path] = records;
            }

            return byPath;
        }

        private static long? Count(JObject? parent, string name) => Number(parent, name) is double value ? (long)value : null;

        // Only real numbers count: a string or null in a counter is treated as missing.
        private static double? Number(JObject? parent, string name) =>
            parent?[name] is { Type: JTokenType.Integer or JTokenType.Float } token ? (double)token : null;
    }
}
