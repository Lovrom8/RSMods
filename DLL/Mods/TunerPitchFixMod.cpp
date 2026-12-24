#include "../stdafx.h"
#include "TunerPitchFixMod.hpp"
#include "../DetectionAccuracyPolicy.hpp"
#include "../DetectionSitePatch.hpp"

#include <stdexcept>

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;
namespace Policy = DetectionAccuracyPolicy;

namespace {
	constexpr char kEnabled[] = "TunerPitchFixEnabled";
	constexpr char kTag[] = "TUNER PITCH";

	DetectionSitePatch patch;
}

SettingDefs TunerPitchFixMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Fix Sharp Tuner Reading")
			.Default("on")
			.Hint("The game's pitch detector reads up to one step too sharp: about 4 cents on the low strings and up "
				"to about 12 on the high ones. This corrects it, so the tuner shows the pitch the string has.")
			.Heading(Framework::SettingHeading::Tuning),
	};
}

bool TunerPitchFixMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);
}

void TunerPitchFixMod::OnEnabled(ModContext&) {
	const unsigned char fixed[]{ Policy::kPeakIndexFixed };
	if (!patch.Install(kTag, "peak second interval", SeptSites::kPeakSecondInterval, LnpSites::kPeakSecondInterval,
		Policy::kPeakIndexOffset, fixed))
		throw std::runtime_error("Tuner pitch fix could not be installed");
	LOG_INFO("(" << kTag << ") Installed" << std::endl);
}

void TunerPitchFixMod::OnDisabled(ModContext&) {
	if (!patch.Restore(kTag))
		throw std::runtime_error("Tuner pitch fix: the game's code could not be put back");
	LOG_INFO("(" << kTag << ") Restored" << std::endl);
}

static Framework::ModRegistrar<TunerPitchFixMod> _tunerPitchFixModReg;
