#pragma once

#include "../Framework/GameMemoryDump.hpp"
#include "SongSessionReads.hpp"
#include "SongTuningReads.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Saving a read's memory from the running game, and running the same read against that memory in a test.
// Each read records the facts it was called with and what it returned. Replaying it with the same facts must
// give the same result; a layout constant that changed since the recording makes the read leave the recorded
// bytes, so the replay fails. Facts that come from Offsets are recorded, so a wrong Offsets value is not caught.
namespace RecordedReads {
	using Framework::GameAddress;
	using Framework::GameMemory;
	using Framework::GameMemoryDump;

	// The kinds of read that can be recorded, in the order of kKinds at the end of this file.
	enum class Kind {
		ChartTuning,
		TunerTuning,
		TrueTuning,
	};

	// Each kind's "state" fact, which is also its file name.
	inline constexpr std::string_view kChartTuning = "chart-tuning";
	inline constexpr std::string_view kTunerTuning = "tuner-tuning";
	inline constexpr std::string_view kTrueTuning = "true-tuning";

	namespace Detail {
		inline std::string Hex(GameAddress value) {
			char buffer[16]{};
			std::snprintf(buffer, sizeof(buffer), "%08X", value);
			return buffer;
		}

		inline std::string HexList(std::span<const GameAddress> values) {
			std::string text;
			for (const GameAddress value : values)
				text += (text.empty() ? "" : " ") + Hex(value);
			return text;
		}

		// Strings as signed semitones, the way the log prints a tuning: "-2 0 0 0 0 0".
		inline std::string Strings(const SongTuningReads::StringTunings& strings) {
			std::string text;
			for (const uint8_t string : strings)
				text += (text.empty() ? "" : " ") + std::to_string(static_cast<signed char>(string));
			return text;
		}

		// Space-separated numbers in base, or nullopt if any word isn't one.
		template <typename T>
		std::optional<std::vector<T>> Numbers(std::string_view text, int base) {
			std::vector<T> numbers;
			while (!text.empty()) {
				const size_t start = text.find_first_not_of(' ');
				if (start == std::string_view::npos)
					break;

				text.remove_prefix(start);
				T value{};
				const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value, base);
				const bool endsAtSpace = end == text.data() + text.size() || *end == ' ';
				if (error != std::errc{} || !endsAtSpace)
					return std::nullopt;

				numbers.push_back(value);
				text.remove_prefix(static_cast<size_t>(end - text.data()));
			}

			return numbers;
		}

		inline std::optional<std::vector<GameAddress>> Addresses(const GameMemoryDump& dump, std::string_view key) {
			const auto text = dump.Fact(key);
			return text ? Numbers<GameAddress>(*text, 16) : std::nullopt;
		}

		inline std::optional<GameAddress> Address(const GameMemoryDump& dump, std::string_view key) {
			const auto addresses = Addresses(dump, key);
			if (!addresses || addresses->size() != 1)
				return std::nullopt;

			return addresses->front();
		}

		template <size_t N>
		std::optional<std::array<GameAddress, N>> AddressArray(const GameMemoryDump& dump, std::string_view key) {
			const auto addresses = Addresses(dump, key);
			if (!addresses || addresses->size() != N)
				return std::nullopt;

			std::array<GameAddress, N> result{};
			std::copy(addresses->begin(), addresses->end(), result.begin());
			return result;
		}

