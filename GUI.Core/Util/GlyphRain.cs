using System;

namespace RSMods
{
    /// <summary>
    /// The falling-glyph background of the GUI: columns of guitar glyphs drifting down a band at the bottom of the
    /// window. This is only the numbers (where each stream is, which glyph a row holds, how strong it is); the control
    /// draws them. Arrays are sized on resize, never per step.
    /// </summary>
    public sealed class GlyphRainField
    {
        /// <summary>The glyphs a stream is made of. Swap the list to change the look: fret numbers, note names, tab symbols.</summary>
        public static readonly string[] Glyphs = BuildGlyphs();

        public const int MinLength = 4;
        public const int MaxLength = 9;

        // Rows per second; a row is about a glyph tall, so this is a slow drift.
        private const double MinSpeed = 1.6;
        private const double MaxSpeed = 3.6;
        private const double MaxRest = 5;

        private readonly Random _random;
        private double[] _head = [];
        private double[] _speed = [];
        private int[] _length = [];
        private double[] _rest = [];
        private int[] _salt = [];

        public GlyphRainField(int seed = 0) => _random = new Random(seed);

        public int Columns { get; private set; }

        public int Rows { get; private set; }

        private static string[] BuildGlyphs()
        {
            var glyphs = new System.Collections.Generic.List<string>();
            for (int fret = 0; fret <= 24; fret++)
                glyphs.Add(fret.ToString(System.Globalization.CultureInfo.InvariantCulture));
            glyphs.AddRange(["E", "A", "D", "G", "B", "C", "F", "A#", "C#", "D#", "F#", "G#"]);
            glyphs.AddRange(["h", "p", "/", "\\", "~", "x", "b", "r"]);
            return glyphs.ToArray();
        }

        /// <summary>Sets the grid size. Streams of columns that stay keep going; new columns start at random places.</summary>
        public void Resize(int columns, int rows)
        {
            columns = Math.Max(0, columns);
            rows = Math.Max(1, rows);
            if (columns > _head.Length)
            {
                int old = _head.Length;
                Array.Resize(ref _head, columns);
                Array.Resize(ref _speed, columns);
                Array.Resize(ref _length, columns);
                Array.Resize(ref _rest, columns);
                Array.Resize(ref _salt, columns);
                for (int c = old; c < columns; c++)
                    Start(c, rows, scatter: true);
            }

            Columns = columns;
            Rows = rows;
        }

        /// <summary>True while the column's stream is on its way down; false while it rests before the next one.</summary>
        public bool IsFalling(int column) => _rest[column] <= 0;

        /// <summary>The row of the stream's leading glyph; fractional, negative before it enters the band.</summary>
        public double Head(int column) => _head[column];

        public int Length(int column) => _length[column];

        public int Salt(int column) => _salt[column];

        /// <summary>Moves every stream down by <paramref name="seconds"/>.</summary>
        public void Step(double seconds)
        {
            for (int c = 0; c < Columns; c++)
            {
                if (_rest[c] > 0)
                {
                    _rest[c] -= seconds;
                    if (_rest[c] <= 0)
                        Start(c, Rows, scatter: false);
                    continue;
                }

                _head[c] += _speed[c] * seconds;
                if (_head[c] - _length[c] >= Rows)
                    _rest[c] = 0.2 + (_random.NextDouble() * MaxRest);
            }
        }

        private void Start(int column, int rows, bool scatter)
        {
            _length[column] = _random.Next(MinLength, MaxLength + 1);
            _speed[column] = MinSpeed + (_random.NextDouble() * (MaxSpeed - MinSpeed));
            _salt[column]++;
            if (scatter)
            {
                // About one column in three is resting, the rest are somewhere down the band.
                if (_random.Next(3) == 0)
                {
                    _head[column] = 0;
                    _rest[column] = _random.NextDouble() * MaxRest + 0.2;
                }
                else
                {
                    _head[column] = (_random.NextDouble() * (rows + _length[column])) - _length[column];
                    _rest[column] = 0;
                }
            }
            else
            {
                _head[column] = -_random.NextDouble();
                _rest[column] = 0;
            }
        }

        /// <summary>The glyph in a row of a stream. The same row keeps its glyph while the stream passes; a new stream differs.</summary>
        public static int GlyphIndex(int column, int salt, int row)
        {
            unchecked
            {
                uint h = (uint)column * 73856093u ^ (uint)salt * 19349663u ^ (uint)row * 83492791u;
                h ^= h >> 15;
                h *= 2246822519u;
                h ^= h >> 13;
                return (int)(h % (uint)Glyphs.Length);
            }
        }

        /// <summary>How many quarter turns the glyph at this index is drawn turned (after being mirrored): most none, a few a quarter or half turn.</summary>
        public static int QuarterTurns(int glyph) => (glyph % 7) switch { 2 => 1, 5 => 2, _ => 0 };

        /// <summary>How strong the background is at a vertical position of its band: 0 at the top, 1 at the bottom, smooth between.</summary>
        public static double Fade(double position)
        {
            double t = Math.Clamp(position, 0, 1);
            return t * t * (3 - (2 * t));
        }

        /// <summary>How bright a stream's glyph is, 1 for the leading glyph (index 0) falling to 0 past its tail.</summary>
        public static double TrailStrength(int index, int length)
        {
            if (index < 0 || index >= length)
                return 0;
            return 1 - ((double)index / length);
        }
    }

    /// <summary>The smallest window the layout holds in, and what a remembered size is clamped to.</summary>
    public static class WindowLimits
    {
        // Width: the sidebar (236) plus Home's stacked stats column (560) and the page gutters (64); that also holds the
        // Mods cards, the Hotkeys header and the top bar. Height: the search results list (about 530) fits, and the
        // sidebar keeps its brand block, an update plaque and the settings button, with the nav list scrolling.
        public const double MinWidth = 860;
        public const double MinHeight = 560;

        /// <summary>A size below the minimum (or not a size at all) becomes the minimum.</summary>
        public static double ClampWidth(double width) => double.IsFinite(width) ? Math.Max(MinWidth, width) : MinWidth;

        public static double ClampHeight(double height) => double.IsFinite(height) ? Math.Max(MinHeight, height) : MinHeight;
    }
}
