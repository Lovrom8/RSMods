#pragma once

// RSMods.pickup-training.ini: the pickup model's training rows, per instrument and position, in a file of their own
// so that no amount of training can make RSMods.instruments.ini unreadable. Instruments are named by
// InstrumentPolicy::Instrument::id. Portable, no Windows headers.
//
//   pickupTraining=1
//   block=<instrument id>,<position>,<prompted|song>,<feature version>,<rows>,<next>,<songs>
//   row=<49 floats>
//
// A prompted block holds rows of notes the player was prompted to play on a confirmed position; a song block holds
// the session pool (PickupSessionProfile), with the slot its next row replaces and the songs it accepted.

#include "InstrumentPolicy.hpp"
#include "PickupPositionModel.hpp"
#include "PickupSessionProfile.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace PickupTrainingFile {
	using PickupPositionModel::FeatureVector;

	inline constexpr int kFileVersion = 1;
	// Enforced on save as on load. A fully trained five-way instrument with full song pools is about 200 KB.
	inline constexpr std::size_t kMaximumFileBytes = 4u * 1024u * 1024u;
	// 30-40 accepted prompted notes per position plus headroom.
	inline constexpr std::size_t kMaximumPromptedRows = 48;
	inline constexpr std::size_t kPositions = PickupPositionModel::kMaxPositions;

	struct PositionRows {
		std::vector<FeatureVector> prompted;
		std::vector<FeatureVector> song;
		std::size_t songNext = 0;
		std::size_t acceptedSongs = 0;
	};

	// Positions are physical (InstrumentPolicy::PhysicalPosition), not switch slots: the same pickup keeps its rows
	// when the instrument's switch type changes.
	struct InstrumentTraining {
		std::uint32_t instrument = 0;
		std::array<PositionRows, kPositions> positions{};
	};

	struct TrainingFile {
		std::vector<InstrumentTraining> instruments;
		// Blocks this build cannot load (another feature version, a damaged header or row, a repeat), byte for
		// byte and in file order; saving writes them back after the training it can read.
		std::vector<std::string> keptBlocks;
	};

	inline const InstrumentTraining* Find(const TrainingFile& file, std::uint32_t instrument) noexcept {
		const auto found = std::find_if(file.instruments.begin(), file.instruments.end(),
			[&](const InstrumentTraining& training) { return training.instrument == instrument; });
		return found == file.instruments.end() ? nullptr : &*found;
	}

	inline InstrumentTraining& FindOrAdd(TrainingFile& file, std::uint32_t instrument) {
		const auto found = std::find_if(file.instruments.begin(), file.instruments.end(),
			[&](const InstrumentTraining& training) { return training.instrument == instrument; });
		if (found != file.instruments.end())
			return *found;

		file.instruments.push_back({ instrument, {} });
		return file.instruments.back();
	}

	// The ids already in use, so new instruments start above them (InstrumentPolicy::AssignIds).
	inline std::uint32_t FirstFreeId(const TrainingFile& file) noexcept {
		std::uint32_t next = 1;
		for (const auto& training : file.instruments)
			next = (std::max)(next, training.instrument + 1);
		return next;
	}

	inline bool Finite(const FeatureVector& row) noexcept {
		return std::all_of(row.begin(), row.end(), [](float value) { return std::isfinite(value); });
	}

	// The player's prompted note on a confirmed physical position. False for a damaged row or a full position.
	inline bool AddPromptedRow(InstrumentTraining& training, std::size_t position, const FeatureVector& row) {
		if (position >= kPositions || !Finite(row) || training.positions[position].prompted.size() >= kMaximumPromptedRows)
			return false;

		training.positions[position].prompted.push_back(row);
		return true;
	}

	inline const PositionRows& AtSlot(const InstrumentTraining& training, InstrumentPolicy::SwitchType pickupSwitch,
		std::size_t slot) noexcept {
		return training.positions[InstrumentPolicy::PhysicalPosition(pickupSwitch, slot)];
	}

	// The fit's input for the instrument's current switch, labelled by switch slot as the panel and the calibration
	// slots are: prompted rows at full weight, pool rows at the pool's. Positions the switch cannot select are left out.
	inline std::vector<PickupPositionModel::Row> ModelRows(const InstrumentTraining& training,
		InstrumentPolicy::SwitchType pickupSwitch) {
		std::vector<PickupPositionModel::Row> rows;
		for (std::size_t slot = 0; slot < InstrumentPolicy::PositionCount(pickupSwitch); ++slot) {
			const auto& stored = AtSlot(training, pickupSwitch, slot);
			const auto label = static_cast<std::uint8_t>(slot);
			for (const auto& values : stored.prompted)
				rows.push_back({ values, label, 1.0f });
			for (const auto& values : stored.song)
				rows.push_back({ values, label, PickupSessionProfile::kPoolWeight });
		}

		return rows;
	}

	// The prompted rows alone, as PickupSessionProfile::AutoAvailable weighs them.
	inline std::vector<PickupPositionModel::Row> PromptedRows(const InstrumentTraining& training,
		InstrumentPolicy::SwitchType pickupSwitch) {
		std::vector<PickupPositionModel::Row> rows;
		for (std::size_t slot = 0; slot < InstrumentPolicy::PositionCount(pickupSwitch); ++slot) {
			for (const auto& values : AtSlot(training, pickupSwitch, slot).prompted)
				rows.push_back({ values, static_cast<std::uint8_t>(slot), 1.0f });
		}

		return rows;
	}

	// The session pool by switch position, as PickupSessionProfile works on it, and back.
	inline PickupSessionProfile::Pool SongPool(const InstrumentTraining& training, InstrumentPolicy::SwitchType pickupSwitch) {
		PickupSessionProfile::Pool pool{};
		for (std::size_t slot = 0; slot < InstrumentPolicy::PositionCount(pickupSwitch); ++slot) {
			const auto& stored = AtSlot(training, pickupSwitch, slot);
			pool.rows[slot] = stored.song;
			pool.next[slot] = stored.songNext;
			pool.acceptedSongs[slot] = stored.acceptedSongs;
		}

		return pool;
	}

	inline void StoreSongPool(InstrumentTraining& training, InstrumentPolicy::SwitchType pickupSwitch,
		const PickupSessionProfile::Pool& pool) {
		for (std::size_t slot = 0; slot < InstrumentPolicy::PositionCount(pickupSwitch); ++slot) {
			auto& stored = training.positions[InstrumentPolicy::PhysicalPosition(pickupSwitch, slot)];
			stored.song = pool.rows[slot];
			stored.songNext = pool.next[slot];
			stored.acceptedSongs = pool.acceptedSongs[slot];
		}
	}

	inline std::string EncodeRow(const FeatureVector& row) {
		std::string text;
		std::array<char, 32> buffer{};
		for (std::size_t f = 0; f < row.size(); ++f) {
			if (f > 0)
				text += ',';

			const auto written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), row[f]);
			text.append(buffer.data(), written.ptr);
		}

		return text;
	}

	inline bool DecodeRow(std::string_view text, FeatureVector& row) {
		// Older Apple libc++ lacks floating-point from_chars. Training files always use a decimal point.
		std::istringstream input{ std::string(text) };
		input.imbue(std::locale::classic());
		input >> std::noskipws;
		for (std::size_t f = 0; f < row.size(); ++f) {
			if (f > 0 && input.get() != ',')
				return false;

			if (input.peek() == '+' || !(input >> row[f]) || !std::isfinite(row[f]))
				return false;
		}

		return input.peek() == std::char_traits<char>::eof();
	}

	enum class Source : std::uint8_t { Prompted, Song };

	struct BlockHeader {
		std::uint32_t instrument = 0;
		std::size_t position = 0;
		Source source = Source::Prompted;
		int featureVersion = 0;
		std::size_t rows = 0;
		std::size_t next = 0;
		std::size_t songs = 0;
	};

	inline std::string EncodeHeader(const BlockHeader& header) {
		return "block=" + std::to_string(header.instrument) + "," + std::to_string(header.position) + ","
			+ (header.source == Source::Prompted ? "prompted" : "song") + "," + std::to_string(header.featureVersion)
			+ "," + std::to_string(header.rows) + "," + std::to_string(header.next) + "," + std::to_string(header.songs);
	}

	// One comma-separated unsigned field; advances past it and its comma.
	template <typename Number>
	bool ReadField(std::string_view& text, Number& value) {
		const std::size_t comma = text.find(',');
		const std::string_view field = text.substr(0, comma);
		const auto parsed = std::from_chars(field.data(), field.data() + field.size(), value);
		if (field.empty() || parsed.ec != std::errc{} || parsed.ptr != field.data() + field.size())
			return false;

		text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
		return true;
	}

	inline bool DecodeHeader(std::string_view line, BlockHeader& header) {
		constexpr std::string_view kKey = "block=";
		if (!line.starts_with(kKey))
			return false;

		std::string_view text = line.substr(kKey.size());
		if (!ReadField(text, header.instrument) || !ReadField(text, header.position))
			return false;

		const std::size_t comma = text.find(',');
		const std::string_view source = text.substr(0, comma);
		if (source != "prompted" && source != "song")
			return false;
		header.source = source == "prompted" ? Source::Prompted : Source::Song;
		text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);

		return ReadField(text, header.featureVersion) && ReadField(text, header.rows) && ReadField(text, header.next)
			&& ReadField(text, header.songs) && text.empty();
	}

	inline std::size_t RowLimit(Source source) noexcept {
		return source == Source::Prompted ? kMaximumPromptedRows : PickupSessionProfile::kMaximumRowsPerPosition;
	}

	// The header and rows of one block, checked against this build's feature version and limits.
	inline bool ReadBlock(const std::vector<std::string_view>& lines, BlockHeader& header, std::vector<FeatureVector>& rows) {
		if (lines.empty() || !DecodeHeader(lines.front(), header))
			return false;

		const bool known = header.featureVersion == PickupPositionModel::kFeatureVersion && header.position < kPositions
			&& header.instrument > 0;
		const bool sized = header.rows == lines.size() - 1 && header.rows <= RowLimit(header.source)
			&& header.next < (std::max)(header.rows, std::size_t{ 1 });
		if (!known || !sized)
			return false;

		constexpr std::string_view kRow = "row=";
		rows.resize(header.rows);
		for (std::size_t r = 0; r < header.rows; ++r) {
			const std::string_view line = lines[r + 1];
			if (!line.starts_with(kRow) || !DecodeRow(line.substr(kRow.size()), rows[r]))
				return false;
		}

		return true;
	}

	struct Line {
		std::string_view text;
		// Where the line starts in the file, so a block can be kept byte for byte.
		std::size_t start = 0;
	};

	// The lines of the text without their line ends, empty lines dropped.
	inline std::vector<Line> Lines(std::string_view text) {
		std::vector<Line> lines;
		std::size_t start = 0;
		while (start < text.size()) {
			const std::size_t end = text.find('\n', start);
			auto line = text.substr(start, end == std::string_view::npos ? text.size() - start : end - start);
			if (!line.empty() && line.back() == '\r')
				line.remove_suffix(1);
			if (!line.empty())
				lines.push_back({ line, start });
			if (end == std::string_view::npos)
				break;
			start = end + 1;
		}

		return lines;
	}

	inline bool Attached(const TrainingFile& file, const BlockHeader& header) noexcept {
		const auto* training = Find(file, header.instrument);
		if (!training)
			return false;

		const auto& stored = training->positions[header.position];
		return header.source == Source::Prompted ? !stored.prompted.empty()
			: !stored.song.empty() || stored.acceptedSongs > 0;
	}

	inline void Attach(TrainingFile& file, const BlockHeader& header, std::vector<FeatureVector>&& rows) {
		auto& stored = FindOrAdd(file, header.instrument).positions[header.position];
		if (header.source == Source::Prompted) {
			stored.prompted = std::move(rows);
			return;
		}

		stored.song = std::move(rows);
		stored.songNext = header.next;
		stored.acceptedSongs = header.songs;
	}

	// False when the whole file is refused: too large, or not a version this build writes. A refused file is never
	// written over. A block this build cannot read is kept verbatim.
	inline bool Parse(std::string_view text, TrainingFile& output) {
		if (text.size() > kMaximumFileBytes)
			return false;

		const auto lines = Lines(text);
		if (lines.empty() || lines.front().text != "pickupTraining=" + std::to_string(kFileVersion))
			return false;

		TrainingFile parsed{};
		std::size_t index = 1;
		while (index < lines.size()) {
			std::size_t end = index + 1;
			while (end < lines.size() && !lines[end].text.starts_with("block="))
				++end;

			std::vector<std::string_view> block;
			for (std::size_t line = index; line < end; ++line)
				block.push_back(lines[line].text);

			BlockHeader header{};
			std::vector<FeatureVector> rows;
			const bool readable = ReadBlock(block, header, rows) && !Attached(parsed, header);
			if (readable && !rows.empty())
				Attach(parsed, header, std::move(rows));
			else if (readable && header.songs > 0)
				Attach(parsed, header, {});
			else if (!readable) {
				const std::size_t to = end < lines.size() ? lines[end].start : text.size();
				parsed.keptBlocks.emplace_back(text.substr(lines[index].start, to - lines[index].start));
			}
			index = end;
		}

		output = std::move(parsed);
		return true;
	}

	inline void AppendBlock(std::string& text, BlockHeader header, const std::vector<FeatureVector>& rows) {
		header.featureVersion = PickupPositionModel::kFeatureVersion;
		header.rows = rows.size();
		text += EncodeHeader(header) + "\n";
		for (const auto& row : rows)
			text += "row=" + EncodeRow(row) + "\n";
	}

	// nullopt when the text would pass kMaximumFileBytes: the caller keeps the file on disk as it is.
	inline std::optional<std::string> Serialize(const TrainingFile& file) {
		std::string text = "pickupTraining=" + std::to_string(kFileVersion) + "\n";
		for (const auto& training : file.instruments) {
			for (std::size_t position = 0; position < kPositions; ++position) {
				const auto& stored = training.positions[position];
				if (!stored.prompted.empty())
					AppendBlock(text, { training.instrument, position, Source::Prompted }, stored.prompted);

				const bool songState = !stored.song.empty() || stored.acceptedSongs > 0;
				if (songState) {
					const BlockHeader song{ training.instrument, position, Source::Song, 0, 0, stored.songNext,
						stored.acceptedSongs };
					AppendBlock(text, song, stored.song);
				}
			}

			if (text.size() > kMaximumFileBytes)
				return std::nullopt;
		}

		for (const auto& kept : file.keptBlocks)
			text += kept;

		if (text.size() > kMaximumFileBytes)
			return std::nullopt;

		return text;
	}
}
