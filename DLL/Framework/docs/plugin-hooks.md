# Hooking the game's code from a plugin: `rsmods.hooks`

> **Status: built, and tried in the Learn & Play edition (2026-12-23).** Step 17 of [`plugin-loader-plan.md`](plugin-loader-plan.md).
> `rsmods.patch` replaces bytes; this lets a plugin run code of its own at an address in the game.

## The idea

A plugin gives an address, the bytes it expects there and a C function. RSMods puts a jump at the address. When a game
thread reaches it, RSMods saves every register, calls the function with a copy of them, writes back what it changed,
and continues where the function says. The plugin contains no assembly and never writes to the game's code.

The guard RSMods has against controller axes the game has no room for, written as a plugin:

```cpp
// The function takes one stack argument, a record: its axis index at +4, and -1 at +8 when it is an axis.
RSHookNext CheckAxis(RSHookRegisters& regs) {
	const auto* arguments = reinterpret_cast<const std::uint32_t*>(regs.esp) + 1;
	const auto* record = reinterpret_cast<const std::uint32_t*>(arguments[0]);

	const bool isAxis = record[2] == 0xFFFFFFFF;
	const bool outOfRange = record[1] >= 4;
	return isAxis && outOfRange ? RSHookReturn : RSHookRun;
}

void OnEnabled(Context& ctx) override {
	const auto check = RSModsSdk::Hook<&AxisGuard::CheckAxis>(this);
	const bool placed = ctx.PlaceHooks({
		.name = "axis-guard",
		.september2022 = { { .address = 0x005E2080, .expected = "55 8B EC 83 EC 08", .run = check, .argumentBytes = 4 } },
		.learnAndPlayDec2024 = { { .address = 0x001E3070, .expected = "55 8B EC 83 EC 08", .run = check, .argumentBytes = 4 } },
	});
	if (!placed)
		throw std::runtime_error("the axis guard doesn't fit this game");
}
```

## What our own hooks need

The interface comes from reading every `__declspec(naked)` function in the DLL. They leave the game's code in four ways:

| The hook | Then | For example |
|---|---|---|
| looks, or changes a register or an argument | runs the replaced instructions | `ReferenceBuilderHook`, `SongDatesMod`, `phraseScanDoneHook` |
| does the replaced instructions' work itself | goes on after them | `hook_changeSampleRate`, which sets EAX and the flags the next jump reads |
| answers for the whole function | returns to the function's caller | `controllerAxisBoundsHook`, `CalibrateStub`, `jsonFindByPathHook` |
| picks a branch or skips a loop | goes on at another address | `noteScanHook`, `PoolSongListHook` |

Not expressible: the seven hooks that leave a different number of values on the x87 stack than they found (in
`AnchorPassSpeedup`, `ChartPrepSpeedup`, `RiffRepeater` and `TrueTuning`), and the few that change the stack depth.
`CheckPlayerTwoMode` picks a branch too, but the bytes it replaces end in a short jump, which can't be moved. A plugin
would have to hook the instructions before them.

## The interface

The contract is [`RSModsHooks.h`](../../Plugin/include/RSModsHooks.h): a group of sites per game build, each with its
address, expected bytes and callback, and `place` and `remove`. Why it has this shape:

- **An interface of its own, not a function added to `rsmods.patch`.** The loader records interfaces, not functions
  (step 10). This way a host without hooks skips the plugin before loading it, and the Plugins page says why.
- **The callback belongs to the site of one build.** The two builds keep values in different registers; `SongDatesMod`
  already needs two stubs for the same hook.
- **Exits and `argumentBytes` are declared, not returned.** They are constants of the site. RSMods can check and relocate
  them once on `MainThread`, instead of on a game thread that can't report a bad one.
- **The SDK** adds `Hook<&Mod::Function>(this)` and `ctx.PlaceHooks`. A C++ exception in the function becomes
  `RSHookFailed`.

## How the host does it

**Placing.** The checks are those of `PatchGroups`: known build, inside the image, every byte as expected. Exits must
also be inside the image and outside the replaced bytes. `PatchGroups` and the hooks share one list of taken sites, so
either refuses what the other holds and names the holder. The jump goes in as a `PreparedPatchKind::Jump` with
`captureNativeEntry`, which already moves the replaced instructions into a gateway. It refuses a span with a relative
jump or call in it, other than a 5-byte one that comes first. All of a group's jumps are written before its first
callback is published, so none of a group that is refused has run.

**Reaching the stub.** The jump leads to an 11-byte thunk per site, `push <point>` and `jmp [stub]`. The jump goes
through a pointer, so the thunk's bytes don't depend on where it ends up. `MemUtil::AllocateCode` protects and flushes
the thunks the way it does gateways.

**The stub**, `PluginHookStub::Entry`, is the only new assembly. It pushes the flags and the general registers, saves
the x87 and SSE state, calls `Dispatch`, and leaves by the frame `Dispatch` returns, whose last field is the address
`ret` goes to.

All but one of our own stubs leave the x87 and SSE state out. Those run a handler we compiled at a site we
read. Here both are unknown, and the game keeps values on the x87 stack across some sites.

**`Framework::RunHook`**, which `Dispatch` calls, copies the frame into an `RSHookRegisters`, calls the callback and
picks the address `ret` goes to: the gateway, the end of the span, an exit, or the caller. For `RSHookReturn` it moves
the 40-byte frame up by `4 + argumentBytes`, so the same `ret` also drops the arguments. This part is plain C++ and has
portable tests.

