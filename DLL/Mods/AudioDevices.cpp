#include "../stdafx.h"
#include "AudioDevices.hpp"
#include "../SitePatchGroup.hpp"
#include "../Utf8.hpp"
#include "../VersioningStruct.h"

namespace {
	using namespace Framework::InstructionPatch;
	using namespace SitePatch;
	// Sample-rate patches are installed from MainThread and stay owned for the process lifetime.
	std::vector<std::unique_ptr<PatchedSiteGroup>> retainedSiteGroups;

	// Resolved once before installing the hooks; read-only on the audio/render path.
	std::uintptr_t sampleRateRequirementContinuation = 0;
	std::uintptr_t sampleRateDivZeroContinuation = 0;
}

/// <summary>
/// Setup active microphones map with all the available microphones and their respective IDs.
/// </summary>
void AudioDevices::SetupMicrophones() {
	activeMicrophones.clear();

	HRESULT coInit = CoInitialize(NULL);

	if (coInit != S_OK) {
		LOG_ERROR("Unable to get microphone volume. CoInitialize is not S_OK. Returned ");
		switch (coInit) {
		case (S_FALSE):
			LOG_NOHEAD("S_FALSE" << std::endl);
			break;
		case (RPC_E_CHANGED_MODE):
			LOG_NOHEAD("RPC_E_CHANGED_MODE" << std::endl);
			break;
		default: // Non-documented error.
			LOG_NOHEAD("NOT DOCUMENTED!" << std::endl);
			break;
		}
		return;
	}

	IMMDeviceEnumerator* deviceEnumerator = NULL;
	HRESULT coCI = CoCreateInstance(__uuidof(MMDeviceEnumerator), NULL, CLSCTX_INPROC_SERVER, __uuidof(IMMDeviceEnumerator), (LPVOID*)&deviceEnumerator);

	// Check response of CoCreateInstance
	if (coCI != S_OK) {
		LOG_ERROR("Unable to get microphone volume. CoCreateInstance is not S_OK. Returned ");
		switch (coCI) {
		case (REGDB_E_CLASSNOTREG):
			LOG_NOHEAD("REGDB_E_CLASSNOTREG" << std::endl);
			break;
		case (CLASS_E_NOAGGREGATION):
			LOG_NOHEAD("CLASS_E_NOAGGREGATION" << std::endl);
			break;
		case (E_NOINTERFACE):
			LOG_NOHEAD("E_NOINTERFACE" << std::endl);
			break;
		case (E_POINTER):
			LOG_NOHEAD("E_POINTER" << std::endl);
			break;
		default: // Non-documented error.
			LOG_NOHEAD("NOT DOCUMENTED!" << std::endl);
			break;
		}

		return;
	}

	if (!deviceEnumerator) {
		LOG_ERROR("CoCreateInstance failed while setting up microphones. DeviceEnumerator is null" << std::endl);
		return;
	}

	// Get the list of microphones
	IMMDeviceCollection* microphones;
	deviceEnumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &microphones);

	// Get the number of microphones in the list.
	UINT totalMicrophones = 0;
	microphones->GetCount(&totalMicrophones);

	for (UINT i = 0; i < totalMicrophones; i++) {
		// Take a microphone
		IMMDevice* selectedMicrophone;
		microphones->Item(i, &selectedMicrophone);

		// Get the list of details about the microphone
		IPropertyStore* microphoneProperties = NULL;
		selectedMicrophone->OpenPropertyStore(STGM_READ, &microphoneProperties);

		// Get the "Device Friendly Name" of the microphone.
		PROPVARIANT microphoneName;
		PropVariantInit(&microphoneName);
		microphoneProperties->GetValue(PKEY_Device_FriendlyName, &microphoneName);

		// Get the Device ID of the microphone. We use this later so we don't need to keep a pointer to the device, utilizing IMMDeviceEnumerator->GetDevice().
		LPWSTR microphoneId = NULL;
		selectedMicrophone->GetId(&microphoneId);

		// Get the UTF8 name of the microphone as the .pszVal does not return the right name, and we cannot work with ::wstrings.
		const std::string utf8MicrophoneName = ToUtf8(microphoneName.pwszVal);

		// Add the UTF8 name and the Device ID to the list of microphones that are ready to use.
		activeMicrophones.insert(std::pair<std::string, LPWSTR>(utf8MicrophoneName, microphoneId));

		PropVariantClear(&microphoneName);
		microphoneProperties->Release();
		selectedMicrophone->Release();
		microphoneId = NULL;
		microphoneProperties = NULL;
		selectedMicrophone = NULL;
	}

	microphones->Release();
	deviceEnumerator->Release();
	microphones = NULL;
	deviceEnumerator = NULL;
}


