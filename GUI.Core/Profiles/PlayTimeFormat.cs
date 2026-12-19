using System;
using System.Globalization;

namespace RSMods
{
    /// <summary>Hours with one larger unit in brackets once the number gets hard to picture: "590.8 h (24.6 days)".</summary>
    public static class PlayTimeFormat
    {
        private const double HoursPerDay = 24;
        private const double DaysPerMonth = 30.44;
        private const double DaysPerYear = 365;

        /// <summary>Hours only under 48 h, then days, from 60 days months, from 365 days years. Culture-invariant.</summary>
        public static string FromHours(double hours)
        {
            if (double.IsNaN(hours) || double.IsInfinity(hours) || hours < 0)
                hours = 0;

            string main = Format(hours) + " h";
            double days = hours / HoursPerDay;

            if (hours < 48)
                return main;
            if (days < 60)
                return $"{main} ({Format(days)} days)";
            if (days < DaysPerYear)
                return $"{main} ({Format(days / DaysPerMonth)} months)";
            return $"{main} ({Format(days / DaysPerYear)} years)";
        }

        public static string FromSeconds(double seconds) => FromHours(seconds / 3600);

        private static string Format(double value) => value.ToString("0.0", CultureInfo.InvariantCulture);
    }
}
