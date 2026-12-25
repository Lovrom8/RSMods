#pragma once

#include <cstdlib>

#include <chrono>
#include <optional>
#include <thread>

#include "../Framework/Framework.hpp"
#include "../GameState.hpp"
#include "Midi.hpp"
#include "MidiRouting.hpp"

namespace MidiTuning {
	// A pitch pedal cannot undo a manual drop on just one string.
	inline bool UniformChange(const int* previous, const int* current, bool bass) {
		if (!previous)
			return false;
		const int shift = current[0] - previous[0];
		for (int i = 1; i < (bass ? 4 : 6); ++i) {
			if (current[i] - previous[i] != shift)
				return false;
		}
		return true;
	}

	// Standard or drop tuning on strings 0..N-1 within the pedal's +/-12 semitone range.
	inline bool StandardOrDropInRange(const int* offsets, bool bass, int tuningOffset) {
		if (!offsets)
			return false;
		const int strings = bass ? 4 : 6;
		const int base = offsets[1];
		for (int i = 2; i < strings; ++i) {
			if (offsets[i] != base)
				return false;
		}
		if (offsets[0] != base && offsets[0] != base - 2)
			return false;
		return std::abs(base + tuningOffset) <= 12;
	}

	// The multiplayer options screen appears before a split-screen game exists.
	inline bool IsMultiplayerFlow(std::string_view menu, bool previous) {
		if (menu == "MP_Main" || menu == "MP_Options" || menu == "Split_Game")
			return true;
		if (Contains(menu, GameState::multiplayerTuners))
			return true;
		if (menu == "MainMenu" || menu == "LearnASong_Game" || Contains(menu, GameState::preSongTuners))
			return false;
		return previous;
	}

	inline bool DeferSongExit(std::string_view menu) {
		return menu == "SelectionListDialog";
	}

	inline bool AllowSongFallback(bool failedTunerRead) {
		return !failedTunerRead;
	}
}

// Drives the MIDI auto-tuning cluster: scans for MIDI devices, auto-tunes the pedal in the pre-song tuner and
// again once the song starts, and reverts the pedal when leaving a song. The Midi namespace helper does the
// real work; this mod owns the per-tick scheduling that used to live in ModManager's game loop.
class MidiMod : public Framework::IMod {
public:
	MOD_ID(MidiMod)

	bool IsEnabled(const Framework::ModContext& c) const override; // AutoTuneForSong

	// Reserves pedal tuning at the default priority 0. Another mod that retunes the guitar (DropPedal) claims the
	// same resource; when both are on, the higher priority runs and the other is suppressed.
	std::vector<std::string_view> ClaimsExclusive() const override;
	Framework::SettingDefs Settings() const override;

	void OnInitialize(Framework::ModContext& c) override;

	void OnEnabled(Framework::ModContext& c) override;
	void OnTick(Framework::ModContext& c) override;
	void OnDisabled(Framework::ModContext& c) override;
	void OnShutdown(Framework::ModContext& c) override;
	void OnSettingsChanged(Framework::ModContext& c) override;

private:
	using Clock = std::chrono::steady_clock;
	static constexpr std::chrono::milliseconds SongTuningSettleTime{ 1500 };
	static constexpr std::chrono::milliseconds TuningReadTime{ 2000 };

	struct TuneAttempt {
		std::optional<Clock::time_point> tunerUntil;
		std::optional<Clock::time_point> songAt;
		bool tunerFailed = false;
		bool songAttempted = false;
		bool manualRequested = false;
	};

	struct Seat {
		Midi::Setup setup;
		Midi::Player pedal;
		TuneAttempt attempt;
		MidiRouting::SongIdentity song;
		int inputPort = -1;
		bool showOffset = false;
		bool enabled = false;
		bool automatic = false;
	};

	struct InputListener {
		int port = -1;
		std::jthread thread;
	};

	std::array<Seat, 2> seats;
	std::array<InputListener, 2> inputs;
	bool active = false;
	bool multiplayer = false;
	bool sharedChannel = false;
	bool wasInTuner = false;
	bool nonstop = false;
	std::atomic<std::shared_ptr<const std::vector<MIDIOUTCAPSA>>> debugDevices;
	std::atomic<int> debugProgram{ -1 };
	std::atomic<int> debugControl{ -1 };

	bool MultiplayerHere() const;
	bool SeatAvailable(unsigned seat) const;
	void RefreshGate();
	void UpdateInputs();
	void StopMidiIn();
	void AutoTuneInTuner(Framework::ModContext& c, unsigned seat);
	void AutoTuneInSong(Framework::ModContext& c, unsigned seat);
	void FinishSong(Seat& seat);
	void PublishHud(Framework::ModContext& c);
	void SendDebugMessages();
	void DrawMenu();
};