**Switching off.** A placed jump stays in the game until it exits. The callback and its `user` are published as one
atomic pointer. `remove` clears it, and the stub then runs the replaced instructions. Placing the same site again only
sets the callback, by any mod, as long as `expected` matches the bytes RSMods saved. So nothing is written to code the
game may be running each time a player flips a switch, and no gateway is ever freed. `rsmods.patch` restores its bytes;
a hook doesn't have to, since without a callback it changes nothing.

**A crash in a callback.** `Dispatch` runs it under SEH. On a fault, `RSHookFailed` or an exit the site doesn't have,
the callback is cleared, what the copy holds is ignored and the game continues as with `RSHookRun`. The mod faults on
its next tick, or when it is switched off before that, and the log names the hook. Anything the callback had already
written to the game's memory stays written.

## Limits

- **The first write can hit running code.** The game's threads aren't stopped, as for RSMods' own hooks. A thread that
  executes those bytes at that moment can crash. Placing in `onEnabled`, which normally runs once while the game is still
  loading, keeps it to one write per run. If a crash is ever traced to this, `RequireThreadExclusion` is the next thing to
  try; it isn't the default because the game tolerates it poorly while loading.
- **Not the first moments of a boot.** Mods are enabled on the first tick, at least 250 ms after RSMods starts.
- **The author checks that nothing jumps into the middle of the replaced bytes.** RSMods can't see that.
- **A hook that is switched off still holds its bytes** until the game exits, so an `rsmods.patch` there is refused.
- **One hook per site.** A second plugin is refused, and the log names the first. When two real plugins want the same
  site, either the host chains them, which changes nothing in the interface, or the site becomes an interface of its own
  as `rsmods.playback` did.
- **Floating-point registers are kept but not visible.** So a callback can't answer for a function that returns a float.
  A pointer to the saved state can be appended to `RSHookRegisters` when a plugin needs it.
- **`original` takes the arguments the way the function does.** One that wants them in unusual registers still needs a
  stub in the plugin. The game must not throw a C++ exception through a callback.
- **A callback that follows a bad pointer** is caught, but costs the mod its hooks. Reads through `rsmods.memory` fail instead.
- **Waiting in a callback is up to the site.** The stub holds no lock, but the game may. It is safe where the game's own code
  waits too, as in PortAudio's function that opens a stream.
- **Not at the calls the copy protection rewrote.** Those return past a filler byte, so they can't be moved into a gateway.
  Where RSMods needs one it replaces the whole call, as `GameSoundDevices.cpp` does.
- **Compiled plugins only.** A script can't be a callback: its engine would have to lock, or allocate, on a game thread.
- **Every call has a cost.** `PluginHookIsolated.CostOfACall` prints it. On an x86 PC, over three runs, a call took 88 to 96 ns
  against 1 ns for the bare function, and 72 to 120 ns with the hook's mod off, since the registers are saved either way.
  That is nothing at a few hundred calls a second and too much in an inner loop.

## Where it is

| Part | Files | Tests |
|---|---|---|
| Which sites are free and as expected, shared with `rsmods.patch` | `Framework/GameSites` | `HookGroupsTests`, `PatchGroupsTests` |
| Who holds which hook | `Framework/HookGroups` | `HookGroupsTests` |
| What happens at a hook, and the thunk | `Framework/HookPoint` | `HookPointTests` |
| The stub and the writer, Win32 | `PluginHookStub`, `PluginHookWriter` | `PluginHookTests` |
| The interface, the mod's lifecycle and the SDK | `Framework/PluginHost`, `RSModsSdk.hpp` | `PluginHostTests`, `PluginSdkTests` |

`PluginHookTests` calls hooked x86 code from a small assembly caller that compares every register, the flags, a full x87
stack, the SSE registers and the stack around the call. It covers each way out with 0, 4 and 20 argument bytes at all
four stack alignments, `original`, a callback that reaches its own hook, a crash, and hooks that come and go under
running threads. Four of RSMods' own hooks are ported there: the controller-axis guard (run and return), the output
sample rate (skip, with a register and flags), the note scan (exit), and the two-player check, which has to be refused
because its span ends in a short jump.

## Tried in the game

The first three ported hooks, as one plugin that isn't shipped, in Learn & Play on 2026-12-23. The controller-axis guard and
the anchor pass have no switch, so it needs an RSMods build that leaves those two out. Two songs loaded, the game closed
normally, and nothing was refused or faulted:
- **Note scan (run and exit):** 424 scans. The plugin answered 196 in the game's place, and its answer matched the game's in
  the 228 it compared.
- **Output sample rate (skip):** asked once, several seconds after the hook went in, so `onEnabled` was early enough.
- **Controller axes (run and return):** 29,592 updates, half of them for an axis the game has no room for.

The memory protection suites and `PluginHookIsolated` passed three times over on an x86 PC, including the cases that stop
threads.

## What is left

- **The same trial on the September 2022 build.** Its addresses and bytes were only compared with a dump of the game.
- **Switching a hook's mod off and on during a song.** Only the tests have done that.
- **A way for a plugin to name an interface it can't do without**, which step 10 left open, if this ships after v1. The SDK
  would then take it through `queryInterface`.
