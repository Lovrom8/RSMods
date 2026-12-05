#nullable enable
using System;
using System.IO;

namespace RSMods.Core.Settings;

/// <summary>
/// The <c>exe:&lt;name&gt;</c> editor value: a mod's own setup program, shipped next to RSMods.exe. A manifest can come
/// from a custom build, so only a plain .exe file name in that folder is ever started: no folders, no arguments.
/// </summary>
public static class SetupApp
{
    public const string EditorPrefix = "exe:";

    public static bool IsSetupApp(string editor) => editor.StartsWith(EditorPrefix, StringComparison.Ordinal);

    /// <summary>The program's full path in <paramref name="appFolder"/>, or null when the name isn't allowed.</summary>
    public static string? Resolve(string editor, string appFolder)
    {
        if (!IsSetupApp(editor))
            return null;

        string name = editor.Substring(EditorPrefix.Length);
        bool plainName = name.Length > 0
            && name.IndexOfAny(Path.GetInvalidFileNameChars()) < 0
            && name.IndexOfAny(['/', '\\', ':']) < 0
            && name.Trim() == name;
        bool program = name.EndsWith(".exe", StringComparison.OrdinalIgnoreCase) && name.Length > ".exe".Length;
        if (!plainName || !program)
            return null;

        return Path.Combine(appFolder, name);
    }
}
