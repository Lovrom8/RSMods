#pragma once

#include "Framework/GamePhase.hpp"
#include "RSModsPlugin.h"

#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// A game for the plugin to run in. It loads the plugin through RSMods' real plugin host, decodes music, mixes it with a
// guitar the way Rocksmith does, and calls the mod's hooks between. Its clock is the sound it plays, so an hour of songs
// takes seconds.
class SimulatedGame {
public:
	static constexpr std::uint32_t kSampleRate = 48000;

	// A piece of music in the game's files.
	struct Track {
		double seconds = 0.0;
		// How loud the file is at a time in it, in LUFS. Lower than -90 is silence.
		std::function<double(double)> lufs;
		// What the game's mixer adds.
		double mixerDb = 0.0;
	};

	static Track Steady(double seconds, double lufs, double mixerDb = 0.0);

	static SimulatedGame& Get();

	// Starts the game with the plugin installed in `folder`. Settings are named without their prefix.
	void Boot(const std::filesystem::path& folder, const std::map<std::string, std::string>& settings = {});
	void Change(const std::string& setting, const std::string& value);
	void Shutdown();

	// Starts a track in a decoder of its own; returns which.
	std::uint32_t Play(const Track& track, double fromSeconds = 0.0);
	void Stop(std::uint32_t decoder);
	void Seek(std::uint32_t decoder, double seconds);

	void Run(double seconds);
	void Press(std::string_view key);

	// The loudness of the last `seconds` of the final mix.
	[[nodiscard]] double Heard(double seconds) const;

	// Its highest peak, where 1 is full scale.
	[[nodiscard]] double Peak(double seconds) const;

	// The largest change in level from one 50 ms stretch of the last `seconds` to the next, in dB.
	[[nodiscard]] double BiggestStep(double seconds) const;

	[[nodiscard]] std::string OnScreen() const;

	Framework::GamePhase phase = Framework::GamePhase::Menu;
	// The song whose preview played last, or the one that is playing.
	std::string songKey;
	double guitarLufs = -100.0;

	// The song decoder that PauseSong and RestartSong act on.
	std::uint32_t songDecoder = 0;
	bool paused = false;
	int restarts = 0;

	// Allocations made while the plugin's audio code ran.
	int audioAllocations = 0;

private:
	// The last `seconds` of the final mix, two samples to a frame.
	[[nodiscard]] std::span<const float> Last(double seconds) const;

	struct Decoder {
		std::uint32_t number = 0;
		Track track;
		std::uint32_t position = 0;
	};

	void Tick();
	void RenderBlock();
	void AddMusic(Decoder& decoder, std::vector<float>& mix);

	std::map<std::string, std::string> settings_;
	std::vector<Decoder> decoders_;
	std::uint32_t nextDecoder_ = 1;

	// Rendered blocks the audio device hasn't got to yet.
	std::deque<std::vector<float>> ring_;
	std::vector<float> heard_;
	double untilTick_ = 0.0;
	std::uint64_t frame_ = 0;
};
