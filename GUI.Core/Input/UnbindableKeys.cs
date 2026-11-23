#nullable enable
using System;

namespace RSMods.Util
{
    /// <summary>
    /// Keys the hotkey pages never offer: the game, Steam or Windows handles them first, so a bind on one would
    /// fire at the wrong time or never.
    /// </summary>
    public static class UnbindableKeys
    {
        /// <summary>
        /// Why a key can't be a hotkey, as a sentence for the user; null when it is allowed. Takes a framework key
        /// name (Key.F11.ToString()) or a stored virtual key (VK_F11).
        /// </summary>
        public static string? Refusal(string inputName)
        {
            string vkey = KeyConversion.VirtualKey(inputName);
            if (vkey.Length == 0)
                return null;

            return vkey.ToUpperInvariant() switch
            {
                "VK_F11" => "F11 can't be a hotkey: it toggles fullscreen in the game.",
                "VK_F12" => "F12 can't be a hotkey: Steam uses it for screenshots.",
                "VK_RETURN" => Menus("Enter"),
                "VK_ESCAPE" => Menus("Escape"),
                "VK_SPACE" => Menus("Space"),
                "VK_DELETE" => Menus("Delete"),
                "VK_PRIOR" => Menus("Page Up"),
                "VK_NEXT" => Menus("Page Down"),
                var numpad when IsNumpad(numpad) =>
                    $"{KeyConversion.VKeyToUI(vkey)} can't be a hotkey: the numpad is handled by the game or Windows.",
                _ => null,
            };
        }

        public static bool IsUnbindable(string inputName) => Refusal(inputName) is not null;

        private static string Menus(string name) => $"{name} can't be a hotkey: the game's menus use it.";

        private static bool IsNumpad(string vkey) =>
            vkey.StartsWith("VK_NUMPAD", StringComparison.Ordinal) ||
            vkey is "VK_ADD" or "VK_SUBTRACT" or "VK_MULTIPLY" or "VK_DIVIDE" or "VK_DECIMAL" or "VK_SEPARATOR" or "VK_NUMLOCK";
    }
}
