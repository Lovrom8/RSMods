#nullable enable
using System.Linq;
using RSMods.Util;
using Xunit;

namespace RSMods.Core.Tests;

public sealed class KeyboardMapTests
{
    [Fact]
    public void VirtualKeysAreUnique()
    {
        var duplicates = KeyboardLayout.FullSizeUs.GroupBy(k => k.Vkey.ToUpperInvariant()).Where(g => g.Count() > 1).Select(g => g.Key);

        Assert.Empty(duplicates);
    }

    [Fact]
    public void NoTwoKeysOverlap()
    {
        var keys = KeyboardLayout.FullSizeUs;
        for (int i = 0; i < keys.Count; i++)
            for (int j = i + 1; j < keys.Count; j++)
            {
                KeyCap a = keys[i], b = keys[j];
                bool overlap = a.X < b.X + b.Width - 0.001 && b.X < a.X + a.Width - 0.001
                    && a.Y < b.Y + b.Height - 0.001 && b.Y < a.Y + a.Height - 0.001;
                Assert.False(overlap, $"{a.Name} overlaps {b.Name}");
            }
    }

    [Fact]
    public void HasTheFunctionRowArrowsNavigationAndNumpad()
    {
        string[] expected = ["VK_ESCAPE", "VK_F1", "VK_F12", "VK_UP", "VK_DOWN", "VK_LEFT", "VK_RIGHT", "VK_INSERT", "VK_PRIOR",
            "VK_NUMPAD0", "VK_ADD", "A", "Z", "0", "9", "VK_SPACE"];

        Assert.All(expected, vkey => Assert.NotNull(KeyboardLayout.Find(vkey)));
    }

    [Fact]
    public void EveryKeyFitsInsideTheBoard()
    {
        Assert.All(KeyboardLayout.FullSizeUs, k =>
        {
            Assert.True(k.X >= 0 && k.Y >= 0);
            Assert.True(k.X + k.Width <= KeyboardLayout.Width && k.Y + k.Height <= KeyboardLayout.Height);
        });
    }

    private static MappedKey Key(KeyboardMapResult map, string vkey) => map.Keys.Single(k => k.Cap.Vkey == vkey);

    [Fact]
    public void AFreeKeyIsMarkedFree()
    {
        MappedKey f7 = Key(KeyboardMap.Build([]), "VK_F7");

        Assert.Equal(KeyUse.Free, f7.Use);
        Assert.Equal("F7: free", f7.Tooltip);
    }

    [Fact]
    public void ABoundKeyNamesItsCommand()
    {
        MappedKey f2 = Key(KeyboardMap.Build([new("VK_F2", "Rewind Song", "Riff Repeater")]), "VK_F2");

        Assert.Equal(KeyUse.Hotkey, f2.Use);
        Assert.Equal("F2: Rewind Song (Riff Repeater)", f2.Tooltip);
    }

    [Fact]
    public void BindingsMatchWhateverTheCase()
    {
        Assert.Equal(KeyUse.Hotkey, Key(KeyboardMap.Build([new("vk_f2", "Rewind Song", "Riff Repeater")]), "VK_F2").Use);
        Assert.Equal(KeyUse.Hotkey, Key(KeyboardMap.Build([new("m", "Toggle Metronome", "Metronome")]), "M").Use);
    }

    [Fact]
    public void TwoCommandsShareAKey()
    {
        MappedKey z = Key(KeyboardMap.Build([new("Z", "Rewind", "A"), new("Z", "Loop", "B")]), "Z");

        Assert.Equal(KeyUse.Shared, z.Use);
        Assert.Equal(2, z.Commands.Count);
        Assert.Equal("Z:\nRewind (A)\nLoop (B)", z.Tooltip);
    }

    [Fact]
    public void AGameKeyNamesItsOwner()
    {
        MappedKey f11 = Key(KeyboardMap.Build([]), "VK_F11");

        Assert.Equal(KeyUse.Game, f11.Use);
        Assert.Equal("F11: Rocksmith uses it to toggle fullscreen", f11.Tooltip);
    }

    [Fact]
    public void AGameKeyThatIsBoundShowsBoth()
    {
        MappedKey f11 = Key(KeyboardMap.Build([new("VK_F11", "Show Song Timer", "Song Timer")]), "VK_F11");

        Assert.Equal(KeyUse.GameAndHotkey, f11.Use);
        Assert.Equal("F11:\nShow Song Timer (Song Timer)\nRocksmith uses it to toggle fullscreen", f11.Tooltip);
    }

    [Fact]
    public void KeysOffTheBoardAreListed()
    {
        var map = KeyboardMap.Build([new("VK_XBUTTON1", "Show Song Timer", "Song Timer"), new("VK_F13", "Loop", "Riff Repeater")]);

        Assert.Equal(["F13: Loop (Riff Repeater)", "Mouse back button: Show Song Timer (Song Timer)"],
            map.OffKeyboard.Select(o => o.Text));
        Assert.DoesNotContain(map.Keys, k => k.IsBound);
    }

    [Fact]
    public void UnboundCommandsAreIgnored()
    {
        var map = KeyboardMap.Build([new("", "Reload Settings", "RSMods"), new("  ", "Tune", "MIDI")]);

        Assert.Empty(map.OffKeyboard);
        Assert.DoesNotContain(map.Keys, k => k.IsBound);
    }

    [Fact]
    public void NumpadEnterNeverMatchesTheMainEnter()
    {
        var map = KeyboardMap.Build([new("VK_RETURN", "Something", "Mod")]);

        Assert.True(Key(map, "VK_RETURN").IsBound);
        Assert.False(Key(map, KeyboardLayout.NumpadEnter).IsBound);
    }

    [Fact]
    public void EveryRefusedKeyNamesWhoUsesIt()
    {
        Assert.All(GameKeys.All.Where(k => k.BlocksHotkey), k =>
            Assert.Contains(k.Owner, UnbindableKeys.Refusal(k.Vkey)));
    }
}
