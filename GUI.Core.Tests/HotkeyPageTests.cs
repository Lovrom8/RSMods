#nullable enable
using System;
using System.Collections.Generic;
using System.Linq;
using RSMods.Core.Settings;
using RSMods.Util;
using Xunit;

namespace RSMods.Core.Tests;

public sealed class HotkeyPageTests : IDisposable
{
    private readonly TemporaryDirectory _dir = new();
    private readonly ManifestService _manifest = new();
    private readonly IReadOnlyList<ModCard> _cards;

    public HotkeyPageTests()
    {
        var coordinator = new SettingsCoordinator(_manifest);
        coordinator.Load(new IniManager(_dir.File("RSMods.ini")));
        _cards = ModCardCatalog.Build(_manifest.AllSettings, coordinator.Mods);
    }

    public void Dispose() => _dir.Dispose();

    private IEnumerable<SettingDescriptor> KeyDescriptors => _manifest.AllSettings.Where(d => d.Type == SettingType.Key);

    [Fact]
    public void EveryManifestKeyIsOnACard()
    {
        var onCards = _cards.SelectMany(c => c.Entries).SelectMany(e => e.Keybinds).Select(k => k.Key).ToHashSet();

        Assert.NotEmpty(KeyDescriptors);
        Assert.All(KeyDescriptors, d => Assert.Contains(d.Key, onCards));
    }

    [Fact]
    public void ReloadSettingsAndMidiPedalTuneShipUnbound()
    {
        foreach (string key in new[] { "ReloadSettingsKey", "ManualMidiAutoTuneKey" })
        {
            SettingDescriptor descriptor = KeyDescriptors.Single(d => d.Key == key);
            Assert.True(string.IsNullOrEmpty(descriptor.Default));
        }
    }

    [Fact]
    public void NoKeyShipsBoundToAnUnbindableKey()
    {
        Assert.All(KeyDescriptors.Where(d => !string.IsNullOrEmpty(d.Default)),
            d => Assert.Null(UnbindableKeys.Refusal(d.Default)));
    }

    [Theory]
    [InlineData("F11")]
    [InlineData("F12")]
    [InlineData("Return")]
    [InlineData("Enter")]
    [InlineData("Escape")]
    [InlineData("Space")]
    [InlineData("Delete")]
    [InlineData("PageUp")]
    [InlineData("Prior")]
    [InlineData("PageDown")]
    [InlineData("Next")]
    [InlineData("NumPad0")]
    [InlineData("NumPad9")]
    [InlineData("Add")]
    [InlineData("Subtract")]
    [InlineData("Multiply")]
    [InlineData("Divide")]
    [InlineData("Decimal")]
    [InlineData("NumLock")]
    [InlineData("VK_F11")]
    [InlineData("vk_return")]
    public void ReservedKeysAreRefusedWithAReason(string key)
    {
        string? reason = UnbindableKeys.Refusal(key);

        Assert.NotNull(reason);
        Assert.Contains("can't be a hotkey", reason);
        Assert.True(UnbindableKeys.IsUnbindable(key));
    }

    [Theory]
    [InlineData("F1")]
    [InlineData("F9")]
    [InlineData("F10")]
    [InlineData("F13")]
    [InlineData("A")]
    [InlineData("D5")]
    [InlineData("Insert")]
    [InlineData("Home")]
    [InlineData("Pause")]
    [InlineData("Backspace")]
    [InlineData("Left")]
    [InlineData("Up")]
    [InlineData("Down")]
    [InlineData("Right")]
    [InlineData("OemSemicolon")]
    [InlineData("SlashQuestionMark")]
    [InlineData("VK_F9")]
    [InlineData("")]
    [InlineData("NotAKey")]
    public void OrdinaryKeysAreNotRefused(string key) => Assert.Null(UnbindableKeys.Refusal(key));

    [Theory]
    [InlineData("Backspace", "VK_BACK")]
    [InlineData("Left", "VK_LEFT")]
    [InlineData("Up", "VK_UP")]
    [InlineData("Down", "VK_DOWN")]
    [InlineData("Right", "VK_RIGHT")]
    public void TextNavigationKeysRemainBindableAndAppearAsGameKeys(string key, string vkey)
    {
        Assert.Null(UnbindableKeys.Refusal(key));

        GameKeyUse? use = GameKeys.Find(vkey);
        Assert.NotNull(use);
        Assert.False(use!.BlocksHotkey);
    }

    // Avalonia's Key.ToString() for the US symbol keys. Key enum members share values, so some come out as the
    // numbered name (Oem3, Oem4) rather than the descriptive one.
    [Theory]
    [InlineData("Oem3", "VK_OEM_3")]
    [InlineData("OemSemicolon", "VK_OEM_1")]
    [InlineData("OemPlus", "VK_OEM_PLUS")]
    [InlineData("OemComma", "VK_OEM_COMMA")]
    [InlineData("OemMinus", "VK_OEM_MINUS")]
    [InlineData("OemPeriod", "VK_OEM_PERIOD")]
    [InlineData("OemQuestion", "VK_OEM_2")]
    [InlineData("Oem4", "VK_OEM_4")]
    [InlineData("OemPipe", "VK_OEM_5")]
    [InlineData("OemCloseBrackets", "VK_OEM_6")]
    [InlineData("OemQuotes", "VK_OEM_7")]
    public void AvaloniaSymbolKeyNamesConvert(string avaloniaName, string vkey) =>
        Assert.Equal(vkey, KeyConversion.VirtualKey(avaloniaName));

    [Fact]
    public void RefusalMessagesNameTheKey()
    {
        Assert.StartsWith("F11", UnbindableKeys.Refusal("F11"));
        Assert.StartsWith("Page Down", UnbindableKeys.Refusal("PageDown"));
        Assert.StartsWith("Num 5", UnbindableKeys.Refusal("NumPad5"));
    }

    [Fact]
    public void KeysSharedByTwoCommandsConflictBothWays()
    {
        var conflicts = KeyConflicts.Find([new("rewind", "Z"), new("loop", "Y"), new("other", "z")]);

        Assert.Equal(["other"], conflicts["rewind"]);
        Assert.Equal(["rewind"], conflicts["other"]);
        Assert.False(conflicts.ContainsKey("loop"));
    }

    [Fact]
    public void ThreeCommandsOnOneKeyListTheOtherTwo()
    {
        var conflicts = KeyConflicts.Find([new("a", "VK_F2"), new("b", "VK_F2"), new("c", "VK_F2")]);

        Assert.Equal(["b", "c"], conflicts["a"]);
        Assert.Equal(["a", "b"], conflicts["c"]);
    }

    [Fact]
    public void UnboundCommandsNeverConflict()
    {
        var conflicts = KeyConflicts.Find([new("reload", ""), new("tune", ""), new("blank", "  ")]);

        Assert.Empty(conflicts);
    }

    [Fact]
    public void ShippedDefaultsDoNotConflict()
    {
        var bindings = KeyDescriptors
            .Where(d => !string.IsNullOrEmpty(d.Default))
            .Select(d => new KeyBinding(d.Key, KeyConversion.VirtualKey(d.Default)));

        Assert.Empty(KeyConflicts.Find(bindings));
    }
}