/// <summary>
/// Sets the volume of the selected microphone
/// </summary>
/// <param name="microphone"> - Name of the microphone</param>
/// <param name="volume"> - New Volume</param>
void AudioDevices::SetMicrophoneVolume(std::string microphoneName, int volume) {
	if (auto it = activeMicrophones.find(microphoneName); it != activeMicrophones.end()) {
		LPWSTR microphoneId = it->second;
		IMMDevice* microphone = NULL;

		IMMDeviceEnumerator* deviceEnumerator = NULL;
		HRESULT coCI = CoCreateInstance(__uuidof(MMDeviceEnumerator), NULL, CLSCTX_INPROC_SERVER, __uuidof(IMMDeviceEnumerator), (LPVOID*)&deviceEnumerator);

		if (coCI != S_OK) {
			LOG_ERROR("Unable to get microphone volume. CoCreateInstance is not S_OK. Returned ");
			switch (coCI) {
			case (REGDB_E_CLASSNOTREG):
				LOG_NOHEAD("REGDB_E_CLASSNOTREG" << std::endl);
				break;
			case (CLASS_E_NOAGGREGATION):
				LOG_NOHEAD("CLASS_E_NOAGGREGATION" << std::endl);
				break;
			case (E_NOINTERFACE):
				LOG_NOHEAD("E_NOINTERFACE" << std::endl);
				break;
			case (E_POINTER):
				LOG_NOHEAD("E_POINTER" << std::endl);
				break;
			default: // Non-documented error.
				LOG_NOHEAD("NOT DOCUMENTED!" << std::endl);
				break;
			}

			return;
		}

		if (!deviceEnumerator) {
			LOG_ERROR("CoCreateInstance failed while setting microphone volume. DeviceEnumerator is null" << std::endl);
			return;
		}

		// Get the microphone we want
		deviceEnumerator->GetDevice(microphoneId, &microphone);
		deviceEnumerator->Release();
		deviceEnumerator = NULL;

		if (!microphone) {
			LOG_ERROR("GetDevice failed to get a microphone in SetVolume." << std::endl);
			return;
		}

		// Get the endpoint volume
		IAudioEndpointVolume* microphoneVolume = NULL;
		microphone->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, NULL, (LPVOID*)&microphoneVolume);

		if (volume > 100)
			volume %= 100;

		microphoneVolume->SetMasterVolumeLevelScalar((float)volume / 100, NULL);

		LOG_INFO("Set volume of microphone: \"" << microphoneName << "\" to " << volume << std::endl);

		// Clean-up
		microphone->Release();
		microphoneVolume->Release();
	}
	else
	{
		LOG_ERROR("Unable to find microphone (Set volume): \"" << microphoneName << "\"" << std::endl);
	}
}

/// <summary>
/// Gets the current volume of the selected microphone
/// </summary>
/// <param name="microphone"> - Name of the microphone</param>
/// <returns>Int 0-100 of the current volume of the microphone</returns>
int AudioDevices::GetMicrophoneVolume(std::string microphoneName) {
	if (auto it = activeMicrophones.find(microphoneName); it != activeMicrophones.end()) {
		LPWSTR microphoneId = it->second;
		IMMDevice* microphone = NULL;

		IMMDeviceEnumerator* deviceEnumerator = NULL;
		HRESULT coCI = CoCreateInstance(__uuidof(MMDeviceEnumerator), NULL, CLSCTX_INPROC_SERVER, __uuidof(IMMDeviceEnumerator), (LPVOID*)&deviceEnumerator);

		if (coCI != S_OK) {
			LOG_ERROR("Unable to get microphone volume. CoCreateInstance is not S_OK. Returned ");
			switch (coCI) {
			case (REGDB_E_CLASSNOTREG):
				LOG_NOHEAD("REGDB_E_CLASSNOTREG" << std::endl);
				break;
			case (CLASS_E_NOAGGREGATION):
				LOG_NOHEAD("CLASS_E_NOAGGREGATION" << std::endl);
				break;
			case (E_NOINTERFACE):
				LOG_NOHEAD("E_NOINTERFACE" << std::endl);
				break;
			case (E_POINTER):
				LOG_NOHEAD("E_POINTER" << std::endl);
				break;
			default: // Non-documented error.
				LOG_NOHEAD("NOT DOCUMENTED!" << std::endl);
				break;
			}

			return 17;
		}

		if (!deviceEnumerator) {
			LOG_ERROR("CoCreateInstance failed while getting microphone volume. DeviceEnumerator is null" << std::endl);
			return 17;
		}

		// Get the microphone we want
		deviceEnumerator->GetDevice(microphoneId, &microphone);
		deviceEnumerator->Release();
		deviceEnumerator = NULL;

		if (!microphone) {
			LOG_ERROR("GetDevice failed to get a microphone in GetVolume." << std::endl);
			return 17;
		}

		// Get the endpoint volume
		IAudioEndpointVolume* microphoneVolume = NULL;
		microphone->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, NULL, (LPVOID*)&microphoneVolume);

		// Get the real volume
		float currentVolume = 0.f;
		microphoneVolume->GetMasterVolumeLevelScalar(&currentVolume);

		microphone->Release();
		microphoneVolume->Release();

		return static_cast<int>(currentVolume * 100);
	}
	else
	{
		LOG_ERROR("Unable to find microphone (Get volume): \"" << microphoneName << "\"" << std::endl);
		return 17;
	}
}

