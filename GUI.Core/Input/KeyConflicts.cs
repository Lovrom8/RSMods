#nullable enable
using System;
using System.Collections.Generic;
using System.Linq;

namespace RSMods.Util
{
    /// <summary>A command and the key it is bound to; an empty key means unbound.</summary>
    public sealed record KeyBinding(string Id, string Vkey);

    /// <summary>Finds commands that share a key. Two commands on one key both fire, which is rarely what's meant.</summary>
    public static class KeyConflicts
    {
        /// <summary>
        /// For every command that shares its key, the ids of the other commands on that key. Unbound commands never
        /// conflict, and commands that don't conflict are absent.
        /// </summary>
        public static IReadOnlyDictionary<string, IReadOnlyList<string>> Find(IEnumerable<KeyBinding> bindings)
        {
            var result = new Dictionary<string, IReadOnlyList<string>>(StringComparer.Ordinal);

            var groups = bindings
                .Where(b => !string.IsNullOrWhiteSpace(b.Vkey))
                .GroupBy(b => b.Vkey, StringComparer.OrdinalIgnoreCase)
                .Where(g => g.Count() > 1);

            foreach (var group in groups)
            {
                foreach (KeyBinding binding in group)
                    result[binding.Id] = group.Where(b => b.Id != binding.Id).Select(b => b.Id).ToList();
            }

            return result;
        }
    }
}
