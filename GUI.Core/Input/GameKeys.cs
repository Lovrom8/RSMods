#nullable enable
using System;
using System.Collections.Generic;
using System.Linq;

namespace RSMods.Util
{
    /// <summary>
    /// A key something other than RSMods already uses. Use completes "Owner ...": "Rocksmith uses it to toggle
    /// fullscreen". BlocksHotkey keys can't be bound, because the other use would win or both would fire at once;
    /// the rest only show on the keyboard map, since the game uses them on some screens and a hotkey still works.
    /// </summary>
    public sealed record GameKeyUse(string Vkey, string Owner, string Use, bool BlocksHotkey = false)
    {
        public string Sentence => $"{Owner} {Use}";
    }

    /// <summary>
    /// The keys Rocksmith, Steam and Windows use. The keyboard map and the bind refusal both read this list.
    /// Rocksmith's keys come from its keyboard bindings in static.psarc (the "Keyboard" input map and the actions'
    /// Win32 keys), plus F11, which the game's window handles itself. Checked against Remastered September 2022.
    /// </summary>
    public static class GameKeys
    {
        public const string Rocksmith = "Rocksmith";
        public const string Steam = "Steam";
        public const string Windows = "Windows";

        public static IReadOnlyList<GameKeyUse> All { get; } = Build();

        private static readonly Dictionary<string, GameKeyUse> ByVkey = All.ToDictionary(k => k.Vkey, StringComparer.OrdinalIgnoreCase);

        public static GameKeyUse? Find(string vkey) => ByVkey.TryGetValue(vkey, out GameKeyUse? use) ? use : null;

        private static List<GameKeyUse> Build()
        {
            var keys = new List<GameKeyUse>();
            void Game(string use, bool blocks, params string[] vkeys)
            {
                foreach (string vkey in vkeys)
                    keys.Add(new GameKeyUse(vkey, Rocksmith, use, blocks));
            }

            // Keys a hotkey can't use: the game answers them on most screens.
            Game("uses it to toggle fullscreen", true, "VK_F11");
            Game("uses it to go back and to pause a song", true, "VK_ESCAPE");
            Game("uses it to select in menus", true, "VK_RETURN");
            Game("uses it for Start and the in-song Tools menu", true, "VK_SPACE");
            Game("uses it to remove gear, skip the tuner and resume from Riff Repeater", true, "VK_DELETE");
            Game("uses it to page through lists and to change section in Riff Repeater", true, "VK_PRIOR", "VK_NEXT");
            Game("uses the numpad for tone switching and tempo, and as arrows with Num Lock off", true,
                "VK_NUMPAD0", "VK_NUMPAD1", "VK_NUMPAD2", "VK_NUMPAD3", "VK_NUMPAD4", "VK_NUMPAD5", "VK_NUMPAD6",
                "VK_NUMPAD7", "VK_NUMPAD8", "VK_NUMPAD9", "VK_ADD", "VK_SUBTRACT");

            // Keys the game uses on some screens; a hotkey on one still works.
            Game("uses it to change sorting and path in menus", false, "VK_TAB");
            Game("uses it to go back and to skip the tuner", false, "VK_BACK");
            Game("uses it to move around menus and to zoom in Riff Repeater", false, "VK_UP", "VK_DOWN");
            Game("uses it to move around menus and to skip in Riff Repeater", false, "VK_LEFT", "VK_RIGHT");
            Game("uses it to jump to the top of lists and to open Missions", false, "VK_HOME");
            Game("uses it to jump to the bottom of lists", false, "VK_END");
            Game("uses it to open Missions", false, "VK_LCONTROL", "VK_RCONTROL");
            Game("uses it to search the song list", false, "VK_LSHIFT", "VK_RSHIFT");
            Game("uses it for the song list filter", false, "VK_LMENU", "VK_RMENU");
            Game("uses it in Riff Repeater to go to the next section", false, "I", "W");
            Game("uses it in Riff Repeater to go to the previous section", false, "K", "S");
            Game("uses it in Riff Repeater to skip forward, and to open Leaderboards", false, "L");
            Game("uses it in Riff Repeater to skip forward", false, "D");
            Game("uses it in Riff Repeater to skip back", false, "J", "A");
            Game("uses it for No in dialogs and to swap cables", false, "N");
            Game("uses it to move between main menu banners", false, "O", "P");
            Game("uses it to raise the tempo in Session Mode", false, "0");
            Game("uses it to lower the tempo in Session Mode", false, "9");
            Game("uses it to switch tones in a song", false, "1", "2", "3", "4", "5", "6", "7", "8");
            Game("uses it for tempo and song list actions", false, "VK_OEM_MINUS", "VK_OEM_PLUS");
            Game("uses it to jump between list sections", false, "VK_OEM_4", "VK_OEM_6");
            Game("uses it to reverse the song list order", false, "VK_OEM_5");

            keys.Add(new GameKeyUse("VK_F12", Steam, "uses it for screenshots", true));
            keys.Add(new GameKeyUse("VK_SNAPSHOT", Windows, "uses it for screenshots"));
            keys.Add(new GameKeyUse("VK_LWIN", Windows, "uses it for the Start menu"));
            keys.Add(new GameKeyUse("VK_RWIN", Windows, "uses it for the Start menu"));

            const string numLock = "changes what the numpad sends when Num Lock is toggled";
            foreach (string vkey in new[] { "VK_NUMLOCK", "VK_MULTIPLY", "VK_DIVIDE", "VK_DECIMAL", "VK_SEPARATOR" })
                keys.Add(new GameKeyUse(vkey, Windows, numLock, true));

            return keys;
        }
    }
}
