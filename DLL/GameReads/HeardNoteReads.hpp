#pragma once

#include "../Framework/GameMemory.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

// What the game's note detection hears from a player: the note that sounds, and when a string was last picked.
namespace HeardNoteReads {
	using Framework::GameAddress;
	using Framework::GameMemory;

	inline constexpr unsigned kPlayers = 2;

	// The game's pitch manager holds a pointer to each player's guitar from here on.
	inline constexpr GameAddress kGuitars = 0x10;

	// In a guitar: its detector, and the object the game's own scripts listen through, which starts with its clock.
	inline constexpr GameAddress kDetector = 0x04;
	inline constexpr GameAddress kListener = 0x08;
	inline constexpr GameAddress kClockSeconds = 0x30;

	// In a detector.
	inline constexpr GameAddress kLatestReading = 0x5E8;
	inline constexpr GameAddress kCertainty = 0xD38;
	inline constexpr GameAddress kHistory = 0xDB8;
	inline constexpr GameAddress kVolume = 0xDD8;
	inline constexpr GameAddress kInstrument = 0x11EC;

	// In a reading, which is what the detector made of one moment.
	inline constexpr GameAddress kReadingSize = 0x7D0;
	inline constexpr GameAddress kBassNote = 0x0C;
	inline constexpr GameAddress kGuitarNote = 0x14;
	inline constexpr GameAddress kReadingSeconds = 0x730;
	inline constexpr GameAddress kReadingPicked = 0x7B5;

	// The game takes a note only from here on, in dB and percent.
	inline constexpr float kQuietestVolume = -55.0f;
	inline constexpr float kLeastCertainty = 50.0f;

	// How far back a pick is looked for, in seconds.
	inline constexpr double kLookBack = 0.5;
	// Picks closer together than this are one, in seconds.
	inline constexpr double kOnePick = 0.08;

	// The detector's readings, in a ring.
	struct History {
		GameAddress readings = 0;
		std::int32_t newest = 0;
		std::int32_t capacity = 0;
		std::uint32_t unknown0C = 0;
		std::int32_t count = 0;

		bool IsPlausible() const {
			constexpr std::int32_t kMostReadings = 4096;
			const bool sized = capacity > 0 && capacity <= kMostReadings && count >= 0 && count <= capacity;
			return readings >= Framework::kLowestGameObject && sized && newest >= 0 && newest < capacity;
		}

		// The newest reading is 0 back.
		GameAddress Reading(std::int32_t back) const {
			const std::int32_t index = (newest - back + capacity) % capacity;
			return readings + static_cast<GameAddress>(index) * kReadingSize;
		}
	};
	static_assert(offsetof(History, count) == 0x10);

	struct Hearing {
		// The MIDI note that sounds, or -1.
		int note = -1;
		// Both on the detector's own clock, in seconds.
		double now = 0.0;
		std::optional<double> pickedAt;
	};

	// `manager` is where the game keeps the pointer to its pitch manager.
	inline std::optional<GameAddress> GuitarOf(const GameMemory& memory, GameAddress manager, unsigned player) {
		if (player >= kPlayers)
			return std::nullopt;

		const auto guitars = memory.ReadPointer(manager, 0);
		return guitars ? memory.ReadPointer(*guitars, kGuitars + 4 * player) : std::nullopt;
	}

	// The object that detects `player`'s notes. Nullopt while there is none.
	inline std::optional<GameAddress> DetectorOf(const GameMemory& memory, GameAddress manager, unsigned player) {
		const auto guitar = GuitarOf(memory, manager, player);
		return guitar ? memory.ReadPointer(*guitar, kDetector) : std::nullopt;
	}

	// What a player is heard with.
	struct Ears {
		GameAddress detector = 0;
		History history;
		// The detector's own clock, in seconds.
		double now = 0.0;
	};

	// Nullopt while the game isn't listening to `player`, 0 or 1.
	inline std::optional<Ears> EarsOf(const GameMemory& memory, GameAddress manager, unsigned player) {
		const auto guitar = GuitarOf(memory, manager, player);
		const auto detector = guitar ? memory.ReadPointer(*guitar, kDetector) : std::nullopt;
		const auto listener = guitar ? memory.ReadPointer(*guitar, kListener) : std::nullopt;
		const auto clock = listener ? memory.ReadPointer(*listener, 0) : std::nullopt;
		if (!detector || !clock)
			return std::nullopt;

		const auto now = memory.Read<double>(*clock + kClockSeconds);
		const auto history = memory.Read<History>(*detector + kHistory);
		if (!now || !std::isfinite(*now) || !history || !history->IsPlausible())
			return std::nullopt;

		return Ears{ *detector, *history, *now };
	}

