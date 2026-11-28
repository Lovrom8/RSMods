# Measured input calibration

Replaces the game's guesswork in the calibration screen with measurements, on the September 2022 build
and on Learn & Play (December 2024). On by default (`CalibrationModEnabled`).

## Input level

- Calibration starts from your stored gain, or from the game's default 17% when none is stored or the
  stored value sits at a limit.
- A pass is accepted once the level has stayed inside -25 to -20 dBFS for 1.5 seconds. Short dips only
  slow it down; clipping starts it over.
- With RS_ASIO the gain stays at 100% and your interface knob sets the level; the panel tells you to turn
  it up or down.
- A stored gain of 100% is left alone at startup unless `FixClampedInputGain` is turned on.

## Noise floor

- Measured while you mute the strings, from quiet input only. A reading above -88 dBFS is not a noise
  floor (a string still sounding, or an interface too noisy to play cleanly): the panel says NOT QUIET
  and the measurement starts over.
- The mute step waits until it has 1.5 seconds of quiet after a 1 second settle, and gives up after
  8 seconds. If it never gets quiet, nothing is saved and your previous floor is kept.
- The saved floor is the measured floor plus its jitter plus your offset. `CalibrationNoiseFloorOffsetDb`
  (-12 to +12 dB, default 0) can also be dragged on the calibration screen: lower it if sustains cut off
  early, raise it if noise gets through.
- In two-player calibration each player has their own panel and their own offset. Player 2's setting is
  `CalibrationNoiseFloorOffsetDbP2`.

## Flow

- The game's second "mute the strings" step is skipped, because the floor is already measured.
- The screen closes one second after the last pass instead of two.
- A results panel shows the saved input, gain and noise floor for 10 seconds.

Every patch checks the game code it changes first; if anything differs, calibration is left stock.
