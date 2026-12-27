#pragma once

#include <atomic>
#include <stop_token>

#include "../MidiPedal.h"
#include <mmeapi.h>

namespace Midi {
	constexpr char kUnusedMidiSelector = static_cast<char>(-1);

	struct Player {
		MidiPedal pedal;
		int output = -1;
		std::string outputName;
		int tuningOffset = 0;
		bool chordsMode = false;
		int lastCC = 0;
		int lastPC = 666;
		int lastDropPC = 0;
		bool tuned = false;
		// The shift in semitones the last auto-tune asked the pedal for; meaningful while tuned.
		int appliedShift = 0;
		bool sendFailed = false;

		std::map<char, char> semiToneMap;
		std::map<int, char> trueTuningMap;
		unsigned char sendSemitoneCommand = 0;
		unsigned char sendTrueTuningCommand = 0;
		unsigned char sendTrueTuningChannel = 0;
		unsigned char semiToneShutoffTrigger = 0;
		unsigned char trueTuningShutoffTrigger = 0;
		unsigned char trueTuningBank = 1;
		bool sentTrueTuningInThisSong = false;
		bool sentSemitoneInThisSong = false;
	};

	struct Setup {
		std::string output;
		std::string input;
		bool chords = false;
		int pedal = 0;
		int channel = 0;
		std::string semitoneSettings;
		std::string semitoneTriggers;
		std::string referenceSettings;
		std::string referenceTriggers;

		bool operator==(const Setup&) const = default;
	};

	void ScanDevices();
	void Configure(Player& player, const Setup& setup, bool legacy);
	bool OutputsOverlap(const Player& first, const Player& second);
	int FindInput(std::string_view name, bool legacy);
	bool AutomateTuning(Player& player, unsigned seat, bool multiplayer);
	bool TryTuningInTuner(Player& player, unsigned seat, bool multiplayer);
	void RevertAutomatedTuning(Player& player);
	bool SendProgramChange(Player& player, char programChange, char channel = kUnusedMidiSelector);
	bool SendControlChange(Player& player, char value, char controller = kUnusedMidiSelector, char channel = kUnusedMidiSelector);
	std::string GetTuningOffsetName(int offset);
	void ListenToMidiIn(std::stop_token stop, int port);
	// Logs the queued input. With controlSpeed on, a control change also sets the song speed.
	void ProcessMidiInputEvents(bool controlSpeed);
	void ClearMidiInputEvents();

	extern std::vector<MIDIOUTCAPSA> midiOutDevices;
	// Latches once we auto-tune in the single-player tuner.
	inline bool appliedTunerAutoTune = false;

	// Player 1's pedal shift while an auto-tune holds one, for the calibration panel's tuning readout. MidiMod
	// publishes it every tick; kNoPedalShift when no pedal holds a shift.
	inline constexpr int kNoPedalShift = 1000;
	inline std::atomic<int> playerOnePedalShift{ kNoPedalShift };
	// Whether that pedal also follows the song's reference pitch.
	inline std::atomic<bool> playerOnePedalFollowsReference{ false };

	enum MidiCommands {
		NoteOff		= 0x80,
		NoteOn		= 0x90,
		AfterTouch	= 0xA0,
		CC			= 0xB0,
		PC			= 0xC0,
		Pressure	= 0xD0,
		PitchBend	= 0xE0,
		// System commands start at 0xF0
	};

	constexpr char AsMidiByte(int value) noexcept {
		return static_cast<char>(value);
	};

	bool CanSendShift(const Player& player, int shift);


};

// Midi Specifications
inline unsigned char programChangeStatus = 192, controlChangeStatus = 176, noteOnStatus = 144, noteOffStatus = 128;