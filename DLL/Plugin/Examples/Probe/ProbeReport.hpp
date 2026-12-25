#pragma once

#include <array>
#include <cstddef>
#include <mutex>
#include <string>
#include <string_view>

// What the probe has found out so far. Filled in from MainThread and the render thread, read by both.
namespace Probe {
	enum class Check {
		Settings,
		SettingSave,
		Folder,
		MainMenu,
		Key,
		Game,
		Threads,
		Patch,
		Hook,
		Memory,
		Features,
		Shared,
		Draw,
		Devices,
		ImGui,
		Texture,
		Typing,
		Song,
		Music,
		Mix,
		SongTime,
		PointerChain,
		Chart,
		Shown,
		Notes,
		Objects,
		Fade,
		Pause,
		Seek,
		Detection,
		HeardNote,
		Chord,
		GuitarInput,
		AudioCrash,
		SawObjects,
		SawFade,
		SawPause,
		HeardQuiet,
		Count
	};

	inline constexpr std::size_t kCheckCount = static_cast<std::size_t>(Check::Count);

	enum class State { Waiting, Passed, Failed, Skipped };

	struct CheckInfo {
		std::string_view name;
		// What the player does to get it checked.
		std::string_view how;
	};

	// In Check's order.
	inline constexpr std::array<CheckInfo, kCheckCount> kChecks{ {
		{ "settings: read", "by itself" },
		{ "settings: save", "by itself" },
		{ "mods: folder", "by itself" },
		{ "mods: main menu", "by itself" },
		{ "commands: key", "press the probe's key" },
		{ "game: state and build", "by itself" },
		{ "threads: refused off MainThread", "by itself" },
		{ "patch: apply and revert", "by itself" },
		{ "hooks: callback", "open a menu" },
		{ "memory: read", "by itself" },
		{ "features: hold and release", "by itself" },
		{ "shared: publish and read", "by itself" },
		{ "draw: see and repeat a draw", "by itself" },
		{ "devices: asked by the game", "by itself, by the main menu" },
		{ "imgui: overlay", "by itself" },
		{ "imgui: texture", "by itself" },
		{ "imgui: typing", "type into the text field" },
		{ "game: song", "play a song in Learn a Song" },
		{ "playback: music", "play a song" },
		{ "playback: mix", "by itself" },
		{ "playback: song time", "play a song in Learn a Song" },
		{ "memory: pointer chain", "play a song in Learn a Song" },
		{ "chart: read", "play a song in Learn a Song" },
		{ "chart: what the player is shown", "play a song for 40 notes with a guitar connected" },
		{ "notes: judged", "play a song with a guitar connected" },
		{ "objects: list and change", "play a song in Learn a Song" },
		{ "screen: fade", "play a song in Learn a Song" },
		{ "playback: pause", "play a song in Learn a Song" },
		{ "playback: seek", "play a song in Learn a Song" },
		{ "detection: shift", "play a song in Learn a Song with a guitar connected" },
		{ "detection: heard note", "play a few single notes with a guitar connected" },
		{ "detection: chord played", "hit ten chords of a song with a guitar connected" },
		{ "audio: guitar input", "by itself, with a guitar connected" },
		{ "audio: a crash costs one mod", "by itself" },
		{ "Did the fret numbers double in size?", "answer after the song" },
		{ "Did the picture fade to grey and back?", "answer after the song" },
		{ "Did the song stop for a second, then jump back?", "answer after the song" },
		{ "Did your guitar go quiet for three seconds?", "keep playing in the song, answer after it" },
	} };

	inline bool IsQuestion(Check check) {
		return check >= Check::SawObjects;
	}

	struct Result {
		State state = State::Waiting;
		std::string detail;
	};

	using Results = std::array<Result, kCheckCount>;

	class Report {
	public:
		// Any thread. The first answer stands: a later song doesn't overwrite what an earlier one showed.
		void Settle(Check check, State state, std::string detail = {}) {
			const std::scoped_lock lock(mutex_);
			Result& result = results_[static_cast<std::size_t>(check)];
			if (result.state != State::Waiting)
				return;

			result = { state, std::move(detail) };
			++settled_;
		}

		void Settle(Check check, bool passed, std::string detail = {}) {
			Settle(check, passed ? State::Passed : State::Failed, std::move(detail));
		}

		Results Snapshot() const {
			const std::scoped_lock lock(mutex_);
			return results_;
		}

		bool IsWaiting(Check check) const {
			const std::scoped_lock lock(mutex_);
			return results_[static_cast<std::size_t>(check)].state == State::Waiting;
		}

		std::size_t Settled() const {
			const std::scoped_lock lock(mutex_);
			return settled_;
		}

	private:
		mutable std::mutex mutex_;
		Results results_;
		std::size_t settled_ = 0;
	};

	inline std::string_view StateName(State state) {
		switch (state) {
		case State::Passed: return "pass";
		case State::Failed: return "FAIL";
		case State::Skipped: return "skipped";
		default: return "waiting";
		}
	}

	// One line per check, as the log and the report file show it.
	inline std::string Line(std::size_t index, const Result& result) {
		std::string line(StateName(result.state));
		line.append(": ").append(kChecks[index].name);
		if (result.state == State::Waiting)
			line.append(" (").append(kChecks[index].how).append(")");
		else if (!result.detail.empty())
			line.append(" (").append(result.detail).append(")");
		return line;
	}
}
