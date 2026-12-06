#include "../../InstrumentPolicy.hpp"

#include <cmath>
#include <iostream>
#include <string>

namespace {
	int failures = 0;

	void Check(bool condition, const char* name) {
		if (condition)
			return;
		std::cerr << "FAIL: " << name << '\n';
		++failures;
	}
}

int main() {
	InstrumentPolicy::Instrument defaults{};
	Check(defaults.hysteresisDb == 2 && defaults.holdMs == 100, "gate defaults: 2 dB hysteresis, 100 ms hold");
	Check(defaults.gapDb == 30, "the gate opens 30 dB under the accepted level by default");
	{
		auto gapped = InstrumentPolicy::DefaultFile();
		gapped.instruments[0].gapDb = 0;
		InstrumentPolicy::ProfileFile reread{};
		Check(InstrumentPolicy::Parse(InstrumentPolicy::Serialize(gapped), reread)
			&& reread.instruments[0].gapDb == 0, "a gap switched off persists");
		auto text = InstrumentPolicy::Serialize(gapped);
		text.replace(text.find("gapDb=0"), 7, "gapDb=7");
		Check(InstrumentPolicy::Parse(text, reread) && reread.instruments[0].gapDb == 30,
			"an out-of-range gap falls back to the default");
		text.erase(text.find("instrument.0.gapDb=7\n"), 21);
		Check(InstrumentPolicy::Parse(text, reread) && reread.instruments[0].gapDb == 30,
			"an older file without a gap gets the default");
	}
	{
		auto stored = InstrumentPolicy::DefaultFile();
		stored.instruments[0].hysteresisDb = 3;
		InstrumentPolicy::ProfileFile reread{};
		Check(InstrumentPolicy::Parse(InstrumentPolicy::Serialize(stored), reread)
			&& reread.instruments[0].hysteresisDb == 3, "a saved 3 dB hysteresis is the player's own and stays");
	}
	{
		auto stored = InstrumentPolicy::DefaultFile();
		auto& result = stored.instruments[0].positions[0];
		result.calibrated = true;
		result.hasGain = true;
		result.inputGain = 0.0f;
		result.noiseMedianDb = -85.7f;
		result.jitterDb = 2.7f;
		result.noiseP99Db = -82.8f;
		InstrumentPolicy::ProfileFile reread{};
		Check(InstrumentPolicy::Parse(InstrumentPolicy::Serialize(stored), reread), "P99 position round trips");
		const auto applied = InstrumentPolicy::DecideApply(reread.instruments[0].positions[0], 0, false, 0, false, 0);
		Check(applied.available && std::fabs(applied.floorDb + 81.8f) < 0.0001f,
			"selecting a saved position preserves the steady P99 margin");
		Check(std::fabs(InstrumentPolicy::PositionFloor(reread.instruments[0].positions[0], 2) + 79.8f) < 0.0001f,
			"position offset applies after the P99 margin");
	}
	defaults.gateOffsetDb = 12;
	defaults.hysteresisDb = 0;
	defaults.holdMs = 0;
	defaults.positions[0].calibrated = true;
	InstrumentPolicy::ResetGate(defaults);
	Check(defaults.gateOffsetDb == 0 && defaults.hysteresisDb == 2 && defaults.holdMs == 100
		&& defaults.positions[0].calibrated, "defaults reset gate settings and retain calibration");
	InstrumentPolicy::ProfileFile source{};
	source.instruments.emplace_back();
	auto& instrument = source.instruments.front();
	instrument.name = "Jazz = % two";
	instrument.gateOffsetDb = 12;
	instrument.positions[4] = { true, true, -48.2f, -43.1f, 2.0f, -36.2f, -18.4f, 78.2f, 1795982400 };
	instrument.positions[4].hasTrim = true;
	instrument.positions[4].trimDb = -4.2f;
	const std::string encoded = InstrumentPolicy::Serialize(source);
	InstrumentPolicy::ProfileFile restored{};
	Check(InstrumentPolicy::Parse(encoded, restored), "profile file round trips");
	Check(restored.instruments.size() == 1 && restored.instruments[0].name == instrument.name,
		"instrument names survive escaping");
	Check(restored.instruments[0].positions[4].calibrated
		&& restored.instruments[0].positions[4].timestamp == instrument.positions[4].timestamp,
		"per-position calibration metadata survives");
	Check(encoded.find("schema=1\n") == 0, "profile file writes its schema version");
	Check(restored.instruments[0].positions[4].hasTrim
		&& std::fabs(restored.instruments[0].positions[4].trimDb + 4.2f) < 0.0001f, "trim persists per position");
	std::string trimOldFile = encoded;
	for (const char* field : { "hasTrim=", "trimDb=" }) {
		std::size_t at = 0;
		while ((at = trimOldFile.find(field)) != std::string::npos) {
			const auto start = trimOldFile.rfind('\n', at) + 1;
			trimOldFile.erase(start, trimOldFile.find('\n', at) + 1 - start);
		}
	}
	Check(InstrumentPolicy::Parse(trimOldFile, restored) && !restored.instruments[0].positions[4].hasTrim,
		"old positions do not invent a trim from historic levels");
	for (const char* bad : { "6.1", "-12.1", "nan" }) {
		auto invalid = encoded;
		const auto at = invalid.find("trimDb=-4.200000") + 7;
		invalid.replace(at, 9, bad);
		Check(!InstrumentPolicy::Parse(invalid, restored), "invalid or out-of-range trim rejected");
	}
	{
		auto boosted = encoded;
		const auto at = boosted.find("trimDb=-4.200000") + 7;
		boosted.replace(at, 9, "5.5");
		Check(InstrumentPolicy::Parse(boosted, restored)
			&& std::fabs(restored.instruments[0].positions[4].trimDb - 5.5f) < 0.0001f, "makeup trim up to plus six is kept");
	}


	std::string unsupported = encoded;
	unsupported.replace(7, 1, "2");
	Check(!InstrumentPolicy::Parse(unsupported, restored), "unsupported schema is rejected");
	Check(!InstrumentPolicy::Parse("schema=1\nselected=0\ncount=1\ninstrument.0.name=%Q0\n", restored),
		"malformed profile data is rejected");
	Check(!InstrumentPolicy::Parse("schema=1\nselected=1\ncount=1\n", restored),
		"invalid selection is rejected");

	Check(InstrumentPolicy::ClampGateOffset(-13) == -12
		&& InstrumentPolicy::ClampGateOffset(13) == 12
		&& InstrumentPolicy::ClampGateOffset(-12) == -12,
		"gate offset limits clamp and preserve endpoints");
	Check(InstrumentPolicy::ClampStrings(InstrumentPolicy::InstrumentType::Guitar, 5) == 6
		&& InstrumentPolicy::ClampStrings(InstrumentPolicy::InstrumentType::Guitar, 9) == 8,
		"guitar strings clamp to six through eight");
	Check(InstrumentPolicy::ClampStrings(InstrumentPolicy::InstrumentType::Bass, 3) == 4
		&& InstrumentPolicy::ClampStrings(InstrumentPolicy::InstrumentType::Bass, 7) == 6,
		"bass strings clamp to four through six");
	Check(InstrumentPolicy::ClampStrings(InstrumentPolicy::InstrumentType::Guitar, 4) == 6
		&& InstrumentPolicy::ClampStrings(InstrumentPolicy::InstrumentType::Bass, 8) == 6,
		"changing type clamps the old string count");
	std::string invalidStrings = encoded;
	const auto stringsAt = invalidStrings.find("strings=") + 8;
	invalidStrings.replace(stringsAt, 1, "5");
	Check(!InstrumentPolicy::Parse(invalidStrings, restored), "guitar five-string file is rejected");
	Check(InstrumentPolicy::PositionCount(InstrumentPolicy::SwitchType::ThreeWay) == 3
		&& InstrumentPolicy::PositionCount(InstrumentPolicy::SwitchType::FiveWay) == 5,
		"switch type selects the position count");
	Check(InstrumentPolicy::PositionName(InstrumentPolicy::SwitchType::FiveWay, 0) == "Neck"
		&& InstrumentPolicy::PositionName(InstrumentPolicy::SwitchType::FiveWay, 4) == "Bridge"
		&& InstrumentPolicy::PositionName(InstrumentPolicy::SwitchType::ThreeWay, 1) == "Middle",
		"switch positions map left to right");
	Check(InstrumentPolicy::ClampPosition(InstrumentPolicy::SwitchType::ThreeWay, 4) == 2,
		"position index stays inside the active switch");

	auto selection = InstrumentPolicy::DefaultFile();
	selection.instruments.emplace_back(InstrumentPolicy::Instrument{ .name = "Bass" });
	InstrumentPolicy::SelectPrevious(selection);
	Check(selection.selected == 1, "previous selection wraps");
	InstrumentPolicy::SelectNext(selection);
	Check(selection.selected == 0, "next selection wraps");
	selection.selected = 1;
	Check(InstrumentPolicy::DeleteSelected(selection) && selection.instruments.size() == 1
		&& selection.selected == 0,
		"deleting the selected profile keeps a valid selection");
	Check(InstrumentPolicy::DeleteSelected(selection) && selection.instruments.empty()
		&& selection.selected == 0,
		"deleting the final profile is permitted");

	std::string emptyFloat = encoded;
	const auto median = emptyFloat.find("median=");
	emptyFloat.erase(median + 7, emptyFloat.find('\n', median) - median - 7);
	Check(!InstrumentPolicy::Parse(emptyFloat, restored), "empty float is rejected");
	Check(restored.instruments.size() == 1 && restored.instruments[0].name == instrument.name,
		"failed parsing leaves the previous file intact");
	std::string malformedName = encoded;
	const auto name = malformedName.find("name=") + 5;
	malformedName.replace(name, malformedName.find('\n', name) - name, "%Q0");
	Check(!InstrumentPolicy::Parse(malformedName, restored), "bad escape in complete file is rejected");
	Check(!InstrumentPolicy::DeleteSelected(selection), "empty profile cannot be deleted");

	InstrumentPolicy::ProfileFile empty{};
	Check(InstrumentPolicy::Parse("schema=1\nselected=0\ncount=0\n", empty)
		&& empty.instruments.empty(), "independent empty fixture parses");
	Check(InstrumentPolicy::Parse("schema=1\r\nselected=0\r\ncount=0\r\n", empty),
		"Windows newlines parse");
	Check(InstrumentPolicy::AddInstrument(empty) && empty.selected == 0,
		"adding selects the new profile");
	Check(InstrumentPolicy::RenameSelected(empty, "Tele") && empty.instruments[0].name == "Tele",
		"rename keeps a valid name");
	Check(!InstrumentPolicy::RenameSelected(empty, "") && empty.instruments[0].name == "Tele",
		"empty rename preserves the previous name");
	Check(!InstrumentPolicy::RenameSelected(empty, " \t ") && empty.instruments[0].name == "Tele",
		"whitespace-only rename preserves the previous name");
	empty.instruments.resize(InstrumentPolicy::kMaximumProfiles);
	Check(!InstrumentPolicy::AddInstrument(empty), "profile limit rejects an extra instrument");
	auto& switching = empty.instruments[0];
	switching.positions[2].calibrated = true;
	InstrumentPolicy::SetSwitch(switching, switching.pickupSwitch);
	Check(switching.positions[2].calibrated, "unchanged switch preserves calibration");
	InstrumentPolicy::SetSwitch(switching, InstrumentPolicy::SwitchType::ThreeWay);
	Check(switching.positions[1].calibrated, "Middle follows the physical pickup to three-way");

	{
		InstrumentPolicy::ProfileFile file{};
		file.instruments.emplace_back();
		auto& guitar = file.instruments[0];
		for (std::size_t i = 0; i < guitar.positions.size(); ++i) {
			guitar.positions[i] = instrument.positions[4];
			guitar.positions[i].timestamp += static_cast<std::int64_t>(i);
			guitar.positions[i].levelDb += static_cast<float>(i);
		}
		const auto original = InstrumentPolicy::Serialize(file);

		InstrumentPolicy::SetSwitch(guitar, InstrumentPolicy::SwitchType::ThreeWay);
		InstrumentPolicy::ProfileFile loaded{};
		Check(InstrumentPolicy::Parse(InstrumentPolicy::Serialize(file), loaded),
			"three-way persists all five saved positions");
		InstrumentPolicy::SetSwitch(loaded.instruments[0], InstrumentPolicy::SwitchType::FiveWay);
		Check(InstrumentPolicy::Serialize(loaded) == original,
			"five to three to five preserves every saved field including hidden positions");

		for (std::size_t i = 0; i < 3; ++i) {
			auto measured = instrument.positions[4];
			measured.timestamp += 100 + static_cast<std::int64_t>(i);
			measured.levelDb += 10.0f + static_cast<float>(i);
			Check(InstrumentPolicy::StoreCalibration(file, 0, i, measured), "store a three-way calibration");
		}
		Check(!InstrumentPolicy::StoreCalibration(file, 0, 3, instrument.positions[4]),
			"three-way rejects a fourth calibration position");
		const auto threeWay = InstrumentPolicy::Serialize(file);
		InstrumentPolicy::SetSwitch(guitar, InstrumentPolicy::SwitchType::FiveWay);
		for (std::size_t i = 0; i < 3; ++i) {
			const auto& mapped = guitar.positions[i * 2];
			Check(mapped.calibrated
				&& mapped.timestamp == instrument.positions[4].timestamp + 100 + static_cast<std::int64_t>(i)
				&& mapped.levelDb == instrument.positions[4].levelDb + 10.0f + static_cast<float>(i),
				"three-way calibrations appear at five-way Neck Middle and Bridge");
		}
		Check(guitar.positions[1].timestamp == instrument.positions[4].timestamp + 1
			&& guitar.positions[3].timestamp == instrument.positions[4].timestamp + 3,
			"fresh three-way calibrations preserve both hidden combinations");
		InstrumentPolicy::SetSwitch(guitar, InstrumentPolicy::SwitchType::ThreeWay);
		Check(InstrumentPolicy::Serialize(file) == threeWay, "three to five to three preserves every saved field");
	}

	using CalibrationStage = InstrumentPolicy::CalibrationStage;
	unsigned idleTicks = 0;
	bool startedEarly = false;
	for (unsigned tick = 0; tick < 59; ++tick)
		startedEarly = InstrumentPolicy::ReadyForCalibration(true, CalibrationStage::Armed, true, 0x12, false, idleTicks) || startedEarly;
	Check(!startedEarly && idleTicks == 59, "armed launcher waits for sixty idle ticks");
	Check(InstrumentPolicy::ReadyForCalibration(true, CalibrationStage::Armed, true, 0x12, false, idleTicks),
		"armed idle main menu starts calibration");
	Check(!InstrumentPolicy::ReadyForCalibration(true, CalibrationStage::Idle, true, 0x12, false, idleTicks)
		&& idleTicks == 0, "boot without a chip click never launches");
	idleTicks = 59;
	Check(!InstrumentPolicy::ReadyForCalibration(true, CalibrationStage::Armed, true, 0x12, true, idleTicks)
		&& idleTicks == 0, "existing game dialog blocks and resets the wait");
	idleTicks = 59;
	Check(!InstrumentPolicy::ReadyForCalibration(true, CalibrationStage::Armed, true, 0x11, false, idleTicks)
		&& idleTicks == 0, "busy main menu blocks and resets the wait");
	idleTicks = 59;
	Check(!InstrumentPolicy::ReadyForCalibration(true, CalibrationStage::Armed, false, 0x12, false, idleTicks)
		&& idleTicks == 0, "unreadable menu blocks and resets the wait");
	idleTicks = 59;
	Check(!InstrumentPolicy::ReadyForCalibration(false, CalibrationStage::Armed, true, 0x12, false, idleTicks)
		&& idleTicks == 0, "disabled calibration never launches");
	Check(!InstrumentPolicy::ReadyForCalibration(true, CalibrationStage::Launching, true, 0x12, false, idleTicks),
		"consumed click cannot launch again");
	Check(!InstrumentPolicy::UsesInstrumentOffset(CalibrationStage::Idle)
		&& !InstrumentPolicy::UsesInstrumentOffset(CalibrationStage::Armed)
		&& InstrumentPolicy::UsesInstrumentOffset(CalibrationStage::Measuring)
		&& InstrumentPolicy::UsesInstrumentOffset(CalibrationStage::Captured),
		"instrument offset affects only the clicked run and its final saves");
	auto results = InstrumentPolicy::DefaultFile();
	InstrumentPolicy::AddInstrument(results);
	results.selected = 0;
	Check(InstrumentPolicy::StoreCalibration(results, 1, 4, instrument.positions[4])
		&& results.instruments[1].positions[4].calibrated
		&& !results.instruments[0].positions[4].calibrated
		&& !results.instruments[1].positions[0].calibrated,
		"result goes to the clicked instrument and position, independently of selection");
	Check(!InstrumentPolicy::StoreCalibration(results, 1, 4, {})
		&& results.instruments[1].positions[4].timestamp == instrument.positions[4].timestamp,
		"incomplete result preserves a previous calibration");
	Check(!InstrumentPolicy::StoreCalibration(results, 2, 0, instrument.positions[4]),
		"missing target cannot receive a result");
	results.instruments[0].pickupSwitch = InstrumentPolicy::SwitchType::ThreeWay;
	Check(!InstrumentPolicy::StoreCalibration(results, 0, 4, instrument.positions[4]),
		"result cannot enter a position outside the switch");
	InstrumentPolicy::ProfileFile resultReload{};
	Check(InstrumentPolicy::Parse(InstrumentPolicy::Serialize(results), resultReload)
		&& resultReload.instruments[1].positions[4].savedFloorDb == instrument.positions[4].savedFloorDb
		&& resultReload.instruments[1].positions[4].levelDb == instrument.positions[4].levelDb
		&& resultReload.instruments[1].positions[4].hasSnr,
		"captured result values survive a file round trip");

	InstrumentPolicy::PositionResult steady{ true, true, -80.0f, -77.0f, 3.0f, -77.0f, -20.0f, 50.0f, 1 };
	Check(InstrumentPolicy::SustainHoldPosition(steady) == 35.0f, "steady noise with SNR 50 uses 35");
	auto noisy = steady;
	noisy.jitterDb = 3.01f;
	Check(InstrumentPolicy::SustainHoldPosition(noisy) == 40.0f, "P99 noise rule selects 40");
	noisy = steady;
	noisy.snrDb = 49.99f;
	Check(InstrumentPolicy::SustainHoldPosition(noisy) == 40.0f, "SNR below 50 selects 40");
	noisy.hasSnr = false;
	Check(InstrumentPolicy::SustainHoldPosition(noisy) == 35.0f, "unavailable SNR does not imply noisy input");
	noisy.jitterDb = 4.0f;
	Check(InstrumentPolicy::SustainHoldPosition(noisy) == 40.0f, "P99 rule works without SNR");
	noisy.calibrated = false;
	Check(InstrumentPolicy::SustainHoldPosition(noisy) == 35.0f, "uncalibrated position uses 35");
	results.instruments[1].positions[0] = steady;
	noisy.calibrated = true;
	results.instruments[1].positions[4] = noisy;
	InstrumentPolicy::ProfileFile sustainReload{};
	Check(InstrumentPolicy::Parse(InstrumentPolicy::Serialize(results), sustainReload)
		&& InstrumentPolicy::SustainHoldPosition(sustainReload.instruments[1].positions[0]) == 35.0f
		&& InstrumentPolicy::SustainHoldPosition(sustainReload.instruments[1].positions[4]) == 40.0f,
		"selected positions retain distinct sustain thresholds after restart");

	using InstrumentPolicy::DecideApply;
	InstrumentPolicy::PositionResult measured{ true, true, -80.0f, -77.0f, 3.0f, -77.0f, -20.0f, 50.0f, 1 };
	measured.hasGain = true;
	measured.inputGain = -7.789f;
	const auto fresh = DecideApply(measured, 0, true, -90.0f, true, 0.1f);
	Check(fresh.available && fresh.writeFloor && fresh.writeGain
		&& std::fabs(fresh.floorDb - -77.0f) < 0.001f && fresh.gain == -7.789f,
		"calibrated position applies its floor and gain");
	const auto same = DecideApply(measured, 0, true, fresh.floorDb, true, -7.789f);
	Check(same.available && !same.writeFloor && !same.writeGain, "matching profile is a no-op");
	const auto louder = DecideApply(measured, 5, true, fresh.floorDb, true, -7.789f);
	Check(louder.writeFloor && !louder.writeGain && std::fabs(louder.floorDb - -72.0f) < 0.001f,
		"gate offset recomputes the floor to apply");
	const auto unknown = DecideApply(measured, 0, false, 0.0f, false, 0.0f);
	Check(unknown.writeFloor && unknown.writeGain, "unreadable profile values are written");
	InstrumentPolicy::PositionResult uncalibrated{};
	Check(!DecideApply(uncalibrated, 0, true, -90.0f, true, 0.1f).available, "uncalibrated position changes nothing");
	InstrumentPolicy::PositionResult noGain = measured;
	noGain.hasGain = false;
	Check(!DecideApply(noGain, 0, true, -90.0f, true, 0.1f).available, "result without a stored gain changes nothing");
	InstrumentPolicy::PositionResult badGain = measured;
	badGain.inputGain = 40.0f;
	Check(!DecideApply(badGain, 0, true, -90.0f, true, 0.1f).available, "out of range gain is not applied");
	Check(std::string(InstrumentPolicy::FloorKey(true)) == "NoiseFloorBass"
		&& std::string(InstrumentPolicy::FloorKey(false)) == "NoiseFloor"
		&& std::string(InstrumentPolicy::GainKey(true)) == "InputVolumeCalibrationBass"
		&& std::string(InstrumentPolicy::GainKey(false)) == "InputVolumeCalibration",
		"class selects the bass or guitar property keys");
	InstrumentPolicy::ProfileFile gainFile{};
	gainFile.instruments.emplace_back();
	gainFile.instruments[0].positions[2] = measured;
	InstrumentPolicy::ProfileFile gainBack{};
	Check(InstrumentPolicy::Parse(InstrumentPolicy::Serialize(gainFile), gainBack)
		&& gainBack.instruments[0].positions[2].hasGain && std::fabs(gainBack.instruments[0].positions[2].inputGain - -7.789f) < 0.0001f,
		"stored gain survives a file round trip");
	std::string oldFile = InstrumentPolicy::Serialize(gainFile);
	for (const char* key : { "hasGain=", ".gain=" })
		for (std::size_t at; (at = oldFile.find(key)) != std::string::npos;) {
			const std::size_t start = oldFile.rfind('\n', at) + 1;
			oldFile.erase(start, oldFile.find('\n', at) - start + 1);
		}
	Check(InstrumentPolicy::Parse(oldFile, gainBack) && !gainBack.instruments[0].positions[2].hasGain,
		"file without gain keys loads without a gain");

	InstrumentPolicy::ProfileFile gateFile{};
	gateFile.instruments.resize(2);
	gateFile.instruments[0].hysteresisDb = 0;
	gateFile.instruments[0].holdMs = 0;
	gateFile.instruments[1].hysteresisDb = 12;
	gateFile.instruments[1].holdMs = 1000;
	InstrumentPolicy::ProfileFile gateBack{};
	const auto gateText = InstrumentPolicy::Serialize(gateFile);
	Check(InstrumentPolicy::Parse(gateText, gateBack)
		&& gateBack.instruments[0].hysteresisDb == 0 && gateBack.instruments[0].holdMs == 0
		&& gateBack.instruments[1].hysteresisDb == 12 && gateBack.instruments[1].holdMs == 1000,
		"gate parameters round trip independently per instrument, including boundaries");
	std::string legacyGate = gateText;
	for (const char* key : { ".hysteresisDb=", ".holdMs=" })
		for (std::size_t at; (at = legacyGate.find(key)) != std::string::npos;) {
			const std::size_t start = legacyGate.rfind('\n', at) + 1;
			legacyGate.erase(start, legacyGate.find('\n', at) - start + 1);
		}
	Check(InstrumentPolicy::Parse(legacyGate, gateBack)
		&& gateBack.instruments[0].hysteresisDb == 2 && gateBack.instruments[0].holdMs == 100
		&& gateBack.instruments[1].hysteresisDb == 2 && gateBack.instruments[1].holdMs == 100,
		"old files load default gate parameters");
	for (const char* invalid : { "hysteresisDb=-1", "hysteresisDb=13", "hysteresisDb=", "holdMs=-1", "holdMs=1001", "holdMs=nan" }) {
		const std::string field(invalid);
		const std::string key = "instrument.0." + field.substr(0, field.find('=') + 1);
		auto malformed = gateText;
		const auto start = malformed.find(key);
		malformed.replace(start, malformed.find('\n', start) - start, "instrument.0." + field);
		InstrumentPolicy::ProfileFile fallback{};
		const bool hysteresisField = field[1] == 'y';
		Check(InstrumentPolicy::Parse(malformed, fallback)
			&& fallback.instruments[0].hysteresisDb == (hysteresisField ? 2 : 0)
			&& fallback.instruments[0].holdMs == (hysteresisField ? 0 : 100)
			&& fallback.instruments[1].hysteresisDb == 12 && fallback.instruments[1].holdMs == 1000,
			"invalid gate parameters fall back to defaults without touching other keys");
	}

	{
		InstrumentPolicy::Instrument piezo{};
		piezo.piezo = true;
		piezo.pickupSwitch = InstrumentPolicy::SwitchType::ThreeWay;
		Check(InstrumentPolicy::ActivePosition(piezo, 0) == 1 && InstrumentPolicy::ActivePosition(piezo, 2) == 1,
			"piezo on a three-way switch uses the Middle slot");
		piezo.pickupSwitch = InstrumentPolicy::SwitchType::FiveWay;
		Check(InstrumentPolicy::ActivePosition(piezo, 0) == 2 && InstrumentPolicy::ActivePosition(piezo, 4) == 2,
			"piezo on a five-way switch uses the Mid slot");
		piezo.piezo = false;
		Check(InstrumentPolicy::ActivePosition(piezo, 4) == 4,
			"a passive pickup keeps the selected five-way position");
	}
	{
		auto file = InstrumentPolicy::DefaultFile();
		auto& piezo = file.instruments[0];
		piezo.piezo = true;
		const auto calibrated = instrument.positions[4];
		Check(InstrumentPolicy::StoreCalibration(file, 0, 2, calibrated) && piezo.positions[2].calibrated,
			"piezo stores its Mid slot on a five-way switch");
		Check(!InstrumentPolicy::StoreCalibration(file, 0, 0, calibrated) && !piezo.positions[0].calibrated,
			"piezo refuses the Neck slot");
		piezo.pickupSwitch = InstrumentPolicy::SwitchType::ThreeWay;
		Check(InstrumentPolicy::StoreCalibration(file, 0, 1, calibrated) && piezo.positions[1].calibrated,
			"piezo stores the Middle slot on a three-way switch");
		Check(!InstrumentPolicy::StoreCalibration(file, 0, 2, calibrated),
			"piezo on three-way refuses the five-way Mid slot");
	}
	{
		InstrumentPolicy::ProfileFile file{};
		file.instruments.emplace_back();
		auto& piezo = file.instruments[0];
		piezo.piezo = true;
		for (std::size_t i = 0; i < piezo.positions.size(); ++i) {
			piezo.positions[i] = instrument.positions[4];
			piezo.positions[i].timestamp += static_cast<std::int64_t>(i);
		}
		const auto original = InstrumentPolicy::Serialize(file);
		InstrumentPolicy::SetSwitch(piezo, InstrumentPolicy::SwitchType::ThreeWay);
		Check(piezo.pickupSwitch == InstrumentPolicy::SwitchType::ThreeWay,
			"piezo switch type changes");
		bool unmoved = true;
		for (std::size_t i = 0; i < piezo.positions.size(); ++i)
			unmoved = unmoved && piezo.positions[i].timestamp == instrument.positions[4].timestamp + static_cast<std::int64_t>(i);
		Check(unmoved, "piezo switch change keeps every slot in place");
		InstrumentPolicy::SetSwitch(piezo, InstrumentPolicy::SwitchType::FiveWay);
		Check(InstrumentPolicy::Serialize(file) == original, "piezo switch five to three to five preserves every field");
	}
	{
		InstrumentPolicy::ProfileFile file{};
		file.instruments.emplace_back();
		auto& choice = file.instruments[0];
		for (std::size_t i = 0; i < choice.positions.size(); ++i)
			choice.positions[i] = instrument.positions[4];
		const auto original = InstrumentPolicy::Serialize(file);
		InstrumentPolicy::CyclePickup(choice, 1);
		Check(choice.pickups == InstrumentPolicy::PickupType::Active && !choice.piezo, "passive steps to active");
		InstrumentPolicy::CyclePickup(choice, 1);
		Check(choice.piezo, "active steps to piezo");
		Check(choice.pickups == InstrumentPolicy::PickupType::Active, "piezo keeps the last non-piezo pickup");
		Check(InstrumentPolicy::Serialize(file) != original, "piezo is saved as its own key");
		InstrumentPolicy::CyclePickup(choice, 1);
		Check(!choice.piezo && choice.pickups == InstrumentPolicy::PickupType::Passive, "piezo wraps to passive");
		Check(InstrumentPolicy::Serialize(file) == original,
			"cycling back to passive keeps all five saved slots");
		InstrumentPolicy::CyclePickup(choice, -1);
		Check(choice.piezo, "backward from passive reaches piezo");
	}
	{
		InstrumentPolicy::ProfileFile file{};
		file.instruments.emplace_back();
		file.instruments[0].piezo = true;
		file.instruments[0].positions[2] = instrument.positions[4];
		const auto text = InstrumentPolicy::Serialize(file);
		Check(text.find("instrument.0.pickups=0\n") != std::string::npos, "piezo keeps pickups at the last non-piezo value");
		Check(text.find("instrument.0.piezo=1\n") != std::string::npos, "piezo is written under its own key");
		Check(text.find("pickups=2") == std::string::npos, "pickups 2 is never written");
		InstrumentPolicy::ProfileFile back{};
		Check(InstrumentPolicy::Parse(text, back) && back.instruments[0].piezo
			&& back.instruments[0].pickups == InstrumentPolicy::PickupType::Passive
			&& back.instruments[0].positions[2].calibrated, "piezo round trips through the profile file");

		file.instruments[0].pickups = InstrumentPolicy::PickupType::Active;
		const auto activeText = InstrumentPolicy::Serialize(file);
		Check(activeText.find("instrument.0.pickups=1\n") != std::string::npos
			&& activeText.find("instrument.0.piezo=1\n") != std::string::npos, "piezo over active writes pickups 1 and the piezo key");

		const auto dropLine = [](std::string value, const std::string& key) {
			const auto at = value.find(key);
			value.erase(at, value.find('\n', at) - at + 1);
			return value;
		};
		InstrumentPolicy::ProfileFile older{};
		Check(InstrumentPolicy::Parse(dropLine(text, "instrument.0.piezo="), older) && !older.instruments[0].piezo
			&& older.instruments[0].pickups == InstrumentPolicy::PickupType::Passive,
			"a file without the piezo key reads as non-piezo");
		Check(InstrumentPolicy::Parse(dropLine(activeText, "instrument.0.piezo="), older) && !older.instruments[0].piezo
			&& older.instruments[0].pickups == InstrumentPolicy::PickupType::Active,
			"an active file without the piezo key reads as non-piezo active");

		std::string badKey = text;
		badKey.replace(badKey.find("piezo=1"), 7, "piezo=2");
		Check(!InstrumentPolicy::Parse(badKey, back), "a piezo value other than 0 or 1 is rejected");
		std::string unknown = text;
		unknown.replace(unknown.find("pickups=0"), 9, "pickups=3");
		Check(!InstrumentPolicy::Parse(unknown, back), "an unknown pickup value is rejected");

		std::string legacy = dropLine(text, "instrument.0.piezo=");
		legacy.replace(legacy.find("pickups=0"), 9, "pickups=2");
		InstrumentPolicy::ProfileFile rewritten{};
		Check(InstrumentPolicy::Parse(legacy, rewritten) && rewritten.instruments[0].piezo
			&& rewritten.instruments[0].pickups == InstrumentPolicy::PickupType::Passive
			&& rewritten.instruments[0].positions[2].calibrated,
			"a pickups 2 file from the previous build reads as piezo");
		const auto resaved = InstrumentPolicy::Serialize(rewritten);
		Check(resaved.find("pickups=2") == std::string::npos && resaved.find("instrument.0.pickups=0\n") != std::string::npos
			&& resaved.find("instrument.0.piezo=1\n") != std::string::npos,
			"a pickups 2 file is rewritten as pickups 0 with the piezo key");
		Check(std::string(InstrumentPolicy::PickupName(rewritten.instruments[0])) == "Piezo",
			"piezo is named Piezo in the panel");
	}

	return failures == 0 ? 0 : 1;
}
