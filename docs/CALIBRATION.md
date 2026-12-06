# Measured input calibration

Measured calibration supports September 2022 and Learn & Play (December 2024).
Enable `CalibrationModEnabled` to use it. It is off by default.

## Input level

- The game steers gain only for a known WASAPI input. ASIO and unknown inputs use
  manual gain. Set the level on your interface when the panel asks.
- Automatic gain starts from the stored gain, or 17% if no usable gain is stored.
- A pass needs 1.5 seconds inside the -26 to -17 dBFS detector window. Every input
  uses a 50 ms detector peak hold. Short dips drain progress slowly; clips pause it.
- Clips come from raw capture sample peaks before trim. The warning stays visible
  for two seconds. A clipped pass stores no trim.
- A clean pass can store a fixed trim from -12 to +6 dB. Makeup gain is limited by
  the loudest raw sample. Trim applies once per fresh Player 1 capture packet.

## Noise floor

- Each mute step waits for the level to stop falling for 250 ms, or for a one-second
  settle, then measures a full three-second window with at least 16 readings.
- Input above -60 dBFS restarts the window. After eight seconds the step may finish;
  if no valid window exists, the previous saved floor is kept.
- Steady noise uses `max(P95, P99) + 1 dB`. Jitter above 3 dB uses
  `min(P99, P95 + 2 dB)`. The selected offset is then applied.
- Player 2 has a separate panel and `CalibrationNoiseFloorOffsetDbP2` offset.

## Instruments and gate

The Path/Input panel stores calibrations by instrument and pickup position.
Changing between 3-way and 5-way switches preserves every calibration. A piezo has
one fixed position and its own saved key.

The gate closes at the noise-derived threshold. GUARD raises its opening threshold;
SENS can raise it further relative to the accepted level. DECAY holds it open after
the level falls. These controls remain owned by `CalibrationModEnabled`.

Learn & Play supports the measured flow, capture tap, gate and sustain hold.
Its instrument panel keeps the source's read-only instrument controls.

## Results

The screen closes one second after completion. The results popup shows the saved
floor, accepted level, trim, range and headroom for ten seconds. Turn off
`CalibrationShowResults` to hide it.

Every patch checks its expected game bytes. A mismatch leaves the affected feature
unavailable. Unknown executables receive no patches.
