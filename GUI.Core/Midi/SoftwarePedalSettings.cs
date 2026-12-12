#nullable enable
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;

namespace RSMods.Core.Midi
{
    public enum PedalMessageType { Off, ProgramChange, ControlChange }

    /// <summary>
    /// How the Software Pedal sends its MIDI message: the "Settings" strings
    /// (AutoTuneForSoftwareSemitoneSettings, AutoTuneForSoftwareTrueTuningSettings). The DLL reads
    /// "endValue, PC|CC, channel[, controller]", split on ", ", with the channel counted from 0. Channel here is 1-16.
    /// EndValue is sent when the song ends, if a trigger fired during it.
    /// </summary>
    public sealed record PedalMessage(PedalMessageType Type, int Channel, int Controller, int EndValue)
    {
        /// <summary>Reads a stored string leniently (any spacing, pc/cc in any case) so a hand-typed value shows as meant.</summary>
        public static PedalMessage Parse(string? text, int defaultController)
        {
            string[] parts = (text ?? string.Empty).Split(',').Select(p => p.Trim()).ToArray();
            PedalMessageType type = parts.Length > 1 ? parts[1].ToUpperInvariant() switch
            {
                "PC" => PedalMessageType.ProgramChange,
                "CC" => PedalMessageType.ControlChange,
                _ => PedalMessageType.Off,
            } : PedalMessageType.Off;

            int endValue = MidiByte(Number(parts, 0, 0));
            int channel = (Math.Abs(Number(parts, 2, 0)) % 16) + 1;
            int controller = MidiByte(Number(parts, 3, defaultController));
            return new PedalMessage(type, channel, controller, endValue);
        }

        /// <summary>The stored form the DLL reads; Off is empty.</summary>
        public string Serialize() => Type switch
        {
            PedalMessageType.ProgramChange => $"{EndValue}, PC, {Channel - 1}",
            PedalMessageType.ControlChange => $"{EndValue}, CC, {Channel - 1}, {Controller}",
            _ => string.Empty,
        };

        private static int Number(string[] parts, int index, int fallback) =>
            index < parts.Length && int.TryParse(parts[index], NumberStyles.Integer, CultureInfo.InvariantCulture, out int value) ? value : fallback;

        internal static int MidiByte(int value) => Math.Clamp(value, 0, 127);
    }

    /// <summary>One trigger: when the song needs Key, send Value.</summary>
    public sealed record PedalTrigger(int Key, int Value);

    /// <summary>
    /// The "Triggers" strings: entries "key value" joined by ", ". For semitones the key is the pitch shift the song
    /// needs from the guitar's tuning (-2 is two semitones down); for true tuning it is the song's A in whole Hz.
    /// </summary>
    public static class PedalTriggers
    {
        /// <summary>
        /// Reads a stored string. Entries that aren't two numbers are dropped, and a repeated key keeps its first
        /// value as the DLL does; either sets <paramref name="hadProblems"/>.
        /// </summary>
        public static List<PedalTrigger> Parse(string? text, out bool hadProblems)
        {
            hadProblems = false;
            var triggers = new List<PedalTrigger>();
            foreach (string entry in (text ?? string.Empty).Split(',').Select(e => e.Trim()).Where(e => e.Length > 0))
            {
                string[] pieces = entry.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
                if (pieces.Length != 2
                    || !int.TryParse(pieces[0], NumberStyles.Integer, CultureInfo.InvariantCulture, out int key)
                    || !int.TryParse(pieces[1], NumberStyles.Integer, CultureInfo.InvariantCulture, out int value)
                    || triggers.Any(t => t.Key == key))
                {
                    hadProblems = true;
                    continue;
                }

                triggers.Add(new PedalTrigger(key, PedalMessage.MidiByte(value)));
            }

            return triggers;
        }

        /// <summary>Sorted by key; a repeated key keeps its first value.</summary>
        public static string Serialize(IEnumerable<PedalTrigger> triggers) =>
            string.Join(", ", triggers
                .GroupBy(t => t.Key)
                .Select(g => g.First())
                .OrderBy(t => t.Key)
                .Select(t => $"{t.Key} {PedalMessage.MidiByte(t.Value)}"));

        /// <summary>"2 semitones down", "1 semitone up", "No shift".</summary>
        public static string DescribeShift(int shift) => shift switch
        {
            0 => "No shift",
            1 or -1 => $"1 semitone {(shift < 0 ? "down" : "up")}",
            _ => $"{Math.Abs(shift)} semitones {(shift < 0 ? "down" : "up")}",
        };
    }
}
