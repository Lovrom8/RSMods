#pragma once

#include "Framework/GamePhase.hpp"
#include "Framework/ModRegistry.hpp"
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
	// What the music is decoded at, what the audio device takes, and in what buffers.
	struct Format {
		std::uint32_t musicRate = 48000;
		std::uint32_t musicFrames = 480;
		std::uint32_t deviceRate = 48000;
		std::uint32_t deviceFrames = 480;
		std::uint32_t deviceChannels = 2;
	};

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

	// Another audio device or other music from here on. Nothing may be playing.
	void Use(const Format& newFormat);

	void Run(double seconds);
	void Press(std::string_view key);

	// The loudness of the last `seconds` of the final mix.
	[[nodiscard]] double Heard(double seconds) const;

	// Its highest peak, where 1 is full scale.
	[[nodiscard]] double Peak(double seconds) const;

	// The largest change in level from one 50 ms stretch of the last `seconds` to the next, in dB.
	[[nodiscard]] double BiggestStep(double seconds) const;

	// The largest break in the music's waveform, where 1 is full scale: a gain that jumps by a tenth on music at full
	// scale gives up to 0.1. Only for a single tone, whose next sample follows from the two before it.
	[[nodiscard]] double Click(double seconds) const;

	[[nodiscard]] std::string OnScreen() const;

	[[nodiscard]] Framework::ModStatusKind Status() const;

	Framework::GamePhase phase = Framework::GamePhase::Menu;
	// The song whose preview played last, or the one that is playing.
	std::string songKey;
	double guitarLufs = -100.0;

	// Whether the game's playback can be hooked.
	bool playbackHooked = true;

	// The song decoder that PauseSong and RestartSong act on.
	std::uint32_t songDecoder = 0;
	bool paused = false;
	int restarts = 0;

	// Allocations made while the plugin's audio code ran.
	int audioAllocations = 0;

private:
	// The left channel of the last `seconds` of the final mix. The right one is the same.
	[[nodiscard]] std::span<const float> Last(double seconds) const;

	struct Decoder {
		std::uint32_t number = 0;
		Track track;
		std::uint32_t position = 0;

		// Decoded music the mixer hasn't got to, and how far into its first sample the mixer is.
		std::deque<float> decoded;
		double between = 0.0;
	};

	void Tick();
	void RenderBlock();
	[[nodiscard]] std::uint32_t Length(const Decoder& decoder) const;
	void Decode(Decoder& decoder);
	void AddMusic(Decoder& decoder, std::vector<float>& mix);
	void AddGuitar(std::vector<float>& mix);
	void PlayOldest();

	std::map<std::string, std::string> settings_;
	Format format_;
	std::vector<Decoder> decoders_;
	std::uint32_t nextDecoder_ = 1;

	// Rendered blocks the audio device hasn't got to yet, one channel of them.
	std::deque<std::vector<float>> ring_;
	std::vector<float> heard_;
	double untilTick_ = 0.0;
	std::uint64_t frame_ = 0;
};