		inline GameMemoryDump Started(std::string_view state) {
			GameMemoryDump dump;
			dump.SetFact("state", std::string(state));
			return dump;
		}
	}

	// Each Record function reads through source and returns the dump when the read succeeded, nullopt otherwise.

	inline std::optional<GameMemoryDump> RecordChartTuning(const GameMemory& source,
		const SongSessionReads::SessionLayout& layout, unsigned playerIndex) {
		GameMemoryDump dump = Detail::Started(kChartTuning);
		const Framework::RecordingGameMemory memory(source, dump);
		const GameAddress chart = SongSessionReads::Chart(memory, layout, playerIndex);
		const auto strings = SongTuningReads::ReadChartTuning(memory, chart);
		if (!strings)
			return std::nullopt;

		dump.SetFact("root", Detail::Hex(layout.root));
		dump.SetFact("split-screen-types", Detail::HexList(layout.splitScreenTypes));
		dump.SetFact("song-player-types", Detail::HexList(layout.songPlayerTypes));
		dump.SetFact("player", std::to_string(playerIndex));
		dump.SetFact("result", Detail::Strings(*strings));
		return dump;
	}

	inline std::optional<GameMemoryDump> RecordTunerTuning(const GameMemory& source, GameAddress tuner,
		GameAddress vtable) {
		GameMemoryDump dump = Detail::Started(kTunerTuning);
		const auto read = SongTuningReads::ReadTunerTuning(Framework::RecordingGameMemory(source, dump), tuner, vtable);
		if (read.status != SongTuningReads::TunerRead::Status::Read)
			return std::nullopt;

		dump.SetFact("tuner", Detail::Hex(tuner));
		dump.SetFact("vtable", Detail::Hex(vtable));
		dump.SetFact("result", Detail::Strings(read.strings));
		return dump;
	}

	inline std::optional<GameMemoryDump> RecordTrueTuning(const GameMemory& source, GameAddress chainBase,
		std::span<const unsigned int> offsets) {
		GameMemoryDump dump = Detail::Started(kTrueTuning);
		const auto hertz = SongTuningReads::ReadTrueTuning(Framework::RecordingGameMemory(source, dump), chainBase, offsets);
		if (!hertz)
			return std::nullopt;

		const std::vector<GameAddress> chain(offsets.begin(), offsets.end());
		dump.SetFact("chain-base", Detail::Hex(chainBase));
		dump.SetFact("chain", Detail::HexList(chain));
		dump.SetFact("result", std::to_string(*hertz));
		return dump;
	}

	// Each Replay function runs the recorded read on the dump and returns what the read gave now, or nullopt
	// when the dump lacks a fact the read needs.

	inline std::optional<std::string> ReplayChartTuning(const GameMemoryDump& dump) {
		SongSessionReads::SessionLayout layout;
		const auto root = Detail::Address(dump, "root");
		const auto splitScreenTypes = Detail::AddressArray<4>(dump, "split-screen-types");
		const auto songPlayerTypes = Detail::AddressArray<4>(dump, "song-player-types");
		const auto player = Detail::Address(dump, "player");
		if (!root || !splitScreenTypes || !songPlayerTypes || !player)
			return std::nullopt;

		layout.root = *root;
		layout.splitScreenTypes = *splitScreenTypes;
		layout.songPlayerTypes = *songPlayerTypes;
		const GameAddress chart = SongSessionReads::Chart(dump, layout, *player);
		const auto strings = SongTuningReads::ReadChartTuning(dump, chart);
		return strings ? Detail::Strings(*strings) : "unreadable";
	}

	inline std::optional<std::string> ReplayTunerTuning(const GameMemoryDump& dump) {
		const auto tuner = Detail::Address(dump, "tuner");
		const auto vtable = Detail::Address(dump, "vtable");
		if (!tuner || !vtable)
			return std::nullopt;

		const auto read = SongTuningReads::ReadTunerTuning(dump, *tuner, *vtable);
		return read.status == SongTuningReads::TunerRead::Status::Read ? Detail::Strings(read.strings) : "unreadable";
	}

	inline std::optional<std::string> ReplayTrueTuning(const GameMemoryDump& dump) {
		const auto chainBase = Detail::Address(dump, "chain-base");
		const auto chain = Detail::Addresses(dump, "chain");
		if (!chainBase || !chain)
			return std::nullopt;

		const std::vector<unsigned int> offsets(chain->begin(), chain->end());
		const auto hertz = SongTuningReads::ReadTrueTuning(dump, *chainBase, offsets);
		return hertz ? std::to_string(*hertz) : "unreadable";
	}

	struct RecordedKind {
		Kind kind;
		std::string_view state;
		std::optional<std::string> (*replay)(const GameMemoryDump& dump);
	};

	// Every kind of recorded read, indexed by Kind. A new kind is a value in Kind, a row here and its Record
	// and Replay functions.
	inline constexpr std::array<RecordedKind, 3> kKinds{ {
		{ Kind::ChartTuning, kChartTuning, ReplayChartTuning },
		{ Kind::TunerTuning, kTunerTuning, ReplayTunerTuning },
		{ Kind::TrueTuning, kTrueTuning, ReplayTrueTuning },
	} };

	namespace Detail {
		constexpr bool RowsInKindOrder() {
			for (size_t i = 0; i < kKinds.size(); ++i) {
				if (static_cast<size_t>(kKinds[i].kind) != i)
					return false;
			}

			return true;
		}
	}

	static_assert(Detail::RowsInKindOrder(), "kKinds must list each Kind at its own index");

	inline const RecordedKind& Describe(Kind kind) {
		return kKinds[static_cast<size_t>(kind)];
	}

	// The read the dump's "state" fact names, run on the dump; nullopt for an unknown state or a missing fact.
	inline std::optional<std::string> Replay(const GameMemoryDump& dump) {
		const auto state = dump.Fact("state");
		for (const RecordedKind& recorded : kKinds) {
			if (state == recorded.state)
				return recorded.replay(dump);
		}

		return std::nullopt;
	}
}
