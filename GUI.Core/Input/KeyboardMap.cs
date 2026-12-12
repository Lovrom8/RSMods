#nullable enable
using System;
using System.Collections.Generic;
using System.Linq;

namespace RSMods.Util
{
    /// <summary>A hotkey command and the key it is bound to. Mod is the mod the command belongs to.</summary>
    public sealed record BoundCommand(string Vkey, string Command, string Mod)
    {
        public string Text => string.IsNullOrEmpty(Mod) || Mod == Command ? Command : $"{Command} ({Mod})";
    }

    public enum KeyUse { Free, Hotkey, Shared, Game, GameAndHotkey }

    /// <summary>One drawn key with what uses it. Tooltip names the key, then one line per use.</summary>
    public sealed record MappedKey(KeyCap Cap, IReadOnlyList<BoundCommand> Commands, GameKeyUse? Game, string Tooltip)
    {
        public KeyUse Use => (Game, Commands.Count) switch
        {
            (null, 0) => KeyUse.Free,
            (null, 1) => KeyUse.Hotkey,
            (null, _) => KeyUse.Shared,
            (_, 0) => KeyUse.Game,
            _ => KeyUse.GameAndHotkey,
        };

        public bool IsBound => Commands.Count > 0;
        public bool IsShared => Commands.Count > 1;
        public bool IsGame => Game is not null;
    }

    /// <summary>A bound key that isn't drawn on the keyboard (mouse buttons, media keys, F13-F24).</summary>
    public sealed record OffKeyboardBinding(string KeyName, IReadOnlyList<BoundCommand> Commands)
    {
        public string Text => $"{KeyName}: {string.Join(", ", Commands.Select(c => c.Text))}";
    }

    public sealed record KeyboardMapResult(IReadOnlyList<MappedKey> Keys, IReadOnlyList<OffKeyboardBinding> OffKeyboard);

    /// <summary>Joins the drawn keyboard with the user's bindings and the keys others use.</summary>
    public static class KeyboardMap
    {
        public static KeyboardMapResult Build(IEnumerable<BoundCommand> bindings)
        {
            var byKey = bindings
                .Where(b => !string.IsNullOrWhiteSpace(b.Vkey))
                .GroupBy(b => b.Vkey.Trim(), StringComparer.OrdinalIgnoreCase)
                .ToDictionary(g => g.Key, g => (IReadOnlyList<BoundCommand>)g.ToList(), StringComparer.OrdinalIgnoreCase);

            var keys = KeyboardLayout.FullSizeUs.Select(cap =>
            {
                IReadOnlyList<BoundCommand> commands = byKey.TryGetValue(cap.Vkey, out var found) ? found : [];
                GameKeyUse? game = GameKeys.Find(cap.Vkey);
                return new MappedKey(cap, commands, game, Tooltip(cap.Name, commands, game));
            }).ToList();

            var offKeyboard = byKey
                .Where(pair => KeyboardLayout.Find(pair.Key) is null)
                .Select(pair => new OffKeyboardBinding(KeyboardLayout.NameOf(pair.Key), pair.Value))
                .OrderBy(o => o.KeyName, StringComparer.OrdinalIgnoreCase)
                .ToList();

            return new KeyboardMapResult(keys, offKeyboard);
        }

        private static string Tooltip(string name, IReadOnlyList<BoundCommand> commands, GameKeyUse? game)
        {
            if (commands.Count == 0 && game is null)
                return $"{name}: free";

            var lines = commands.Select(c => c.Text).ToList();
            if (game is not null)
                lines.Add(game.Sentence);

            return lines.Count == 1 ? $"{name}: {lines[0]}" : $"{name}:\n{string.Join("\n", lines)}";
        }
    }
}