/// <summary>
/// x86 ASM hook to change the sample rate requirement for audio output (headphones / speaker) devices.
/// </summary>
void __declspec(naked) hook_changeSampleRate() {
	__asm {
		mov EAX, AudioDevices::output_SampleRate
		test ESP, ESP
		jmp dword ptr [sampleRateRequirementContinuation]
	}
}

/// <summary>
/// Fixes a divide by zero crash when using a sample rate above 48000Hz / 48kHz.
/// Clamps only a zero divisor to 1 and replays the original div ebx; shr esi, 16.
/// </summary>
void __declspec(naked) hook_sampleRate_FixDivZeroCrash() {
	__asm {
		test ebx, ebx
		jnz divisorReady
		mov ebx, 1

	divisorReady:
		div ebx
		shr esi, 0x10
		jmp dword ptr [sampleRateDivZeroContinuation]
	}
}

/// <summary>
/// Reads the sample rate from output_SampleRate and tells the audio engine to approve devices with that sample rate.
/// Must be run on boot. Has no effect when run after the audio engine has initialized.
/// </summary>
void AudioDevices::ChangeOutputSampleRate() {
	const auto requirementAddress = Offsets::ptr_sampleRateRequirementAudioOutput.GetValue();
	const auto requirementContinuation = Offsets::ptr_sampleRateRequirementAudioOutput_JmpBck.GetValue();
	const auto divideAddress = Offsets::ptr_sampleRateDivZeroCrash.GetValue();
	const auto divideContinuation = Offsets::ptr_sampleRateDivZeroCrash_JmpBck.GetValue();

	std::array<std::uint8_t, 5> requirementJump{};
	std::array<std::uint8_t, 5> divideJump{};
	const bool continuationsValid = requirementContinuation != 0 && divideContinuation != 0;
	const bool jumpsBuilt = continuationsValid
		&& BuildRelativeJump(requirementAddress, reinterpret_cast<std::uintptr_t>(&hook_changeSampleRate), requirementJump)
		&& BuildRelativeJump(divideAddress, reinterpret_cast<std::uintptr_t>(&hook_sampleRate_FixDivZeroCrash), divideJump);
	if (!jumpsBuilt) {
		SitePatch::LogUnavailable("AUDIO DEVICES", "Output sample-rate hooks", "sample-rate hook address");
		return;
	}

	sampleRateRequirementContinuation = requirementContinuation;
	sampleRateDivZeroContinuation = divideContinuation;

	const auto requirements = MakeSite("sample-rate requirement", requirementAddress,
		VersionedPattern<5>{ ExactPattern(MakeBytes(0xB8, 0x80, 0xBB, 0x00, 0x00)),
			ExactPattern(MakeBytes(0xB8, 0x80, 0xBB, 0x00, 0x00)) }, requirementJump);
	const auto divide = MakeSite("sample-rate divide guard", divideAddress,
		VersionedPattern<5>{ ExactPattern(MakeBytes(0xF7, 0xF3, 0xC1, 0xEE, 0x10)),
			ExactPattern(MakeBytes(0xF7, 0xF3, 0xC1, 0xEE, 0x10)) }, divideJump);
	SitePatch::InstallRetained(retainedSiteGroups, "AUDIO DEVICES", "Output sample-rate hooks",
		CaptureSites(ReadSite, requirements, divide));
}
