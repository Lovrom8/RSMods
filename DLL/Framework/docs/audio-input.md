# Audio input chain (`AudioInput`)

Lets mods edit the guitar signal before the game's pitch detection sees it, without each one hooking the
audio driver. Built for DropPedal and similar audio mods (`droppedal-port.md`, "ASIO input tap").

## Two roles

- **Processors** (any mod): implement `Framework::IInputProcessor` and add it from `OnInitialize`:

  ```cpp
  void MyMod::OnInitialize(ModContext& c) {
      c.Audio().AddInputProcessor(shifter, /*order*/ 0);   // shifter is a member
  }
  ```

- **The tap** (one mod that reads the audio input): feeds the chain, one call set per capture stream. RSMods brings its own,
  below, so most mods never need this side.

  ```cpp
  // Stream `input` opened or changed format:
  const uint32_t latency = Framework::AudioInput().PrepareTap(input, { sampleRate, channels, maxFrames });
  // That stream's audio thread, with the buffer as planar float:
  if (Framework::AudioInput().ProcessTap(input, channelPointers, frames))
      ConvertBack(...);   // otherwise the captured buffer is untouched
  // Stream closed:
  Framework::AudioInput().ReleaseTap(input);
  ```

## RSMods' own tap

`GuitarInputMod` hooks one function of the game: the callback PortAudio hands each capture packet to. Every packet passes
it once, before anything else in the game sees it, whichever audio system delivered it.

- **The game's input object comes with each packet.** It says whose guitar it is and in what format, so nothing has to be
  matched up or converted: the game asks PortAudio for mono float. A microphone, or any other format, is left alone.
- **The game gets a changed packet as a copy.** The packet itself may lie in the audio driver's memory.
- **Nothing is hooked until a processor is added,** so a game without such a mod runs as it always did.
- **`Framework::GuitarFeed` opens and closes the streams.** MainThread prepares an input once packets arrive, so up to a
  quarter of a second passes unprocessed. It closes the input when none came for two seconds.
- **A processor that crashes costs its own mod, not the game or the other processors.** See below.

The input trim of Measured Input Calibration comes later, in Wwise's source, so it measures the changed signal.

A mod that knows its input better, such as one that reads an ASIO driver itself, claims `"audio-input-tap"`. RSMods' tap
holds the same claim at the lowest priority, so it makes way for any other, and two never run together.

## Buffers

Planar float in [-1, 1], up to `kMaxInputChannels` (8) channels, as ASIO delivers them. A buffer longer
than `maxFrames` is split before it reaches the processors.

## Streams

Up to `kMaxAudioInputs` (2) capture streams, each with its own format, latency, audio thread and live
state. The tap picks the index; for Rocksmith's capture streams it's the player (0 = player 1, 1 = player 2
in multiplayer, each mono). Processors register once and get the index on every call, so a processor that
keeps state (a pitch shifter, a delay line) keeps one per input. Player 1 and player 2 can be in different
tunings, so state isn't shared between them.

`Prepare` for one input can run while `Process` for another is running on its own thread: never touch
another input's state from `Prepare`.

The first `PrepareTap` opens a stream and fixes its latency, which Rocksmith calibrates against. Later
`PrepareTap` calls (a format change) keep it; `ReleaseTap` closes the stream. For a tap, a driver reset or
a reconnected device is close then open; a buffer size change on a running stream is `PrepareTap` alone.

## Rules

- **The chain is fixed at the first `PrepareTap` on any input.** After that, the audio threads walk a fixed
  array with no locks or refcounts. A processor added later is logged and ignored. Add processors from
  `OnInitialize`, which runs long before any stream opens.
- **Latency is fixed while a stream is open.** `GetLatencyFrames(input)` must return the same value whether
  the processor is active or not. A processor that fails `Prepare` or changes its latency on an open stream
  is bypassed by a delay of its original latency. One that fails when the stream opens adds nothing.
- **Processors never leave.** When the owner isn't `Active` (disabled, suppressed, faulted, shut down),
  `Process` still runs with `active = false`: pass the audio through with the same delay. The framework
  sets the flag from the registry's state, so mods don't track it.
- **`Process` runs on the audio thread:** no allocating, locking, logging, blocking or throwing. It returns whether it
  changed the buffer. A processor that has to report a failure overrides `TryProcess` and returns `nullopt`.
- **`Prepare` runs off that input's audio thread**, on each `PrepareTap`. Allocate there.
- **Order:** lower `order` runs first, ties go by owner Id. Same order on every input.
- `c.Audio().InputTapLive()` tells a mod whether the tap is running on any input, `InputTapLive(input)` on
  one, e.g. to fall back to another engine.

## Aborted processors

A processor whose output has NaN or infinity (zeroed on the spot), or that overloads the audio thread (more
than half the buffer's duration, three buffers in a row or 8 of the last 64), is aborted on that input and
bypassed by a delay of its latency. MainThread faults its owner from `TakeFaults`, like a render-thread
fault. It runs again from its input's next `PrepareTap`.

A processor that crashes is caught as it does. What it had written to that one buffer stays in it, and the processor
isn't called again, on any input, until its mod adds it again. One that reports a failure is treated the same; the plugin
SDK does so for a processor that throws. A processor that hangs still takes the audio thread with it, and an exception out
of a function the author marked `noexcept` still ends the game.

## Threads

| Call | Thread |
|---|---|
| `AddInputProcessor`, `PublishActive`, `TakeFaults`, registry state changes | MainThread |
| `PrepareTap(i)`, `ReleaseTap(i)`, `Prepare(i)` | any thread, except from inside `ProcessTap(i)` |
| `ProcessTap(i)`, `Process(i)` | input `i`'s audio thread |

`PrepareTap` and `ReleaseTap` stop new `ProcessTap` calls on that input and wait for one in flight to
return, so they need no quiet window from the driver. Each input has its own lock for this; MainThread's
calls never wait on audio.

## Tests

`Tests/UnitTests/Cases/AudioInputTests.cpp`: order, the fixed chain, latency totals, inactive pass-through, removal
before and after the chain is fixed, a failed `Prepare`, release and re-prepare, independent inputs,
out-of-range indices, waiting for an in-flight buffer, the latency hold, aborts, split buffers, refused
formats and the change flag. `Tests/UnitTests/Cases/StateMachineTests.cpp` checks that an abort faults the mod.
