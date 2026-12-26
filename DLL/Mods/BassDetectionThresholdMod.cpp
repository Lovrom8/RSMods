#include "../stdafx.h"
#include "BassDetectionThresholdMod.hpp"
#include "../DetectionAccuracyPolicy.hpp"
#include "../DetectionSitePatch.hpp"

#include <stdexcept>

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;
namespace Policy = DetectionAccuracyPolicy;

namespace {
	constexpr char kEnabled[] = "BassDetectionThresholdEnabled";
	constexpr char kNote[] = "BassDetectionThreshold";
	constexpr char kTag[] = "BASS THRESHOLD";

	DetectionSitePatch patch;
	int installedNote = 0;

	// The threshold is one constant that three loads read: the precision tuner's bass check, the check on the note
	// history and the calibration meter. All three are checked, so the constant is never changed for another reader.
	bool ReadersMatch() {
		const bool precision = GameVersion::CheckedSite(kTag, "precision check", SeptSites::kBassThresholdPrecisionRead,
			LnpSites::kBassThresholdPrecisionRead) != 0;
		const bool history = GameVersion::CheckedSite(kTag, "history check", SeptSites::kBassThresholdHistoryRead,
			LnpSites::kBassThresholdHistoryRead) != 0;
		const bool calibration = GameVersion::CheckedSite(kTag, "calibration check",
			SeptSites::kBassThresholdCalibrationRead, LnpSites::kBassThresholdCalibrationRead) != 0;
		return precision && history && calibration;
	}

	void Install(const ModContext& c) {
		const int note = Policy::ClampBassThreshold(c.Int(kNote));
		const auto bytes = Policy::BassThresholdBytes(note);
		if (!ReadersMatch())
			throw std::runtime_error("Bass detection threshold: a reader of the constant does not match this game build");

		if (!patch.Install(kTag, "threshold constant", SeptSites::kBassThresholdConstant, LnpSites::kBassThresholdConstant,
			0, bytes))
			throw std::runtime_error("Bass detection threshold could not be installed");

		installedNote = note;
		LOG_INFO("(" << kTag << ") Bass limit " << Policy::kStockBassThreshold << " -> " << note
			<< " (MIDI; tuner and calibration only)" << std::endl);
	}

	void Restore() {
		if (!patch.Restore(kTag))
			throw std::runtime_error("Bass detection threshold: the game's constant could not be put back");

		LOG_INFO("(" << kTag << ") Restored the stock limit " << Policy::kStockBassThreshold << std::endl);
	}
}

SettingDefs BassDetectionThresholdMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Raise Bass Detection Limit")
			.Default("off")
			.Hint("The tuner and the calibration screen only recognise a bass by notes below A1 (MIDI note 33). "
				"A bass chart written an octave up, such as an A220 chart, is above that. This raises the limit. "
				"It does not change how notes are scored in a song.")
			.Heading(Framework::SettingHeading::Practice),
		SettingDef::Numeric(kNote, "Highest bass note (MIDI)")
			.Range(Policy::kStockBassThreshold, Policy::kHighestBassThreshold)
			.Default("56")
			.Hint("MIDI note number, one above the highest string you play on a bass. 33 is the game's own limit; "
				"56 covers a four string bass written an octave up (its G string is note 55).")
			.WithVisibleWhen(kEnabled),
	};
}

bool BassDetectionThresholdMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);
}

void BassDetectionThresholdMod::OnEnabled(ModContext& c) {
	Install(c);
}

void BassDetectionThresholdMod::OnSettingsChanged(ModContext& c) {
	const bool unchanged = Policy::ClampBassThreshold(c.Int(kNote)) == installedNote;
	if (!patch.Active() || unchanged)
		return;

	Restore();
	Install(c);
}

void BassDetectionThresholdMod::OnDisabled(ModContext&) {
	Restore();
}

static Framework::ModRegistrar<BassDetectionThresholdMod> _bassDetectionThresholdModReg;
