#include "../stdafx.h"
#include "../Framework/InstructionPatch.hpp"
#include "../InputGainPolicy.hpp"
#include "../GameFolderPath.hpp"
#include "InputGainMod.hpp"

namespace {
	constexpr char iniSection[] = "Mod Settings";
	constexpr char iniName[] = "FixClampedInputGain";

	bool SettingOn() {
		CSimpleIniA reader;
		if (reader.LoadFile(RSModsIniPath().c_str()) < 0)
			return false;
		return std::string(reader.GetValue(iniSection, iniName, "off")) == "on";
	}

	// The stack cookie global the prologues load at +7.
	constexpr uintptr_t kCookie2022 = 0x0125B240;
	constexpr uintptr_t kCookieLnpRva = 0x00E5C240;

	// Each span ends at the call to the mode and instrument key selector. Learn & Play has the same
	// bytes apart from the relocated stack cookie operand.
	template <size_t N>
	uintptr_t CheckedFunction(const char* name, uintptr_t va, uintptr_t lnpRva, std::array<uint8_t, N> bytes) {
		const uintptr_t cookie = GameVersion::IsLearnAndPlay() ? GameVersion::ModuleBase() + kCookieLnpRva : kCookie2022;
		for (size_t i = 0; i < 4; ++i)
			bytes[7 + i] = static_cast<uint8_t>(cookie >> (8 * i));
		return GameVersion::CheckedSite("INPUT GAIN", { name, va, lnpRva }, bytes.data(), nullptr, N);
	}
}

Framework::SettingDefs InputGainMod::Settings() const {
	return {
		Framework::SettingDef::Toggle(iniName, iniName, "Reset Clamped +10 dB Input Gain", iniSection, iniSection, "off")
			.Hint("Resets a +10 dB calibrated input gain back to default (-1.2 dB) at startup when the in-game override is off.\n"
				"Only enable this if calibration got stuck clipping at maximum gain. Leave off if your guitar or interface legitimately calibrates to +10 dB, or your tone will sound quiet on every launch.")
			.Heading(Framework::SettingHeading::Audio),
	};
}

void InputGainMod::OnProfileLoaded() {
	// Only the first profile load belongs to startup, and the native clear always uses player zero.
	// The hook's argument is an untyped uintptr_t the original code called a profile, so nothing is
	// read from it: gating on an unconfirmed player index would silently skip the check.
	static bool checked = false;
	if (checked)
		return;
	checked = true;

	const bool settingOn = SettingOn();
	if (!settingOn) {
		LOG_INFO("(INPUT GAIN) Startup check off" << std::endl);
		return;
	}

	using Framework::InstructionPatch::MakeBytes;
	const auto getGain = CheckedFunction("stored input gain getter", 0x00866E10, 0x00466D30, MakeBytes(
		0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x2C, 0xA1, 0x40, 0xB2, 0x25, 0x01, 0x33, 0xC5, 0x89, 0x45, 0xFC,
		0xD9, 0xEE, 0x53, 0x56, 0xD9, 0x5D, 0xE0, 0x57, 0x8B, 0xF9, 0x8D, 0x75, 0xE4, 0x89, 0x7D, 0xD8,
		0xE8, 0x1B, 0xFF, 0xFF, 0xFF));
	const auto getOverride = CheckedFunction("input gain override check", 0x00867030, 0x00466F50, MakeBytes(
		0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x38, 0xA1, 0x40, 0xB2, 0x25, 0x01, 0x33, 0xC5, 0x89, 0x45, 0xFC,
		0x56, 0x57, 0x8B, 0xF9, 0x8D, 0x75, 0xCC, 0xC6, 0x45, 0xCB, 0x00, 0xE8, 0x00, 0xFD, 0xFF, 0xFF));
	const auto clearGain = CheckedFunction("stored input gain reset", 0x008671D0, 0x004670F0, MakeBytes(
		0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x28, 0xA1, 0x40, 0xB2, 0x25, 0x01, 0x33, 0xC5, 0x89, 0x45, 0xFC,
		0x56, 0x57, 0x33, 0xFF, 0x8D, 0x75, 0xE4, 0xE8, 0x64, 0xFB, 0xFF, 0xFF));
	if (!getGain || !getOverride || !clearGain) {
		LOG_WARNING("(INPUT GAIN) Startup check unavailable on this executable" << std::endl);
		return;
	}

	// Player zero, to match the gain the native clear acts on.
	using IsOverridden = bool(__fastcall*)(unsigned int);
	const InputGainPolicy::GainReading reading{ true, InputGain::ReadPrimaryGain(getGain),
		reinterpret_cast<IsOverridden>(getOverride)(0) };
	const auto action = InputGainPolicy::Decide(reading, settingOn);
	const float displayDb = InputGainPolicy::NormalizedToDisplayDb(reading.normalized);
	const char* overrideState = reading.overrideEnabled ? "on" : "off";

	if (action == InputGainPolicy::GainAction::Clear) {
		reinterpret_cast<void(__cdecl*)()>(clearGain)();
		LOG_WARNING("(INPUT GAIN) normalized=" << reading.normalized
			<< " displayDb=" << displayDb
			<< " override=" << overrideState
			<< " action=cleared; disable FixClampedInputGain if your guitar tone sounds too quiet" << std::endl);
		return;
	}

	LOG_INFO("(INPUT GAIN) normalized=" << reading.normalized
		<< " displayDb=" << displayDb
		<< " override=" << overrideState
		<< " action=kept" << std::endl);
}

static Framework::ModRegistrar<InputGainMod> _inputGainModReg;
