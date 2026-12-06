#pragma once

#include "Framework/SettingsSchema.hpp"

namespace CalibrationSettings {
	inline constexpr char kResultsPopup[] = "CalibrationShowResults";

	inline Framework::SettingDef ResultsPopup() {
		return Framework::SettingDef::Toggle(kResultsPopup, kResultsPopup, "Show Calibration Results",
			"Mod Settings", "Mod Settings", "on")
			.Hint("Shows the results summary after calibration.")
			.ListedUnder("CalibrationModEnabled");
	}
}
