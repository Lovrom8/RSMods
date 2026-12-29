#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

#include "../MidiPedal.h"
#include <mmeapi.h>

namespace Midi {
	constexpr char kUnusedMidiSelector = static_cast<char>(-1);

	struct Player {
		MidiPedal pedal;
		int output = -1;
		int seat = -1;
		uint64_t attemptGeneration = 0;
		std::string outputName;
		int tuningOffset = 0;
		bool chordsMode = false;
		int lastCC = 0;
		int lastPC = 666;
		int lastDropPC = 0;
		bool tuned = false;
		bool sendFailed = false;
		bool revertFailedLogged = false;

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

	void RequestDeviceScan();
	uint64_t GetDeviceSnapshotGeneration();
	std::shared_ptr<const std::vector<MIDIOUTCAPSA>> GetOutputDevices();
	void Configure(Player& player, const Setup& setup, bool legacy);
	bool OutputsOverlap(const Player& first, const Player& second);
	int FindInput(std::string_view name, bool legacy);
	bool AutomateTuning(Player& player, unsigned seat, bool multiplayer);
	bool TryTuningInTuner(Player& player, unsigned seat, bool multiplayer);
	void RevertAutomatedTuning(Player& player);
	bool SendProgramChange(Player& player, char programChange, char channel = kUnusedMidiSelector);
	bool SendControlChange(Player& player, char value, char controller = kUnusedMidiSelector, char channel = kUnusedMidiSelector);
	std::string GetTuningOffsetName(int offset);
	void SetDesiredInputPorts(std::array<int, 2> ports);
	bool ConsumeOutputFailure(int seat, uint64_t attemptGeneration);
	void RetireFailedRevert(Player& player);
	bool HasPendingRevert(int seat);
	void CloseOutputs();
	void Shutdown();
	// Logs the queued input. With controlSpeed on, a control change also sets the song speed.
	void ProcessMidiInputEvents(bool controlSpeed);
	void ClearMidiInputEvents();

	// Latches once we auto-tune in the single-player tuner.
	inline bool appliedTunerAutoTune = false;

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