#nullable enable
using System;
using System.Collections.Generic;
using System.Linq;

namespace RSMods
{
    /// <summary>Which path (Lead, Rhythm or Bass) each arrangement id of the song library belongs to.</summary>
    public static class ArrangementPaths
    {
        /// <summary>Profiles and manifests write the same id with and without dashes, in either case.</summary>
        public static string NormalizeId(string id) => id.Replace("-", string.Empty).ToUpperInvariant();

        /// <summary>
        /// Maps each lead, rhythm and bass arrangement by its normalized id. An id that two archives give different
        /// paths is left out rather than guessed.
        /// </summary>
        public static IReadOnlyDictionary<string, string> Build(IEnumerable<SongData> songs)
        {
            var paths = new Dictionary<string, string>();
            var ambiguous = new HashSet<string>();

            foreach (SongArrangement arrangement in songs.SelectMany(s => s.Arrangements ?? []))
            {
                string? path = PathOf(arrangement.Name);
                if (path is null || string.IsNullOrEmpty(arrangement.PersistentId))
                    continue;

                string id = NormalizeId(arrangement.PersistentId);
                if (paths.TryGetValue(id, out string? known) && known != path)
                    ambiguous.Add(id);
                paths[id] = path;
            }

            foreach (string id in ambiguous)
                paths.Remove(id);
            return paths;
        }

        private static string? PathOf(string? arrangementName) =>
            arrangementName?.Trim().ToLowerInvariant() switch
            {
                "lead" => ProfileStatisticsReader.Lead,
                "rhythm" => ProfileStatisticsReader.Rhythm,
                "bass" => ProfileStatisticsReader.Bass,
                _ => null,
            };
    }
}
