#nullable enable
using System;
using System.Collections.Generic;
using System.Linq;

namespace RSMods.Util
{
    /// <summary>
    /// One key on the drawn keyboard. Position and size are in key widths: 1 is one letter key. Label is the text
    /// printed on the key, Name the words used for it in sentences ("Page Down").
    /// </summary>
    public sealed record KeyCap(string Vkey, string Label, double X, double Y, double Width = 1, double Height = 1, string? FullName = null)
    {
        public string Name => FullName ?? Label;
    }

    /// <summary>A full-size US (ANSI) keyboard, in the virtual-key names RSMods stores for hotkeys.</summary>
    public static class KeyboardLayout
    {
        /// <summary>The numpad Enter sends the same virtual key as the main Enter; this name never matches a binding.</summary>
        public const string NumpadEnter = "NUMPAD_ENTER";

        public static IReadOnlyList<KeyCap> FullSizeUs { get; } = Build();

        public static double Width => FullSizeUs.Max(k => k.X + k.Width);
        public static double Height => FullSizeUs.Max(k => k.Y + k.Height);

        private static readonly Dictionary<string, KeyCap> ByVkey =
            FullSizeUs.Where(k => k.Vkey != NumpadEnter).ToDictionary(k => k.Vkey, StringComparer.OrdinalIgnoreCase);

        // Keys a hotkey can use that aren't drawn: the mouse buttons, media keys and F13-F24.
        private static readonly Dictionary<string, string> OffBoardNames = new(StringComparer.OrdinalIgnoreCase)
        {
            ["VK_MBUTTON"] = "Middle mouse button",
            ["VK_XBUTTON1"] = "Mouse back button",
            ["VK_XBUTTON2"] = "Mouse forward button",
            ["VK_PLAY"] = "Play",
            ["VK_MEDIA_PLAY_PAUSE"] = "Media Play/Pause",
            ["VK_MEDIA_NEXT_TRACK"] = "Media Next",
            ["VK_MEDIA_PREV_TRACK"] = "Media Previous",
            ["VK_MEDIA_STOP"] = "Media Stop",
            ["VK_VOLUME_MUTE"] = "Mute",
            ["VK_VOLUME_DOWN"] = "Volume Down",
            ["VK_VOLUME_UP"] = "Volume Up",
        };

        public static KeyCap? Find(string vkey) => ByVkey.TryGetValue(vkey, out KeyCap? cap) ? cap : null;

        /// <summary>The words for a key in a sentence: "Page Down", "Num 5", "Mouse back button", "F13".</summary>
        public static string NameOf(string vkey)
        {
            if (Find(vkey) is { } cap)
                return cap.Name;
            if (OffBoardNames.TryGetValue(vkey, out string? name))
                return name;
            return KeyConversion.VKeyToUI(vkey);
        }

