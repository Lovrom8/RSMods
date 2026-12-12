#nullable enable
namespace RSMods.Util
{
    /// <summary>
    /// Keys the hotkey pages never offer: the game, Steam or Windows handles them first, so a bind on one would
    /// fire at the wrong time or never. The keys come from <see cref="GameKeys"/>.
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
            if (vkey.Length == 0 || GameKeys.Find(vkey) is not { BlocksHotkey: true } use)
                return null;

            return $"{KeyboardLayout.NameOf(vkey)} can't be a hotkey: {use.Sentence}.";
        }

        public static bool IsUnbindable(string inputName) => Refusal(inputName) is not null;
    }
}
