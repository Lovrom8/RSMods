#include "../stdafx.h"
#include "AlternativeSampleRateMod.hpp"
#include "../GameFolderPath.hpp"

using Framework::ModContext;
using Framework::GamePhase;
using Framework::SettingDefs;
using Framework::SettingDef;
namespace Setting = Settings::Setting;

// RS_ASIO owns the engine sample rate when installed: its GameSampleRate patches output and input as one
// fail-closed transaction at this mod's hook site. Hooking first makes RS_ASIO's byte check fail, so output
// runs at this rate while input stays at 48000 and the guitar reads as unplugged. Leave the rate to RS_ASIO.
static bool RsAsioInstalled() {
	std::error_code error;
	return std::filesystem::exists(PathNextToGame(L"RS_ASIO.dll"), error);
}

// RS_ASIO treats a missing, zero or unparsable GameSampleRate as the native 48000.
static int RsAsioGameSampleRate() {
	CSimpleIniA ini;
	if (ini.LoadFile(PathNextToGame(L"RS_ASIO.ini").c_str()) < 0)
		return 48000;
	const long rate = ini.GetLongValue("Advanced", "GameSampleRate", 0);
	return rate > 0 ? static_cast<int>(rate) : 48000;
}

SettingDefs AlternativeSampleRateMod::Settings() const {
	return {
		SettingDef::Toggle(Setting::AltOutputSampleRate, "AltOutputSampleRate", "Alternative Output Sample Rate")
			.Hint("Force Rocksmith to output audio at an alternative sample rate.")
			.Heading(Framework::SettingHeading::Audio),
		SettingDef::Enum(Setting::AlternativeOutputSampleRate, "Output Sample Rate")
			.Hint("The output sample rate to use when the override is enabled.")
			.Ini("Mod Settings", "AlternativeOutputSampleRate")
			.Choices({ "44100", "48000", "88200", "96000", "176400", "192000" }, "48000")
			.WithVisibleWhen(Setting::AltOutputSampleRate)
	};
}

bool AlternativeSampleRateMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(Setting::AltOutputSampleRate);
}

// TODO: determine this is early enough in the process - this value needs to be set 
// before the audio engine starts!
void AlternativeSampleRateMod::OnInitialize(ModContext& c) {
	const int sampleRate = c.Int(Setting::AlternativeOutputSampleRate);

	if (!IsEnabled(c))
		return;

	if (RsAsioInstalled()) {
		deferToRsAsio = true;
		LOG_WARNING("[!] AltOutputSampleRate: RS_ASIO is installed and owns the sample rate ("
			<< RsAsioGameSampleRate() << " Hz, RS_ASIO.ini [Advanced] GameSampleRate); "
			<< sampleRate << " Hz from RSMods.ini is not applied" << std::endl);
		return;
	}

	if (sampleRate == 48000)
		return;

	LOG_WARNING("[!] Overriding Output Sample Rate to " << sampleRate << std::endl);

	AudioDevices::output_SampleRate = sampleRate;
	AudioDevices::ChangeOutputSampleRate();
}

// Patch the markers only during the loading phase, before the engine finishes coming up. The buffer
// checks keep it idempotent and avoid clobbering the values (5 / 2) the engine sets for itself.
void AlternativeSampleRateMod::OnTick(ModContext& c) {
	if (deferToRsAsio || c.phase != GamePhase::Loading || c.Int(Setting::AlternativeOutputSampleRate) == 48000) {
		return;
	}

	if (*(int*)Offsets::ptr_sampleRateBuffer.Get() != 5 &&
		*(int*)Offsets::ptr_sampleRateBuffer.Get() != 2) {
		*(int*)Offsets::ptr_sampleRateSize.Get() = 2;
		*(int*)Offsets::ptr_sampleRateBuffer.Get() = 128;
	}
}

static Framework::ModRegistrar<AlternativeSampleRateMod> _altSampleRateReg;