        private static List<KeyCap> Build()
        {
            var keys = new List<KeyCap>();
            void Row(double y, double x, params (string vkey, string label, double width, string? name)[] row)
            {
                foreach (var (vkey, label, width, name) in row)
                {
                    keys.Add(new KeyCap(vkey, label, x, y, width, 1, name));
                    x += width;
                }
            }
            (string, string, double, string?) K(string vkey, string label, double width = 1, string? name = null) => (vkey, label, width, name);

            // Function row, with gaps between the groups of four.
            Row(0, 0, K("VK_ESCAPE", "Esc", name: "Escape"));
            Row(0, 2, K("VK_F1", "F1"), K("VK_F2", "F2"), K("VK_F3", "F3"), K("VK_F4", "F4"));
            Row(0, 6.5, K("VK_F5", "F5"), K("VK_F6", "F6"), K("VK_F7", "F7"), K("VK_F8", "F8"));
            Row(0, 11, K("VK_F9", "F9"), K("VK_F10", "F10"), K("VK_F11", "F11"), K("VK_F12", "F12"));
            Row(0, 15.25, K("VK_SNAPSHOT", "PrtSc", name: "Print Screen"), K("VK_SCROLL", "ScrLk", name: "Scroll Lock"),
                K("VK_PAUSE", "Pause"));

            // Main block.
            Row(1.5, 0, K("VK_OEM_3", "`"), K("1", "1"), K("2", "2"), K("3", "3"), K("4", "4"), K("5", "5"), K("6", "6"),
                K("7", "7"), K("8", "8"), K("9", "9"), K("0", "0"), K("VK_OEM_MINUS", "-"), K("VK_OEM_PLUS", "="),
                K("VK_BACK", "Backspace", 2));
            Row(2.5, 0, K("VK_TAB", "Tab", 1.5), K("Q", "Q"), K("W", "W"), K("E", "E"), K("R", "R"), K("T", "T"),
                K("Y", "Y"), K("U", "U"), K("I", "I"), K("O", "O"), K("P", "P"), K("VK_OEM_4", "["), K("VK_OEM_6", "]"),
                K("VK_OEM_5", "\\", 1.5));
            Row(3.5, 0, K("VK_CAPITAL", "Caps", 1.75, "Caps Lock"), K("A", "A"), K("S", "S"), K("D", "D"), K("F", "F"),
                K("G", "G"), K("H", "H"), K("J", "J"), K("K", "K"), K("L", "L"), K("VK_OEM_1", ";"), K("VK_OEM_7", "'"),
                K("VK_RETURN", "Enter", 2.25));
            Row(4.5, 0, K("VK_LSHIFT", "Shift", 2.25, "Left Shift"), K("Z", "Z"), K("X", "X"), K("C", "C"), K("V", "V"),
                K("B", "B"), K("N", "N"), K("M", "M"), K("VK_OEM_COMMA", ","), K("VK_OEM_PERIOD", "."), K("VK_OEM_2", "/"),
                K("VK_RSHIFT", "Shift", 2.75, "Right Shift"));
            Row(5.5, 0, K("VK_LCONTROL", "Ctrl", 1.25, "Left Ctrl"), K("VK_LWIN", "Win", 1.25, "Windows key"),
                K("VK_LMENU", "Alt", 1.25, "Left Alt"), K("VK_SPACE", "Space", 6.25),
                K("VK_RMENU", "Alt", 1.25, "Right Alt"), K("VK_RWIN", "Win", 1.25, "Right Windows key"),
                K("VK_APPS", "Menu", 1.25, "Menu key"), K("VK_RCONTROL", "Ctrl", 1.25, "Right Ctrl"));

            // Navigation cluster and arrows.
            Row(1.5, 15.25, K("VK_INSERT", "Ins", name: "Insert"), K("VK_HOME", "Home"), K("VK_PRIOR", "PgUp", name: "Page Up"));
            Row(2.5, 15.25, K("VK_DELETE", "Del", name: "Delete"), K("VK_END", "End"), K("VK_NEXT", "PgDn", name: "Page Down"));
            Row(4.5, 16.25, K("VK_UP", "↑", name: "Up arrow"));
            Row(5.5, 15.25, K("VK_LEFT", "←", name: "Left arrow"), K("VK_DOWN", "↓", name: "Down arrow"),
                K("VK_RIGHT", "→", name: "Right arrow"));

            // Numpad. Plus and Enter are two rows tall.
            Row(1.5, 18.5, K("VK_NUMLOCK", "Num", name: "Num Lock"), K("VK_DIVIDE", "/", name: "Num /"),
                K("VK_MULTIPLY", "*", name: "Num *"), K("VK_SUBTRACT", "-", name: "Num -"));
            Row(2.5, 18.5, K("VK_NUMPAD7", "7", name: "Num 7"), K("VK_NUMPAD8", "8", name: "Num 8"), K("VK_NUMPAD9", "9", name: "Num 9"));
            keys.Add(new KeyCap("VK_ADD", "+", 21.5, 2.5, 1, 2, "Num +"));
            Row(3.5, 18.5, K("VK_NUMPAD4", "4", name: "Num 4"), K("VK_NUMPAD5", "5", name: "Num 5"), K("VK_NUMPAD6", "6", name: "Num 6"));
            Row(4.5, 18.5, K("VK_NUMPAD1", "1", name: "Num 1"), K("VK_NUMPAD2", "2", name: "Num 2"), K("VK_NUMPAD3", "3", name: "Num 3"));
            keys.Add(new KeyCap(NumpadEnter, "Ent", 21.5, 4.5, 1, 2, "Num Enter"));
            Row(5.5, 18.5, K("VK_NUMPAD0", "0", 2, "Num 0"), K("VK_DECIMAL", ".", name: "Num ."));

            return keys;
        }
    }
}
