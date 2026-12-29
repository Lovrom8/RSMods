#pragma once

#include "CalibrationPolicy.hpp"
#include "MeasuredTuningPolicy.hpp"
#include "NoiseGatePolicy.hpp"
#include "PickupPositionModel.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace InstrumentPolicy {
	inline constexpr int kSchemaVersion = 1;
	inline constexpr int kMinimumStrings = 4;
	inline constexpr int kMaximumStrings = 8;
	inline constexpr int kMinimumGateOffsetDb = -12;
	inline constexpr int kMaximumGateOffsetDb = 12;
	inline constexpr std::size_t kMaximumProfiles = 64;
	inline constexpr std::size_t kMaximumNameBytes = 95;

	enum class InstrumentType : std::uint8_t { Guitar, Bass };
	enum class SwitchType : std::uint8_t { ThreeWay, FiveWay };
	enum class PickupType : std::uint8_t { Passive, Active };

	struct PositionResult {
		bool calibrated = false;
		bool hasSnr = false;
		float noiseMedianDb = 0.0f;
		float noiseP95Db = 0.0f;
		float jitterDb = 0.0f;
		float savedFloorDb = 0.0f;
		float levelDb = 0.0f;
		float snrDb = 0.0f;
		std::int64_t timestamp = 0;
		bool hasGain = false;
		float inputGain = 0.0f;
		bool hasTrim = false;
		float trimDb = 0.0f;
		float noiseP99Db = std::numeric_limits<float>::quiet_NaN();
	};

	inline float PositionFloor(const PositionResult& result, int offsetDb) noexcept {
		// Older positions have no P99; recalibration supplies it.
		return std::isfinite(result.noiseP99Db)
			? CalibrationPolicy::FloorFromReadings(result.noiseMedianDb, result.jitterDb, result.noiseP99Db, offsetDb)
			: CalibrationPolicy::FloorWithOffset(result.noiseMedianDb, offsetDb, result.jitterDb);
	}

	inline float SustainHoldPosition(const PositionResult& result) noexcept {
		const bool noisy = result.calibrated
			&& (CalibrationPolicy::FloorRuleFor(result.jitterDb) == CalibrationPolicy::FloorRule::JumpyP99
				|| (result.hasSnr && std::isfinite(result.snrDb) && result.snrDb < 50.0f));
		return noisy ? 40.0f : 35.0f;
	}

	// The gate's open gap: 0 (Off) or 10 to 50 dB.
	inline bool ValidGap(int gapDb) noexcept {
		return gapDb == 0 || (gapDb >= static_cast<int>(NoiseGatePolicy::kMinimumGapDb)
			&& gapDb <= static_cast<int>(NoiseGatePolicy::kMaximumGapDb));
	}

	// 30-40 accepted notes per position plus headroom; a fully trained five-way instrument stays near 130 KB of
	// the 1 MB file limit.
	inline constexpr std::size_t kMaximumTrainingRows = 48;

	// Feature rows of confirmed notes, per pickup position. Rows saved under another feature version, or damaged,
	// load as untrained; their lines are kept verbatim so that saving the file never drops them silently.
	struct PickupTraining {
		std::array<std::vector<PickupPositionModel::FeatureVector>, 5> rows{};
		std::vector<std::pair<std::string, std::string>> keptLines;
	};

	inline bool HasPickupTraining(const PickupTraining& training) noexcept {
		return std::any_of(training.rows.begin(), training.rows.end(), [](const auto& rows) { return !rows.empty(); });
	}

	// Recording a new row is the player's explicit training, so it replaces any kept stale training.
	inline bool AddTrainingRow(PickupTraining& training, std::size_t position, const PickupPositionModel::FeatureVector& row) {
		const bool finite = std::all_of(row.begin(), row.end(), [](float value) { return std::isfinite(value); });
		if (position >= training.rows.size() || !finite || training.rows[position].size() >= kMaximumTrainingRows)
			return false;

		training.keptLines.clear();
		training.rows[position].push_back(row);
		return true;
	}

	inline std::vector<PickupPositionModel::Row> TrainingRows(const PickupTraining& training) {
		std::vector<PickupPositionModel::Row> rows;
		for (std::size_t position = 0; position < training.rows.size(); ++position) {
			for (const auto& values : training.rows[position])
				rows.push_back({ values, static_cast<std::uint8_t>(position) });
		}

		return rows;
	}

	struct Instrument {
		std::string name;
		InstrumentType type = InstrumentType::Guitar;
		int strings = 6;
		SwitchType pickupSwitch = SwitchType::FiveWay;
		PickupType pickups = PickupType::Passive;
		// Piezo replaces the pickup; pickups keeps the last Passive or Active choice.
		bool piezo = false;
		int gateOffsetDb = 0;
		int hysteresisDb = static_cast<int>(NoiseGatePolicy::kDefaultHysteresisDb);
		int holdMs = static_cast<int>(NoiseGatePolicy::kDefaultHoldMs);
		int gapDb = static_cast<int>(NoiseGatePolicy::kDefaultGapDb);
		std::array<PositionResult, 5> positions{};
		MeasuredTuning::Measurement tuning{};
		PickupTraining pickupTraining{};
	};

	inline void ResetGate(Instrument& instrument) noexcept {
		instrument.gateOffsetDb = 0;
		instrument.hysteresisDb = static_cast<int>(NoiseGatePolicy::kDefaultHysteresisDb);
		instrument.holdMs = static_cast<int>(NoiseGatePolicy::kDefaultHoldMs);
		instrument.gapDb = static_cast<int>(NoiseGatePolicy::kDefaultGapDb);
	}

	struct ProfileFile {
		std::vector<Instrument> instruments;
		std::size_t selected = 0;
	};

	enum class CalibrationStage : std::uint32_t { Idle, Measuring, Publishing, Ready, Captured };

	inline bool UsesInstrumentOffset(CalibrationStage stage) noexcept {
		return stage != CalibrationStage::Idle;
	}

	inline int ClampGateOffset(int offsetDb) noexcept {
		return (std::clamp)(offsetDb, kMinimumGateOffsetDb, kMaximumGateOffsetDb);
	}

	inline int ClampStrings(InstrumentType type, int strings) noexcept {
		return type == InstrumentType::Bass ? (std::clamp)(strings, 4, 6) : (std::clamp)(strings, 6, 8);
	}

	inline std::size_t PositionCount(SwitchType pickupSwitch) noexcept {
		return pickupSwitch == SwitchType::ThreeWay ? 3u : 5u;
	}

	inline std::size_t ClampPosition(SwitchType pickupSwitch, std::size_t position) noexcept {
		return (std::min)(position, PositionCount(pickupSwitch) - 1);
	}

	// A piezo has one position: the middle of its switch.
	inline std::size_t PiezoPosition(SwitchType pickupSwitch) noexcept {
		return pickupSwitch == SwitchType::ThreeWay ? 1u : 2u;
	}

	// The position calibration reads and writes for this instrument.
	inline std::size_t ActivePosition(const Instrument& instrument, std::size_t position) noexcept {
		if (instrument.piezo)
			return PiezoPosition(instrument.pickupSwitch);
		return ClampPosition(instrument.pickupSwitch, position);
	}

	inline bool StoreCalibration(ProfileFile& file, std::size_t instrument, std::size_t position,
		const PositionResult& result) noexcept {
		if (!result.calibrated || instrument >= file.instruments.size()
			|| position >= PositionCount(file.instruments[instrument].pickupSwitch))
			return false;

		// A piezo instrument stores only its one position.
		const auto& target = file.instruments[instrument];
		const bool piezo = target.piezo;
		if (piezo && position != PiezoPosition(target.pickupSwitch))
			return false;
		file.instruments[instrument].positions[position] = result;
		return true;
	}

	inline constexpr float kFloorTolerance = 0.0001f;
	inline constexpr float kGainTolerance = 0.000001f;
	// InputVolumeCalibration is in dB, not a normalized fraction.
	inline constexpr float kGainMinDb = -96.0f;
	inline constexpr float kGainMaxDb = 24.0f;

	inline bool DiffersOrUnknown(bool known, float current, float target, float tolerance) noexcept {
		return !known || std::fabs(target - current) > tolerance;
	}

	inline const char* FloorKey(bool bass) noexcept { return bass ? "NoiseFloorBass" : "NoiseFloor"; }
	inline const char* GainKey(bool bass) noexcept {
		return bass ? "InputVolumeCalibrationBass" : "InputVolumeCalibration";
	}

	struct ApplyDecision {
		bool available = false;
		bool writeFloor = false;
		bool writeGain = false;
		float floorDb = 0.0f;
		float gain = 0.0f;
	};

	inline ApplyDecision DecideApply(const PositionResult& result, int offsetDb,
		bool floorKnown, float currentFloor, bool gainKnown, float currentGain) noexcept {
		if (!result.calibrated || !result.hasGain || !std::isfinite(result.inputGain)
			|| result.inputGain < kGainMinDb || result.inputGain > kGainMaxDb
			|| !std::isfinite(result.noiseMedianDb) || !std::isfinite(result.jitterDb))
			return {};

		const float floor = PositionFloor(result, offsetDb);
		return { true, DiffersOrUnknown(floorKnown, currentFloor, floor, kFloorTolerance),
			DiffersOrUnknown(gainKnown, currentGain, result.inputGain, kGainTolerance), floor, result.inputGain };
	}

	inline std::string_view PositionName(SwitchType pickupSwitch, std::size_t position) noexcept {
		constexpr std::array<std::string_view, 5> fiveWay{
			"Neck", "N+M", "Mid", "B+M", "Bridge" };
		constexpr std::array<std::string_view, 3> threeWay{ "Neck", "Middle", "Bridge" };
		position = ClampPosition(pickupSwitch, position);
		return pickupSwitch == SwitchType::ThreeWay ? threeWay[position] : fiveWay[position];
	}

	inline const char* PickupName(const Instrument& instrument) noexcept {
		if (instrument.piezo)
			return "Piezo";
		return instrument.pickups == PickupType::Active ? "Active" : "Passive";
	}

	// Steps Passive, Active, Piezo in the given direction (+1 or -1) and wraps.
	inline void CyclePickup(Instrument& instrument, int direction) noexcept {
		constexpr int count = 3;
		const int state = instrument.piezo ? 2 : (instrument.pickups == PickupType::Active ? 1 : 0);
		const int next = ((state + direction) % count + count) % count;
		instrument.piezo = next == 2;
		if (next != 2)
			instrument.pickups = next == 1 ? PickupType::Active : PickupType::Passive;
	}

	inline void Normalize(ProfileFile& file) {
		if (file.instruments.size() > kMaximumProfiles)
			file.instruments.resize(kMaximumProfiles);
		for (auto& instrument : file.instruments) {
			if (instrument.name.size() > kMaximumNameBytes)
				instrument.name.resize(kMaximumNameBytes);
			instrument.strings = ClampStrings(instrument.type, instrument.strings);
			instrument.gateOffsetDb = ClampGateOffset(instrument.gateOffsetDb);
			instrument.hysteresisDb = (std::clamp)(instrument.hysteresisDb, 0, 12);
			instrument.holdMs = (std::clamp)(instrument.holdMs, 0, 1000);
			if (!ValidGap(instrument.gapDb))
				instrument.gapDb = static_cast<int>(NoiseGatePolicy::kDefaultGapDb);
			if (instrument.type != InstrumentType::Bass)
				instrument.type = InstrumentType::Guitar;
			if (instrument.pickupSwitch != SwitchType::ThreeWay)
				instrument.pickupSwitch = SwitchType::FiveWay;
			if (instrument.pickups != PickupType::Active)
				instrument.pickups = PickupType::Passive;
		}
		if (file.instruments.empty())
			file.selected = 0;
		else
			file.selected = (std::min)(file.selected, file.instruments.size() - 1);
	}

	inline std::string EncodeValue(std::string_view value) {
		constexpr char hex[] = "0123456789ABCDEF";
		std::string encoded;
		for (const unsigned char byte : value) {
			const bool plain = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z')
				|| (byte >= '0' && byte <= '9') || byte == ' ' || byte == '-' || byte == '_' || byte == '.';
			if (plain)
				encoded.push_back(static_cast<char>(byte));
			else {
				encoded.push_back('%');
				encoded.push_back(hex[byte >> 4]);
				encoded.push_back(hex[byte & 0x0F]);
			}
		}
		return encoded;
	}

	inline bool DecodeValue(std::string_view encoded, std::string& value) {
		const auto hexValue = [](char digit) -> int {
			if (digit >= '0' && digit <= '9') return digit - '0';
			if (digit >= 'A' && digit <= 'F') return digit - 'A' + 10;
			if (digit >= 'a' && digit <= 'f') return digit - 'a' + 10;
			return -1;
		};
		std::string decoded;
		for (std::size_t i = 0; i < encoded.size(); ++i) {
			if (encoded[i] != '%') {
				if (encoded[i] == '\0' || encoded[i] == '\r' || encoded[i] == '\n')
					return false;
				decoded.push_back(encoded[i]);
				continue;
			}
			if (i + 2 >= encoded.size())
				return false;
			const int high = hexValue(encoded[i + 1]);
			const int low = hexValue(encoded[i + 2]);
			if (high < 0 || low < 0)
				return false;
			const char byte = static_cast<char>((high << 4) | low);
			if (byte == '\0' || byte == '\n' || byte == '\r')
				return false;
			decoded.push_back(byte);
			i += 2;
		}
		if (decoded.size() > kMaximumNameBytes)
			return false;
		value = std::move(decoded);
		return true;
	}

	// The measured open strings, as optional keys a file without a measurement simply lacks.
	inline std::string SerializeTuning(const std::string& prefix, const MeasuredTuning::Measurement& tuning) {
		if (!MeasuredTuning::IsMeasured(tuning))
			return {};

		const std::string key = prefix + "tuning.";
		std::string text = key + "strings=" + std::to_string(tuning.strings) + "\n";
		text += key + "bass=" + std::to_string(tuning.bass ? 1 : 0) + "\n";
		for (int string = 0; string < tuning.strings; ++string)
			text += key + std::to_string(string) + "=" + std::to_string(tuning.midi[static_cast<std::size_t>(string)]) + "\n";
		text += key + "timestamp=" + std::to_string(tuning.timestamp) + "\n";
		return text;
	}

	inline std::string EncodeFeatureRow(const PickupPositionModel::FeatureVector& row) {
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

	inline bool DecodeFeatureRow(std::string_view text, PickupPositionModel::FeatureVector& row) {
		const char* cursor = text.data();
		const char* const end = text.data() + text.size();
		for (std::size_t f = 0; f < row.size(); ++f) {
			if (f > 0 && (cursor == end || *cursor++ != ','))
				return false;

			const auto parsed = std::from_chars(cursor, end, row[f]);
			if (parsed.ec != std::errc{} || !std::isfinite(row[f]))
				return false;
			cursor = parsed.ptr;
		}

		return cursor == end;
	}

	// The rows under the current feature version, or the kept lines of training this build cannot read.
	inline std::string SerializePickupTraining(const std::string& prefix, const PickupTraining& training) {
		const std::string key = prefix + "pickupModel.";
		std::string text;
		if (!HasPickupTraining(training)) {
			for (const auto& [suffix, value] : training.keptLines)
				text += key + suffix + "=" + value + "\n";
			return text;
		}

		text += key + "version=" + std::to_string(PickupPositionModel::kFeatureVersion) + "\n";
		for (std::size_t position = 0; position < training.rows.size(); ++position) {
			const auto& rows = training.rows[position];
			if (rows.empty())
				continue;

			const std::string positionKey = key + "position." + std::to_string(position) + ".";
			text += positionKey + "count=" + std::to_string(rows.size()) + "\n";
			for (std::size_t r = 0; r < rows.size(); ++r)
				text += positionKey + "row." + std::to_string(r) + "=" + EncodeFeatureRow(rows[r]) + "\n";
		}

		return text;
	}

	inline bool ReadPickupRows(const std::map<std::string, std::string>& values, const std::string& key,
		PickupTraining& training) {
		const auto version = values.find(key + "version");
		if (version == values.end() || version->second != std::to_string(PickupPositionModel::kFeatureVersion))
			return false;

		for (std::size_t position = 0; position < training.rows.size(); ++position) {
			const std::string positionKey = key + "position." + std::to_string(position) + ".";
			const auto count = values.find(positionKey + "count");
			if (count == values.end())
				continue;

			std::size_t rows = 0;
			const auto parsed = std::from_chars(count->second.data(), count->second.data() + count->second.size(), rows);
			const bool countValid = parsed.ec == std::errc{} && parsed.ptr == count->second.data() + count->second.size()
				&& rows <= kMaximumTrainingRows;
			if (!countValid)
				return false;

			training.rows[position].resize(rows);
			for (std::size_t r = 0; r < rows; ++r) {
				const auto row = values.find(positionKey + "row." + std::to_string(r));
				if (row == values.end() || !DecodeFeatureRow(row->second, training.rows[position][r]))
					return false;
			}
		}

		return true;
	}

	// Never fails the file: unreadable training leaves the instrument untrained with its lines kept.
	inline void ParsePickupTraining(const std::map<std::string, std::string>& values, const std::string& prefix,
		PickupTraining& training) {
		const std::string key = prefix + "pickupModel.";
		training = PickupTraining{};
		if (ReadPickupRows(values, key, training))
			return;

		training = PickupTraining{};
		for (auto line = values.lower_bound(key); line != values.end() && line->first.starts_with(key); ++line)
			training.keptLines.emplace_back(line->first.substr(key.size()), line->second);
	}

	inline std::string Serialize(const ProfileFile& source) {
		ProfileFile file = source;
		Normalize(file);
		std::string text = "schema=1\nselected=" + std::to_string(file.selected)
			+ "\ncount=" + std::to_string(file.instruments.size()) + "\n";
		for (std::size_t i = 0; i < file.instruments.size(); ++i) {
			const auto& instrument = file.instruments[i];
			const std::string prefix = "instrument." + std::to_string(i) + ".";
			text += prefix + "name=" + EncodeValue(instrument.name) + "\n";
			text += prefix + "type=" + std::to_string(static_cast<int>(instrument.type)) + "\n";
			text += prefix + "strings=" + std::to_string(instrument.strings) + "\n";
			text += prefix + "switch=" + std::to_string(static_cast<int>(instrument.pickupSwitch)) + "\n";
			text += prefix + "pickups=" + std::to_string(static_cast<int>(instrument.pickups)) + "\n";
			text += prefix + "piezo=" + std::to_string(instrument.piezo ? 1 : 0) + "\n";
			text += prefix + "offset=" + std::to_string(instrument.gateOffsetDb) + "\n";
			text += prefix + "hysteresisDb=" + std::to_string(instrument.hysteresisDb) + "\n";
			text += prefix + "holdMs=" + std::to_string(instrument.holdMs) + "\n";
			text += prefix + "gapDb=" + std::to_string(instrument.gapDb) + "\n";
			for (std::size_t p = 0; p < instrument.positions.size(); ++p) {
				const auto& result = instrument.positions[p];
				const std::string position = prefix + "position." + std::to_string(p) + ".";
				text += position + "calibrated=" + std::to_string(result.calibrated ? 1 : 0) + "\n";
				text += position + "hasSnr=" + std::to_string(result.hasSnr ? 1 : 0) + "\n";
				text += position + "median=" + std::to_string(result.noiseMedianDb) + "\n";
				text += position + "p95=" + std::to_string(result.noiseP95Db) + "\n";
				if (std::isfinite(result.noiseP99Db))
					text += position + "p99=" + std::to_string(result.noiseP99Db) + "\n";
				text += position + "jitter=" + std::to_string(result.jitterDb) + "\n";
				text += position + "floor=" + std::to_string(result.savedFloorDb) + "\n";
				text += position + "level=" + std::to_string(result.levelDb) + "\n";
				text += position + "snr=" + std::to_string(result.snrDb) + "\n";
				text += position + "timestamp=" + std::to_string(result.timestamp) + "\n";
				text += position + "hasGain=" + std::to_string(result.hasGain ? 1 : 0) + "\n";
				text += position + "gain=" + std::to_string(result.inputGain) + "\n";
				text += position + "hasTrim=" + std::to_string(result.hasTrim ? 1 : 0) + "\n";
				text += position + "trimDb=" + std::to_string(result.trimDb) + "\n";
			}
			text += SerializeTuning(prefix, instrument.tuning);
			text += SerializePickupTraining(prefix, instrument.pickupTraining);
		}
		return text;
	}

	inline bool Parse(std::string_view text, ProfileFile& output) {
		if (text.size() > 1024 * 1024)
			return false;
		std::map<std::string, std::string> values;
		std::size_t start = 0;
		while (start < text.size()) {
			const std::size_t end = text.find('\n', start);
			auto line = text.substr(start, end == std::string_view::npos ? text.size() - start : end - start);
			if (!line.empty() && line.back() == '\r')
				line.remove_suffix(1);
			if (!line.empty()) {
				const std::size_t equals = line.find('=');
				if (equals == std::string_view::npos || equals == 0)
					return false;
				if (!values.emplace(std::string(line.substr(0, equals)),
					std::string(line.substr(equals + 1))).second)
					return false;
			}
			if (end == std::string_view::npos)
				break;
			start = end + 1;
		}

		const auto integer = [&values](const std::string& key, auto& value) {
			const auto found = values.find(key);
			if (found == values.end()) return false;
			const auto parsed = std::from_chars(found->second.data(),
				found->second.data() + found->second.size(), value);
			return parsed.ec == std::errc{} && parsed.ptr == found->second.data() + found->second.size();
		};
		const auto floatValue = [&values](const std::string& key, float& value) {
			const auto found = values.find(key);
			if (found == values.end()) return false;
			char* end = nullptr;
			value = std::strtof(found->second.c_str(), &end);
			return end != found->second.c_str()
				&& end == found->second.c_str() + found->second.size() && std::isfinite(value);
		};
		int schema = 0;
		int selected = 0;
		int count = 0;
		if (!integer("schema", schema) || schema != kSchemaVersion
			|| !integer("selected", selected) || !integer("count", count)
			|| count < 0 || static_cast<std::size_t>(count) > kMaximumProfiles
			|| selected < 0 || (count == 0 ? selected != 0 : selected >= count))
			return false;

		ProfileFile parsed{};
		parsed.selected = static_cast<std::size_t>(selected);
		parsed.instruments.resize(static_cast<std::size_t>(count));
		for (int i = 0; i < count; ++i) {
			auto& instrument = parsed.instruments[static_cast<std::size_t>(i)];
			const std::string prefix = "instrument." + std::to_string(i) + ".";
			const auto name = values.find(prefix + "name");
			int type = 0;
			int strings = 0;
			int pickupSwitch = 0;
			int pickups = 0;
			int offset = 0;
			if (name == values.end() || !DecodeValue(name->second, instrument.name)
				|| !integer(prefix + "type", type) || type < 0 || type > 1
				|| !integer(prefix + "strings", strings)
				|| strings != ClampStrings(static_cast<InstrumentType>(type), strings)
				|| !integer(prefix + "switch", pickupSwitch) || pickupSwitch < 0 || pickupSwitch > 1
				|| !integer(prefix + "pickups", pickups) || pickups < 0 || pickups > 2
				|| !integer(prefix + "offset", offset)
				|| offset < kMinimumGateOffsetDb || offset > kMaximumGateOffsetDb)
				return false;
			instrument.type = static_cast<InstrumentType>(type);
			instrument.strings = strings;
			instrument.pickupSwitch = static_cast<SwitchType>(pickupSwitch);
			// Legacy files encode piezo as pickups=2.
			const bool legacyPiezo = pickups == 2;
			instrument.pickups = pickups == 1 ? PickupType::Active : PickupType::Passive;
			int piezoKey = 0;
			if (values.contains(prefix + "piezo") && (!integer(prefix + "piezo", piezoKey) || piezoKey < 0 || piezoKey > 1))
				return false;
			instrument.piezo = legacyPiezo || piezoKey == 1;
			instrument.gateOffsetDb = offset;
			// Missing or out-of-range gate parameters fall back to their defaults.
			int hysteresis = 0;
			int hold = 0;
			instrument.hysteresisDb = integer(prefix + "hysteresisDb", hysteresis) && hysteresis >= 0 && hysteresis <= 12
				? hysteresis : static_cast<int>(NoiseGatePolicy::kDefaultHysteresisDb);
			instrument.holdMs = integer(prefix + "holdMs", hold) && hold >= 0 && hold <= 1000 ? hold : 100;
			int gap = 0;
			instrument.gapDb = integer(prefix + "gapDb", gap) && ValidGap(gap)
				? gap : static_cast<int>(NoiseGatePolicy::kDefaultGapDb);
			for (std::size_t p = 0; p < instrument.positions.size(); ++p) {
				auto& result = instrument.positions[p];
				const std::string position = prefix + "position." + std::to_string(p) + ".";
				int calibrated = 0;
				int hasSnr = 0;
				std::int64_t timestamp = 0;
				if (!integer(position + "calibrated", calibrated) || calibrated < 0 || calibrated > 1
					|| !integer(position + "hasSnr", hasSnr) || hasSnr < 0 || hasSnr > 1
					|| !floatValue(position + "median", result.noiseMedianDb)
					|| !floatValue(position + "p95", result.noiseP95Db)
					|| !floatValue(position + "jitter", result.jitterDb)
					|| !floatValue(position + "floor", result.savedFloorDb)
					|| !floatValue(position + "level", result.levelDb)
					|| !floatValue(position + "snr", result.snrDb)
					|| !integer(position + "timestamp", timestamp))
					return false;
				if (values.contains(position + "p99") && !floatValue(position + "p99", result.noiseP99Db))
					return false;
				result.calibrated = calibrated != 0;
				result.hasSnr = hasSnr != 0;
				result.timestamp = timestamp;
				const bool hasGainField = values.contains(position + "hasGain");
				const bool gainField = values.contains(position + "gain");
				int hasGain = 0;
				if (hasGainField != gainField || (hasGainField
					&& (!integer(position + "hasGain", hasGain) || hasGain < 0 || hasGain > 1
						|| !floatValue(position + "gain", result.inputGain)
						|| result.inputGain < kGainMinDb || result.inputGain > kGainMaxDb)))
					return false;
				result.hasGain = hasGain != 0;
				const bool hasTrimField = values.contains(position + "hasTrim");
				const bool trimField = values.contains(position + "trimDb");
				int hasTrim = 0;
				if (hasTrimField != trimField || (hasTrimField
					&& (!integer(position + "hasTrim", hasTrim) || hasTrim < 0 || hasTrim > 1
						|| !floatValue(position + "trimDb", result.trimDb)
						|| result.trimDb < CalibrationPolicy::kMinimumTrimDb
						|| result.trimDb > CalibrationPolicy::kMaximumTrimDb)))
					return false;
				result.hasTrim = hasTrim != 0;
			}

			// No tuning keys means not measured, and so does a measurement saved without its instrument type;
			// keys that are present must all be valid.
			const std::string tuning = prefix + "tuning.";
			if (values.contains(tuning + "strings") && values.contains(tuning + "bass")) {
				auto& measurement = instrument.tuning;
				int bass = 0;
				const bool stringsValid = integer(tuning + "strings", measurement.strings)
					&& measurement.strings >= MeasuredTuning::kMinimumStrings
					&& measurement.strings <= MeasuredTuning::kMaximumStrings;
				const bool bassValid = integer(tuning + "bass", bass) && bass >= 0 && bass <= 1;
				const bool timestampValid = integer(tuning + "timestamp", measurement.timestamp);
				if (!stringsValid || !bassValid || !timestampValid)
					return false;

				measurement.bass = bass != 0;
				for (int string = 0; string < measurement.strings; ++string) {
					auto& midi = measurement.midi[static_cast<std::size_t>(string)];
					if (!floatValue(tuning + std::to_string(string), midi) || !MeasuredTuning::IsNote(midi))
						return false;
				}
			}

			ParsePickupTraining(values, prefix, instrument.pickupTraining);
		}
		output = std::move(parsed);
		return true;
	}

	inline ProfileFile DefaultFile() {
		ProfileFile file{};
		file.instruments.push_back(Instrument{ .name = "Instrument 1" });
		return file;
	}

	inline void SelectNext(ProfileFile& file) noexcept {
		if (!file.instruments.empty())
			file.selected = (file.selected + 1) % file.instruments.size();
	}

	inline void SelectPrevious(ProfileFile& file) noexcept {
		if (!file.instruments.empty())
			file.selected = file.selected == 0 ? file.instruments.size() - 1 : file.selected - 1;
	}

	inline bool AddInstrument(ProfileFile& file) {
		if (file.instruments.size() >= kMaximumProfiles)
			return false;
		Instrument instrument{};
		instrument.name = "Instrument " + std::to_string(file.instruments.size() + 1);
		file.instruments.push_back(std::move(instrument));
		file.selected = file.instruments.size() - 1;
		return true;
	}

	inline bool RenameSelected(ProfileFile& file, std::string_view name) {
		if (file.selected >= file.instruments.size() || name.empty()
			|| name.size() > kMaximumNameBytes || name.find_first_of("\r\n") != name.npos
			|| name.find('\0') != name.npos || name.find_first_not_of(" \t") == name.npos)
			return false;
		file.instruments[file.selected].name = name;
		return true;
	}

	inline void SetSwitch(Instrument& instrument, SwitchType pickupSwitch) noexcept {
		if (instrument.pickupSwitch == pickupSwitch)
			return;

		// A piezo keeps its slots; the switch only changes which middle it reads.
		if (instrument.piezo) {
			instrument.pickupSwitch = pickupSwitch;
			return;
		}

		// Three-way keeps Neck, Middle and Bridge first, then the hidden combinations.
		constexpr std::array<std::size_t, 5> toThree{ 0, 2, 4, 1, 3 };
		constexpr std::array<std::size_t, 5> toFive{ 0, 3, 1, 4, 2 };
		const auto& order = pickupSwitch == SwitchType::ThreeWay ? toThree : toFive;
		const auto saved = instrument.positions;
		for (std::size_t i = 0; i < order.size(); ++i)
			instrument.positions[i] = saved[order[i]];

		instrument.pickupSwitch = pickupSwitch;
	}

	inline bool DeleteSelected(ProfileFile& file) {
		if (file.instruments.empty() || file.selected >= file.instruments.size())
			return false;
		file.instruments.erase(file.instruments.begin() + static_cast<std::ptrdiff_t>(file.selected));
		if (file.instruments.empty())
			file.selected = 0;
		else if (file.selected >= file.instruments.size())
			file.selected = file.instruments.size() - 1;
		return true;
	}
}
