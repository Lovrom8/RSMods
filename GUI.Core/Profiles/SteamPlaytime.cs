#nullable enable
using System;
using System.Collections.Generic;
using System.IO;
using System.Text.RegularExpressions;

namespace RSMods
{
    /// <summary>
    /// The playtime Steam keeps for Rocksmith in the account's localconfig.vdf: the whole account, not one profile,
    /// and it can lag Steam. Read only.
    /// </summary>
    public static class SteamPlaytime
    {
        private const string AppId = "221680";

        private static readonly Regex Token = new("\"(?:\\\\.|[^\"\\\\])*\"|[{}]", RegexOptions.Compiled);

        /// <summary>
        /// Hours (to one decimal) for the account that owns <paramref name="saveFolder"/>, which Steam keeps at
        /// userdata/&lt;account&gt;/221680/remote; null when its cache has no playtime for the game.
        /// </summary>
        public static double? ReadHours(string? saveFolder)
        {
            if (string.IsNullOrEmpty(saveFolder))
                return null;

            try
            {
                string config = Path.GetFullPath(Path.Combine(saveFolder, "..", "..", "config", "localconfig.vdf"));
                return File.Exists(config) ? HoursFrom(File.ReadAllText(config)) : null;
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException)
            {
                return null;
            }
        }

        /// <summary>The playtime of Rocksmith in the text of a localconfig.vdf.</summary>
        public static double? HoursFrom(string vdf)
        {
            Dictionary<string, object>? app = Find(Parse(vdf), "userlocalconfigstore", "software", "valve", "steam", "apps", AppId);
            if (app is null || !app.TryGetValue("playtime", out object? value) || value is not string text ||
                !long.TryParse(text, out long minutes) || minutes < 0)
            {
                return null;
            }

            return Math.Round(minutes / 60.0, 1);
        }

        private static Dictionary<string, object>? Find(Dictionary<string, object> root, params string[] keys)
        {
            Dictionary<string, object>? node = root;
            foreach (string key in keys)
            {
                if (node is null || !node.TryGetValue(key, out object? child))
                    return null;
                node = child as Dictionary<string, object>;
            }

            return node;
        }

        // Keys are case-insensitive in Steam's files, so they are compared lower-cased.
        private static Dictionary<string, object> Parse(string vdf)
        {
            var root = new Dictionary<string, object>();
            var stack = new Stack<Dictionary<string, object>>();
            stack.Push(root);

            string? key = null;
            foreach (Match match in Token.Matches(vdf))
            {
                string token = match.Value;
                if (token == "}")
                {
                    if (stack.Count > 1)
                        stack.Pop();
                    key = null;
                }
                else if (token == "{")
                {
                    if (key is null)
                        continue;
                    var child = new Dictionary<string, object>();
                    stack.Peek()[key] = child;
                    stack.Push(child);
                    key = null;
                }
                else if (key is null)
                {
                    key = token[1..^1].ToLowerInvariant();
                }
                else
                {
                    stack.Peek()[key] = token[1..^1];
                    key = null;
                }
            }

            return root;
        }
    }
}
