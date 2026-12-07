using System;
using System.Globalization;

namespace RSMods
{
    /// <summary>
    /// The numbers behind the playing activity chart. Arcs use a logarithmic scale so a path with a few plays still
    /// shows next to one with a thousand; the labels always carry the real counts.
    /// </summary>
    public static class ActivityScale
    {
        /// <summary>The sweep of an empty ring's track, in degrees.</summary>
        public const double TrackSweep = 270;

        /// <summary>The arc for <paramref name="plays"/> when the busiest path has <paramref name="busiest"/>: the full track for the busiest, none for no plays.</summary>
        public static double Sweep(long plays, long busiest)
        {
            if (plays <= 0)
                return 0;
            return TrackSweep * Math.Log(1 + plays) / Math.Log(1 + Math.Max(1, busiest));
        }

        public static double Percent(long plays, long total) => total > 0 ? 100.0 * plays / total : 0;

        /// <summary>A count with thousands separators, the same on every machine.</summary>
        public static string FormatCount(long count) => count.ToString("N0", CultureInfo.InvariantCulture);

        /// <summary>"Lead: 1,161 plays · 64.8% of plays".</summary>
        public static string Describe(string path, long plays, long total) =>
            $"{path}: {FormatCount(plays)} plays · {Percent(plays, total).ToString("0.0", CultureInfo.InvariantCulture)}% of plays";
    }
}