	// Where a reading has its note, which depends on the instrument the detector listens for.
	inline std::optional<GameAddress> NotePlace(const GameMemory& memory, GameAddress detector) {
		constexpr std::int32_t kGuitar = 1;
		constexpr std::int32_t kBass = 2;

		const auto instrument = memory.Read<std::int32_t>(detector + kInstrument);
		if (instrument == kGuitar)
			return kGuitarNote;
		if (instrument == kBass)
			return kBassNote;

		return std::nullopt;
	}

	// The note in the newest reading, however unsure the detector is of it; -1 for none. Nullopt while there is no
	// detector.
	inline std::optional<int> ReadLatestNote(const GameMemory& memory, GameAddress manager, unsigned player) {
		const auto detector = DetectorOf(memory, manager, player);
		const auto place = detector ? NotePlace(memory, *detector) : std::nullopt;
		return place ? memory.Read<std::int32_t>(*detector + kLatestReading + *place) : std::nullopt;
	}

	// The note as the game would take it: loud and certain enough, and the same in two readings in a row.
	inline int ReadSureNote(const GameMemory& memory, GameAddress detector, const History& history) {
		const auto volume = memory.Read<float>(detector + kVolume);
		const auto certainty = memory.Read<float>(detector + kCertainty);
		const auto place = NotePlace(memory, detector);
		const bool heard = volume && certainty && *volume >= kQuietestVolume && *certainty >= kLeastCertainty;
		if (!heard || !place || history.count < 2)
			return -1;

		const auto newest = memory.Read<std::int32_t>(history.Reading(0) + *place);
		const auto previous = memory.Read<std::int32_t>(history.Reading(1) + *place);
		const bool steady = newest && previous && *newest == *previous;
		return steady && *newest >= 0 && *newest < 128 ? *newest : -1;
	}

	// Leaves out the two newest readings, as the game does: the note that rang before may still be in them.
	inline std::optional<double> ReadLastPick(const GameMemory& memory, const History& history, double now) {
		constexpr std::int32_t kMostReadings = 256;
		const std::int32_t end = (std::min)(history.count, kMostReadings);
		for (std::int32_t back = 2; back < end; ++back) {
			const GameAddress reading = history.Reading(back);
			const auto seconds = memory.Read<double>(reading + kReadingSeconds);
			if (!seconds || !(*seconds >= now - kLookBack))
				return std::nullopt;

			const auto picked = memory.Read<std::uint8_t>(reading + kReadingPicked);
			if (picked && *picked != 0)
				return seconds;
		}

		return std::nullopt;
	}

	// Nullopt while the game isn't listening to `player`, 0 or 1.
	inline std::optional<Hearing> Read(const GameMemory& memory, GameAddress manager, unsigned player) {
		const auto ears = EarsOf(memory, manager, player);
		if (!ears)
			return std::nullopt;

		return Hearing{ ReadSureNote(memory, ears->detector, ears->history), ears->now,
			ReadLastPick(memory, ears->history, ears->now) };
	}

	struct HeardNote {
		int note = -1;
		// Another number for every pick, 0 before the first.
		std::uint32_t pick = 0;
		// Seconds since that pick.
		float pickedAgo = 0.0f;
	};

	// Listens to one player and tells the picks apart, so the same note played twice counts as two.
	class Listener {
	public:
		std::optional<HeardNote> Listen(const GameMemory& memory, GameAddress manager, unsigned player) {
			const auto hearing = Read(memory, manager, player);
			if (!hearing)
				return std::nullopt;

			// The clock starts again with a new detector.
			if (hearing->now < pickedAt_)
				pickedAt_ = hearing->now - kLookBack - kOnePick;

			const bool isNew = hearing->pickedAt && *hearing->pickedAt - pickedAt_ >= kOnePick;
			if (isNew) {
				pickedAt_ = *hearing->pickedAt;
				++picks_;
			}

			const float ago = picks_ == 0 ? 0.0f : static_cast<float>(hearing->now - pickedAt_);
			return HeardNote{ hearing->note, picks_, ago };
		}

	private:
		double pickedAt_ = -std::numeric_limits<double>::infinity();
		std::uint32_t picks_ = 0;
	};
}
