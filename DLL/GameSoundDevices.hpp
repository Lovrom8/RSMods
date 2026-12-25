#pragma once

// Where the game gets its list of sound devices: PortAudio, which is part of the game and opens both its input and its
// output, creates an IMMDeviceEnumerator in one place. rsmods.devices lets a plugin hand the game another one there. Wwise
// creates one too, only to hear of device changes, and keeps it.
namespace GameSoundDevices {
	// MainThread. Takes over that call, on its first call; returns whether it is taken over.
	bool Install();
}
