#include "../stdafx.h"
#include "BugPrevention.hpp"
#include "ToneBankQueue.hpp"
#include "../MemUtil.hpp"
#include <unordered_map>
#include "../LnpSiteCheck.hpp"
#include "../SitePatchGroup.hpp"
#include "VerifiedSites.hpp"
#include "../VersioningStruct.h"
#include "../AudioOutputPolicy.hpp"
#include "../GameFolderPath.hpp"

namespace {
	using namespace Framework::InstructionPatch;
	using namespace SitePatch;
	// These startup groups are installed from MainThread and remain owned for the process lifetime.
	std::vector<std::unique_ptr<PatchedSiteGroup>> retainedSiteGroups;

	void EnsureRsAsioAudioMode() {
		const auto path = PathNextToGame(L"Rocksmith.ini");
		if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
			LOG_WARNING("(BUG PREVENTION) Rocksmith.ini not found, skipping RS_ASIO audio mode update" << std::endl);
			return;
		}

		const int exclusiveMode = static_cast<int>(GetPrivateProfileIntW(L"Audio", L"ExclusiveMode", -1, path.c_str()));
		const int ultraLowLatencyMode = static_cast<int>(GetPrivateProfileIntW(L"Audio", L"Win32UltraLowLatencyMode", -1, path.c_str()));
		const auto decision = AudioOutputPolicy::NeedsAudioModeWrite(exclusiveMode, ultraLowLatencyMode);

		// The game already read its INI, so the warning remains until next launch.
		const auto requireOne = [&](const wchar_t* key, const char* keyName, int current, bool shouldWrite) {
			if (!shouldWrite) {
				LOG_INFO("(BUG PREVENTION) Rocksmith.ini [Audio] " << keyName << " already 1" << std::endl);
				return;
			}

			if (!WritePrivateProfileStringW(L"Audio", key, L"1", path.c_str())) {
				LOG_ERROR("(BUG PREVENTION) Rocksmith.ini [Audio] " << keyName << " failed to set to 1, was "
					<< current << std::endl);
				return;
			}

			LOG_INFO("(BUG PREVENTION) Rocksmith.ini [Audio] " << keyName << " set to 1, was " << current
				<< ", takes effect next launch" << std::endl);
		};

		requireOne(L"ExclusiveMode", "ExclusiveMode", exclusiveMode, decision.exclusiveMode);
		requireOne(L"Win32UltraLowLatencyMode", "Win32UltraLowLatencyMode", ultraLowLatencyMode,
			decision.ultraLowLatencyMode);
	}

	void InstallSites(const char* action, CaptureResult captured) {
		SitePatch::InstallRetained(retainedSiteGroups, "BUG PREVENTION", action, std::move(captured));
	}
}

namespace BugPrevention {
	// A fast bank callback can finish before LoadSoundBank marks the request pending.
	// Writing pending over loaded then leaves the first gear (and main menu) waiting
	// forever. Publish the state and enqueue together under the game's existing lock.
	void PreventToneBankRace() {
		const bool lp = GameVersion::IsLearnAndPlay();
		if (!lp && !GameVersion::IsSeptember2022())
			return;

		const uintptr_t load = lp ? LnpSites::At(0x3D6330) : 0x007D58B0;
		const uintptr_t add = load + 0x1A0;
		const uintptr_t appendCall = add + 0xB2;

		// Verify the bank entry register, the sole call to AddAsyncRequest, its
		// frame layout and the locked vector push before using the saved ESI.
		if (!MemUtil::MatchesBytes(load + 0x17, MakeBytes(0x8B, 0xF0, 0x8B, 0x46, 0x04))
			|| !MemUtil::MatchesBytes(load + 0x72, MakeBytes(0xE8, 0x29, 0x01, 0x00, 0x00))
			|| !MemUtil::MatchesBytes(add, MakeBytes(0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x28))
			|| !MemUtil::MatchesBytes(add + 0x16, MakeBytes(0x53, 0x8D, 0x4D, 0xD8, 0x89, 0x55, 0xEC, 0x56))
			|| !MemUtil::MatchesBytes(add + 0xA5, MakeBytes(0xFF, 0x46, 0x1C, 0x8D, 0x4D, 0xD8,
				0x89, 0x46, 0x18, 0x51, 0x8D, 0x47, 0x5C))) {
			LOG_WARNING("(BUG PREVENTION) Tone bank queue layout mismatch" << std::endl);
			return;
		}

		ToneBankQueue::appendRequest = lp ? LnpSites::At(0x3D7DE0) : 0x007D7320;
		auto call = MakeBytes(0xE8, 0, 0, 0, 0);
		const auto displacement = reinterpret_cast<uintptr_t>(&ToneBankQueue::AppendIfPending) - (appendCall + call.size());
		memcpy(call.data() + 1, &displacement, sizeof(displacement));
		const auto enqueue = MakeSite("tone bank queue append", appendCall, VersionedPattern<5>{
			ExactPattern(MakeBytes(0xE8, 0x19, 0x18, 0x00, 0x00)),
			ExactPattern(MakeBytes(0xE8, 0x59, 0x18, 0x00, 0x00))
		}, call);

		const auto store = ExactPattern(MakeBytes(0xC7, 0x46, 0x04, 0x01, 0x00, 0x00, 0x00));
		const auto pending = MakeSite("tone bank pending state", load + 0x51, VersionedPattern<7>{ store, store },
			MakeBytes(0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90));
		InstallSites("Tone bank queue", CaptureSites(ReadSite, enqueue, pending));
	}

	void DeferDlcOwnershipQueries() {
		// Leave each LocalDLC entry unqueried so IsOwned checks it on demand.
		constexpr Framework::GameVersion::Site site{ "Init installed query", 0x008DBB74, LnpSites::kDlcInstalledCheck.rva };
		constexpr unsigned char expected[] = {
			0x50, 0x8B, 0x42, 0x1C, 0xFF, 0xD0, 0x88, 0x44, 0x24,
			0x5D, 0x8B, 0x46, 0x1C, 0xC6, 0x44, 0x24, 0x5F, 0x01
		};
		constexpr unsigned char deferred[] = {
			0x90, 0x31, 0xC0, 0x90, 0x90, 0x90, 0x88, 0x44, 0x24,
			0x5D, 0x8B, 0x46, 0x1C, 0xC6, 0x44, 0x24, 0x5F, 0x00
		};
		const uintptr_t address = GameVersion::CheckedSite("DLC OWNERSHIP", site, expected, nullptr, sizeof(expected));
		if (!address) {
			MemUtil::FailBootPatchBundle();
			return;
		}
		LOG_INFO("(DLC OWNERSHIP) Init original bytes: 50 8B 42 1C FF D0 88 44 24 5D 8B 46 1C C6 44 24 5F 01" << std::endl);
		if (!MemUtil::PatchAdr(reinterpret_cast<LPVOID>(address), deferred, sizeof(deferred)) ||
			(!MemUtil::BootPatchStaged(address) && !MemUtil::MatchesBytes(address, deferred))) {
			MemUtil::PatchAdr(reinterpret_cast<LPVOID>(address), expected, sizeof(expected));
			LOG_ERROR("(DLC OWNERSHIP) Init patch failed; original bytes "
				<< (MemUtil::MatchesBytes(address, expected) ? "restored" : "NOT restored") << std::endl);
			return;
		}
		LOG_INFO("(DLC OWNERSHIP) Init defers installed checks to IsOwned" << std::endl);
	}

	void SkipDlcStorePrefetch() {
		// The store requests its DLC information again when it opens.
		constexpr Framework::GameVersion::Site site{ "Init store prefetch", 0x008DBBEA, LnpSites::kDlcStorePrefetch.rva };
		constexpr unsigned char expected[] = { 0x50, 0x56, 0xE8, 0x1F, 0x07, 0x00, 0x00 };
		constexpr unsigned char skipped[] = { 0x50, 0x56, 0x83, 0xC4, 0x08, 0x90, 0x90 };
		const uintptr_t address = GameVersion::CheckedSite("DLC STORE", site, expected, nullptr, sizeof(expected));
		if (!address) {
			MemUtil::FailBootPatchBundle();
			return;
		}
		LOG_INFO("(DLC STORE) Init original bytes: 50 56 E8 1F 07 00 00" << std::endl);
		if (!MemUtil::PatchAdr(reinterpret_cast<LPVOID>(address), skipped, sizeof(skipped)) ||
			(!MemUtil::BootPatchStaged(address) && !MemUtil::MatchesBytes(address, skipped))) {
			MemUtil::PatchAdr(reinterpret_cast<LPVOID>(address), expected, sizeof(expected));
			LOG_ERROR("(DLC STORE) Init patch failed; original bytes "
				<< (MemUtil::MatchesBytes(address, expected) ? "restored" : "NOT restored") << std::endl);
			return;
		}
		LOG_INFO("(DLC STORE) Init skips the store prefetch; the store asks when it opens" << std::endl);
	}

	/// <summary>
	/// When the user enters a song with a buggy tone, every tone after it will not work.
	/// This mod prevents that by changing a conditional jump to a jump that always happens.
	/// So when the user encounters a broken tone, all they need to do is change the tone and the tones should start working again.
	/// </summary>
	void PreventStuckTone() {
		const auto replacement = MakeBytes(0xEB, 0x13);
		const auto site = MakeSite("stuck-tone branch", Offsets::ptr_StuckToneJmp.GetValue(), VersionedPattern<2>{
			ExactPattern(MakeBytes(0x75, 0x13)), ExactPattern(MakeBytes(0x75, 0x13))
		}, replacement);
		InstallSites("Stuck-tone guard", CaptureSites(ReadSite, site));
	}

	/// <summary>
	/// When a user has a faulty PnP (Plug-n-Play) device connected Rocksmith can crash.
	/// It crashes with a memory access violation. The following code skips over the while loop that may eventually crash.
	/// </summary>
	void PreventPnPCrash() {
		const auto firstReplacement = MakeBytes(0xE9, 0x19, 0x02, 0x00, 0x00, 0x90);
		const auto firstSite = MakeSite("Oculus/PnP first branch", Offsets::ptr_OculusCrashJmp.GetValue(), VersionedPattern<6>{
			ExactPattern(MakeBytes(0x0F, 0x83, 0x18, 0x02, 0x00, 0x00)),
			ExactPattern(MakeBytes(0x0F, 0x83, 0x18, 0x02, 0x00, 0x00))
		}, firstReplacement);
		const auto secondReplacement = MakeBytes(0x90, 0x90, 0x90, 0x90, 0x90, 0x90);
		const auto secondSite = MakeSite("PnP second branch", Offsets::ptr_PnpJmp_2.GetValue(), VersionedPattern<6>{
			ExactPattern(MakeBytes(0x0F, 0x8C, 0x9A, 0xFD, 0xFF, 0xFF)),
			ExactPattern(MakeBytes(0x0F, 0x8C, 0x9A, 0xFD, 0xFF, 0xFF))
		}, secondReplacement);
		InstallSites("PnP crash guard", CaptureSites(ReadSite, firstSite, secondSite));
	}

	/// <summary>
	/// Ubisoft lets you put almost any character in your Uplay password.
	/// However, Rocksmith does not allow some characters.
	/// This means that the user will have to change their password if they are using an invalid character, and they want to use leaderboards.
	/// Some of those invalid characters are as follows: " \ / and =
	/// This mod prevents the checks for those characters to allow the user to have more complex passwords.
	/// </summary>
	void AllowComplexPasswords() {
		const auto replacement = MakeBytes(0x90, 0x90);
		const auto passwordSite = MakeSite("password limit branch", Offsets::ptr_Password_LimitCharacters.GetValue(), VersionedPattern<2>{
			ExactPattern(MakeBytes(0x74, 0x44)), ExactPattern(MakeBytes(0x74, 0x44))
		}, replacement);
		const auto clipboardSite = MakeSite("password clipboard branch", Offsets::ptr_Password_LimitCharacters_Clipboard.GetValue(), VersionedPattern<2>{
			ExactPattern(MakeBytes(0x74, 0x1C)), ExactPattern(MakeBytes(0x74, 0x1C))
		}, replacement);
		InstallSites("Complex password checks", CaptureSites(ReadSite, passwordSite, clipboardSite));
	}

	/// <summary>
	/// Skip profile save file Steam Account Id check to allow sharing profiles without needing external tooling.
	/// </summary>
	void BypassSaveFilePlatformIdCheck() {
		if (GameVersion::IsLearnAndPlay()
			&& (Offsets::ptr_SaveFilePlatformIdCheck.Get() != LnpSites::At(LnpSites::kProfileIdCheck) + 5
				|| !LnpSites::Matches(LnpSites::kProfileIdCheck))) {
			LOG_WARNING("(PROFILE ID) Learn & Play lead-in or branch mismatch; game check retained" << std::endl);
			return;
		}
		const auto replacement = MakeBytes(0xEB, 0x2F);
		const auto site = MakeSite("profile platform-ID branch", Offsets::ptr_SaveFilePlatformIdCheck.GetValue(), VersionedPattern<2>{
			ExactPattern(MakeBytes(0x74, 0x2F)), ExactPattern(MakeBytes(0x74, 0x2F))
		}, replacement);
		InstallSites("Cross-platform profile-ID check", CaptureSites(ReadSite, site));
	}

	void __declspec(naked) advancedDisplayCrashHook()
	{
		__asm {

			cmp ECX, 0 // ECX == NULL?

			je prevAdvancedDisplayCrash // If ECX == NULL, then we need to jump to prevAdvancedDisplayCrash

			mov DL, BYTE PTR DS : [ECX + 0x4]	// The code we are overwriting to place this hook
			push EDI						// The code we are overwriting to place this hook
			MOV EDI, DWORD PTR DS : [ESI + 0xC] // The code we are overwriting to place this hook

			push offset Offsets::ptr_AdvancedDisplayCrashJmpBck
			jmp MemUtil::JumpToVersioned

			prevAdvancedDisplayCrash :
			ret							// ECX is NULL, so we need to leave this function or we will crash.
		}
	}

	/// <summary>
	/// When a user enters their Advanced Display settings, there is a tendency for Rocksmith 2014 to crash.
	/// This mod tries to prevent that by exiting the function if ECX (the memory address it is reading from) is NULL.
	/// </summary>
	void PreventAdvancedDisplayCrash() {
		std::array<std::uint8_t, 7> replacement{};
		const auto address = Offsets::ptr_AdvancedDisplayCrash.GetValue();
		if (!BuildRelativeJump(address, reinterpret_cast<std::uintptr_t>(&advancedDisplayCrashHook), replacement)) {
			SitePatch::LogUnavailable("BUG PREVENTION", "Advanced-display guard", "advanced-display hook");
			return;
		}
		const auto site = MakeSite("advanced-display hook", address, VersionedPattern<7>{
			ExactPattern(MakeBytes(0x8A, 0x51, 0x04, 0x57, 0x8B, 0x7E, 0x0C)),
			ExactPattern(MakeBytes(0x8A, 0x51, 0x04, 0x57, 0x8B, 0x7E, 0x0C))
		}, replacement);
		InstallSites("Advanced-display guard", CaptureSites(ReadSite, site));
	}


	/// <summary>
	/// Removes the game's "at least one input channel" test (the compare and its branch) from
	/// PortAudio input enumeration. Added for a crash with drivers that list unavailable devices,
	/// most likely an array sized from a channel maximum those devices leave too low; keeping them in
	/// the count avoids it. Side effect: a device with no input channels can reach device selection.
	/// It is not a null-pointer guard: the game tests the device for null before this site.
	/// </summary>
	void PreventPortAudioInDeviceCrash() {
		const auto replacement = MakeBytes(0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90);
		const auto site = MakeSite("PortAudio input guard", Offsets::ptr_PortAudioInCrash.GetValue(), VersionedPattern<10>{
			ExactPattern(MakeBytes(0x83, 0x7B, 0x0C, 0x01, 0x0F, 0x8C, 0x75, 0x02, 0x00, 0x00)),
			ExactPattern(MakeBytes(0x83, 0x7B, 0x0C, 0x01, 0x0F, 0x8C, 0x75, 0x02, 0x00, 0x00))
		}, replacement);
		InstallSites("PortAudio input guard", CaptureSites(ReadSite, site));
	}

	/// <summary>
	/// Prevention for crash caused by certain audio devices (like Voicemeter virtual cables).
	/// </summary>
	void PreventExtraAudioDevicesCrash() {
		const auto replacement = MakeBytes(0x90, 0x90, 0x90, 0x90, 0x90, 0x31, 0xC9, 0x31, 0xDB);
		const auto site = MakeSite("additional audio devices guard", Offsets::ptr_AdditionalAudioDevicesCrash.GetValue(), VersionedPattern<9>{
			ExactPattern(MakeBytes(0x8B, 0x8D, 0xC4, 0xFD, 0xFF, 0xFF, 0x8B, 0x1C, 0x81)),
			ExactPattern(MakeBytes(0x8B, 0x8D, 0xC4, 0xFD, 0xFF, 0xFF, 0x8B, 0x1C, 0x81))
		}, replacement);
		InstallSites("Additional audio devices guard", CaptureSites(ReadSite, site));
	}

	namespace {
		bool RsAsioOwnsAudioOutput() {
			if (!RsAsioInstalled())
				return false;

			CSimpleIniA ini;
			if (ini.LoadFile(PathNextToGame(L"RS_ASIO.ini").c_str()) < 0)
				return false;

			return AudioOutputPolicy::UsesAsioOutput(ini);
		}

		// Two jump-table entries, both holding the absolute address target.
		std::array<std::uint8_t, 8> EntriesTo(std::uintptr_t target) {
			std::array<std::uint8_t, 8> entries{};
			for (std::size_t i = 0; i < 4; ++i) {
				entries[i] = static_cast<std::uint8_t>(target >> (8 * i));
				entries[4 + i] = entries[i];
			}
			return entries;
		}
	}

	/// <summary>
	/// The game shows a message box at boot for each audio device it can't use exclusively, also when
	/// ExclusiveMode=0 in Rocksmith.ini asks for shared mode. Cases 5 and 6 of the sound error switch
	/// go to its exit instead; the other sound errors still show. Left alone when RS_ASIO owns the output.
	/// </summary>
	void HideAudioExclusivityWarnings() {
		if (RsAsioOwnsAudioOutput()) {
			EnsureRsAsioAudioMode();
			LOG_INFO("(BUG PREVENTION) Audio exclusivity warnings kept: RS_ASIO owns the output" << std::endl);
			return;
		}

		const std::uintptr_t switchExit = Offsets::ptr_AudioExclusivityWarningExit.GetValue();
		if (!switchExit) {
			SitePatch::LogUnavailable("BUG PREVENTION", "Audio exclusivity warnings", "sound error switch exit");
			return;
		}

		// The entries are absolute addresses, so Learn & Play's come from the live module base.
		const auto site = MakeSite("sound error cases 5 and 6", Offsets::ptr_AudioExclusivityWarningCases.GetValue(),
			VersionedPattern<8>{
				ExactPattern(MakeBytes(0x81, 0x8C, 0x78, 0x00, 0xC8, 0x8C, 0x78, 0x00)),
				ExpandLnpPattern<8>("@389981 @3899C8")
			}, EntriesTo(switchExit));
		InstallSites("Audio exclusivity warnings", CaptureSites(ReadSite, site));
	}

	void __declspec(naked) controllerAxisBoundsHook() {
		__asm {
			pushfd
			pushad
			mov eax, dword ptr [esp + 40] // First argument.
			cmp dword ptr [eax + 8], -1
			jne validControllerAxisRecord
			cmp dword ptr [eax + 4], 4
			jb validControllerAxisRecord // Unsigned comparison also rejects negative indices.
			popad
			popfd
			ret 4

		validControllerAxisRecord:
			popad
			popfd
			push ebp
			mov ebp, esp
			sub esp, 8 // Original six-byte prologue
			push offset Offsets::ptr_ControllerAxisBoundsJmpBck
			jmp MemUtil::JumpToVersioned
		}
	}

	/// <summary>
	/// Ignore controller-axis updates with indices outside the game's supported range.
	/// Button input remains available.
	/// </summary>
	void PreventControllerAxisOverflow() {
		const auto address = Offsets::ptr_ControllerAxisBounds.GetValue();
		std::array<std::uint8_t, 6> replacement{};
		if (!BuildRelativeJump(address, reinterpret_cast<std::uintptr_t>(&controllerAxisBoundsHook), replacement)) {
			SitePatch::LogUnavailable("BUG PREVENTION", "Controller-axis guard", "controller-axis hook");
			return;
		}
		const auto site = MakeSite("controller-axis hook", address, VersionedPattern<6>{
			ExactPattern(MakeBytes(0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08)),
			ExactPattern(MakeBytes(0x55, 0x8B, 0xEC, 0x83, 0xEC, 0x08))
		}, replacement);
		InstallSites("Controller-axis guard", CaptureSites(ReadSite, site));
	}

	void __stdcall LogInvalidUIInputCrash() {
		LOG_WARNING("(BUG PREVENTION) Prevented crash from invalid UI input" << std::endl);
	}

	void __declspec(naked) invalidInputTreeRootHook() {
		__asm {
			test ebx, ebx
			jz emptyInputTree
			js invalidInputTree
			cmp ebx, 0x10000
			jb invalidInputTree
			test ebx, ebx // Preserve the original TEST flags on the normal lookup path.
			push offset Offsets::ptr_InvalidInputTreeRootJmpBck
			jmp MemUtil::JumpToVersioned

		invalidInputTree:
			pushfd
			pushad
			call LogInvalidUIInputCrash
			popad
			popfd
		emptyInputTree:
			push offset Offsets::ptr_InvalidInputTreeRootEmptyJmpBck
			jmp MemUtil::JumpToVersioned
		}
	}

	/// <summary>
	/// Sign-in UI can access an invalid input root while looking up an action.
	/// Treat negative or low addresses like empty input to avoid a crash.
	/// Original report: https://discord.com/channels/238233332511539200/305406306821472257/1552076343632728065
	/// </summary>
	void PreventInvalidInputTreeRootCrash() {
		constexpr int hookLength = 8; // Replaces the original input check.
		const auto address = Offsets::ptr_InvalidInputTreeRootCheck.GetValue();
		std::array<std::uint8_t, hookLength> replacement{};
		if (!BuildRelativeJump(address, reinterpret_cast<std::uintptr_t>(&invalidInputTreeRootHook), replacement)) {
			SitePatch::LogUnavailable("BUG PREVENTION", "UI input guard", "invalid-input tree hook");
			return;
		}
		const auto site = MakeSite("invalid-input tree hook", address, VersionedPattern<hookLength>{
			ExactPattern(MakeBytes(0x85, 0xDB, 0x0F, 0x84, 0x98, 0x00, 0x00, 0x00)),
			ExactPattern(MakeBytes(0x85, 0xDB, 0x0F, 0x84, 0x98, 0x00, 0x00, 0x00))
		}, replacement);
		InstallSites("UI input guard", CaptureSites(ReadSite, site));
	}

	/// <summary>
	/// Clamps the sample count to the buffer's real capacity before it is stored.
	/// </summary>
	void __declspec(naked) calibrationSampleCountClampHook() {
		__asm {
			mov edx, dword ptr [esp + 0x10]		// The code we are overwriting to place this hook
			cmp edx, 100						// Capacity of the ring buffer, per player
			jbe keepCalibrationSampleCount
			mov edx, 100
		keepCalibrationSampleCount:
			mov dword ptr [ebx + 0x788], edx	// The code we are overwriting to place this hook

			push offset Offsets::ptr_calibrationSampleCountClampJmpBck
			jmp MemUtil::JumpToVersioned
		}
	}

	/// <summary>
	/// The input calibration screen sizes its volume averaging buffer to the current framerate (1.0 / delta time),
	/// but the buffer is a fixed 100 floats per player. Above ~100 FPS the sampler writes past the end of it, and
	/// the mean is then taken over more floats than the array holds, reading neighbouring members as if they were
	/// samples. The mean never settles in the acceptance window, so the meter never fills and calibration cannot
	/// be completed - which is why players on high refresh rate displays have to cap their framerate first.
	/// Clamping that count to the real capacity fixes both the writes and the reads. Nothing at or below 100 FPS
	/// changes; above it the averaging window just covers less time.
	/// </summary>
	void FixCalibrationSampleCount() {
		const auto address = Offsets::ptr_calibrationSampleCountClamp.GetValue();
		std::array<std::uint8_t, 10> replacement{};
		if (!BuildRelativeJump(address, reinterpret_cast<std::uintptr_t>(&calibrationSampleCountClampHook), replacement)) {
			SitePatch::LogUnavailable("BUG PREVENTION", "High-framerate calibration guard",
				"calibration sample-count hook");
			return;
		}
		const auto site = MakeSite("calibration sample-count hook", address, VersionedPattern<10>{
			ExactPattern(MakeBytes(0x8B, 0x54, 0x24, 0x10, 0x89, 0x93, 0x88, 0x07, 0x00, 0x00)),
			ExactPattern(MakeBytes(0x8B, 0x54, 0x24, 0x10, 0x89, 0x93, 0x88, 0x07, 0x00, 0x00))
		}, replacement);
		InstallSites("High-framerate calibration guard", CaptureSites(ReadSite, site));
	}

	/// <summary>
	/// Rocksmith turns an index into a JSON key ("0", "1", ...) by reading a static table of 101 strings, "0" to "100".
	/// Nothing checks the index against that size. The song options menu, manifest loading, mastery and phrase
	/// accuracy saving all index it by phrase iteration, so a song with more than 101 phrase iterations reads past the end.
	/// From 101 to 458 it reads unrelated strings, so lookups quietly use the wrong key. At 459 it reads an integer
	/// and crashes in strchr as soon as the song is picked in Learn a Song (song options menu).
	/// This builds a larger table (the original 101 pointers followed by our own strings) and points every
	/// instruction that reads the old table at the new one.
	/// </summary>
	bool ExtendIndexKeyStringTable() {
		constexpr size_t originalEntries = 101;
		constexpr size_t extendedEntries = 10000;
		static std::vector<std::string> extraKeys;
		static std::vector<const char*> extendedTable;

		const uintptr_t oldTable = Offsets::ptr_indexKeyStringTable.Get();
		const char* const* oldEntries = reinterpret_cast<const char* const*>(oldTable);

		// Make sure the address really is the table, so we never patch the wrong build.
		for (size_t i = 0; i < originalEntries; i++) {
			if (!oldEntries[i] || std::to_string(i) != oldEntries[i]) {
				LOG_ERROR("(BUG PREVENTION) Index key table not found" << std::endl);
				return false;
			}
		}

		// Find every instruction in .text that has the table address as its displacement / immediate.
		BYTE* textStart = reinterpret_cast<BYTE*>(Offsets::baseHandle) + 0x1000;
		const size_t textLength = MemUtil::GetTextSectionLength();
		std::vector<BYTE*> references;
		for (size_t i = 3; i + sizeof(uintptr_t) <= textLength; i++) {
			BYTE* hit = textStart + i;
			if (*reinterpret_cast<uintptr_t*>(hit) != oldTable)
				continue;

			const bool isIndexedMov = hit[-3] == 0x8B && (hit[-2] & 0xC7) == 0x04 && (hit[-1] & 0x07) == 0x05;	// mov r32, [index*scale + table]
			const bool isOffsetMov = hit[-2] == 0x8B && (hit[-1] & 0xC0) == 0x80 && (hit[-1] & 0x07) != 0x04;		// mov r32, [reg + table]
			const bool isTableAddress = hit[-1] == 0xA1 || hit[-1] == 0xBE;										// mov eax, [table] / mov esi, table
			if (isIndexedMov || isOffsetMov || isTableAddress)
				references.push_back(hit);
		}

		constexpr size_t expectedReferences = 82; // Same count on both builds
		if (references.size() != expectedReferences) {
			LOG_ERROR("(BUG PREVENTION) Expected " << expectedReferences << " index key table references, found " << references.size() << std::endl);
			return false;
		}

		// Keep the game's own pointers for the first 101, so nothing that compares them changes.
		extendedTable.assign(oldEntries, oldEntries + originalEntries);
		extraKeys.reserve(extendedEntries - originalEntries);
		for (size_t i = originalEntries; i < extendedEntries; i++)
			extraKeys.push_back(std::to_string(i));
		for (const std::string& key : extraKeys)
			extendedTable.push_back(key.c_str());

		const uintptr_t newTable = reinterpret_cast<uintptr_t>(extendedTable.data());
		// Every reference holds the old table address now; each is checked again as it is written.
		const auto* oldBytes = reinterpret_cast<const unsigned char*>(&oldTable);
		const auto* newBytes = reinterpret_cast<const unsigned char*>(&newTable);
		VerifiedSites::Group sites("BUG PREVENTION");
		for (BYTE* reference : references) {
			sites.PatchRaw("index key table reference", reinterpret_cast<uintptr_t>(reference),
				std::vector<unsigned char>(oldBytes, oldBytes + sizeof(oldTable)),
				std::vector<unsigned char>(newBytes, newBytes + sizeof(newTable)));
		}

		if (!sites.Install("Index key table fix"))
			return false;

		const size_t moved = references.size();
		LOG_INFO("(BUG PREVENTION) Fixed index key table overflow (" << moved << " references moved)" << std::endl);
		return true;
	}

	/// <summary>
	/// Is this JSON key something strchr can read? Out of range index keys can be small integers or random values.
	/// </summary>
	bool __stdcall IsReadableJsonKey(const char* key) {
		if (reinterpret_cast<uintptr_t>(key) < 0x10000)
			return false;

		__try {
			volatile char firstCharacter = *key;
			(void)firstCharacter;
			return true;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return false;
		}
	}

	void __stdcall LogInvalidJsonKey() {
		static int timesLogged = 0;
		if (timesLogged++ < 5)
			LOG_WARNING("(BUG PREVENTION) Skipped JSON lookup with an invalid key (song has too many phrase iterations?)" << std::endl);
	}

	void __declspec(naked) jsonFindByPathHook() {
		__asm {
			push ecx							// this
			push dword ptr [esp + 8]			// key
			call IsReadableJsonKey
			pop ecx
			test al, al
			jz invalidKey

			push ebp							// The code we are overwriting to place this hook
			mov ebp, esp						// The code we are overwriting to place this hook
			sub esp, 0x14						// The code we are overwriting to place this hook
			push offset Offsets::ptr_jsonFindByPathJmpBck
			jmp MemUtil::JumpToVersioned

		invalidKey:
			call LogInvalidJsonKey
			xor eax, eax						// Not found
			ret 4
		}
	}

	void __declspec(naked) jsonResolveByPathHook() {
		__asm {
			push ecx							// this
			push dword ptr [esp + 8]			// key
			call IsReadableJsonKey
			pop ecx
			test al, al
			jz invalidKey

			push ebp							// The code we are overwriting to place this hook
			mov ebp, esp						// The code we are overwriting to place this hook
			sub esp, 0x14						// The code we are overwriting to place this hook
			push offset Offsets::ptr_jsonResolveByPathJmpBck
			jmp MemUtil::JumpToVersioned

		invalidKey:
			call LogInvalidJsonKey
			xor eax, eax						// Not found
			ret 4
		}
	}

	/// <summary>
	/// Fallback for when the index key table can't be moved (unknown build, code changed, patch failed).
	/// Guards the two JSON path lookups the out of range keys end up in, so an unreadable key counts as "not found"
	/// instead of crashing in strchr. Songs past 101 phrase iterations still get wrong lookups, but won't crash here.
	/// </summary>
	void GuardJsonPathLookups() {
		VerifiedSites::Group sites("BUG PREVENTION");

		sites.Hook("jsonFindByPath", Offsets::ptr_jsonFindByPath, { "55 8b ec 83 ec 14" }, jsonFindByPathHook);
		sites.Hook("jsonResolveByPath", Offsets::ptr_jsonResolveByPath, { "55 8b ec 83 ec 14" }, jsonResolveByPathHook);
		sites.Check("jsonFindByPathJmpBck", Offsets::ptr_jsonFindByPathJmpBck, { "a1 40 b2 25 01", "a1 @E5C240" });
		sites.Check("jsonResolveByPathJmpBck", Offsets::ptr_jsonResolveByPathJmpBck, { "a1 40 b2 25 01", "a1 @E5C240" });

		if (sites.Install("JSON key guard"))
			LOG_WARNING("(BUG PREVENTION) Index key table not moved, using JSON key guard instead" << std::endl);
		else
			LOG_ERROR("(BUG PREVENTION) Failed index key table fix and JSON key guard" << std::endl);
	}

	/// <summary>
	/// Rocksmith turns an index into a JSON key ("0", "1", ...) with a static table that only goes up to "100".
	/// Move that table somewhere bigger. If we can't, guard the JSON lookups so bad keys don't crash the game.
	/// </summary>
	void FixIndexKeyTableOverflow() {
		if (!ExtendIndexKeyStringTable())
			GuardJsonPathLookups();
	}

	/// <summary>
	/// The lyrics renderer keeps its total glyph count in 16 bits (lyrics renderer + 0x9C), then sizes the lyrics mesh
	/// from it (4 vertices and 6 indices per glyph). A song with more than 65,535 lyric glyphs wraps the count, gets a
	/// far too small mesh, and crashes writing past it when the song starts.
	/// The next field starts at + 0xA0, so the count has room to be 32 bits. The mesh already uses 32 bit indices.
	/// This turns every 16 bit access of the count into the 32 bit one. Each is the same instruction minus the 0x66
	/// prefix (or MOVZX to MOV), with a NOP to keep the length. Every register written to it already has its top half
	/// zeroed or holds the full count, and every read is only used as a 32 bit number.
	/// </summary>
	void FixLyricsGlyphCountOverflow() {
		VerifiedSites::Group sites("BUG PREVENTION");

		// mov [eax+9C], edx
		sites.Patch("lyricsGlyphCountConstructor", Offsets::ptr_lyricsGlyphCountConstructor, { "66 89 90 9c 00 00 00" }, { 0x89, 0x90, 0x9C, 0x00, 0x00, 0x00, 0x90 });
		// mov [edi+9C], eax
		sites.Patch("lyricsGlyphCountReset", Offsets::ptr_lyricsGlyphCountReset, { "66 89 87 9c 00 00 00" }, { 0x89, 0x87, 0x9C, 0x00, 0x00, 0x00, 0x90 });
		// add [eax+9C], edx
		sites.Patch("lyricsGlyphCountAdd", Offsets::ptr_lyricsGlyphCountAdd, { "66 01 90 9c 00 00 00" }, { 0x01, 0x90, 0x9C, 0x00, 0x00, 0x00, 0x90 });
		// mov ecx, [ebx+9C]
		sites.Patch("lyricsGlyphCountPositions", Offsets::ptr_lyricsGlyphCountPositions, { "0f b7 8b 9c 00 00 00" }, { 0x8B, 0x8B, 0x9C, 0x00, 0x00, 0x00, 0x90 });
		// mov eax, [ebx+9C]
		sites.Patch("lyricsGlyphCountTexCoords0", Offsets::ptr_lyricsGlyphCountTexCoords0, { "0f b7 83 9c 00 00 00" }, { 0x8B, 0x83, 0x9C, 0x00, 0x00, 0x00, 0x90 });
		// mov eax, [ebx+9C]
		sites.Patch("lyricsGlyphCountTexCoords1", Offsets::ptr_lyricsGlyphCountTexCoords1, { "0f b7 83 9c 00 00 00" }, { 0x8B, 0x83, 0x9C, 0x00, 0x00, 0x00, 0x90 });
		// mov eax, [ebx+9C]
		sites.Patch("lyricsGlyphCountIndices", Offsets::ptr_lyricsGlyphCountIndices, { "0f b7 83 9c 00 00 00" }, { 0x8B, 0x83, 0x9C, 0x00, 0x00, 0x00, 0x90 });
		// cmp ecx, [ebx+9C]
		sites.Patch("lyricsGlyphCountIndexLoopStart", Offsets::ptr_lyricsGlyphCountIndexLoopStart, { "66 3b 8b 9c 00 00 00" }, { 0x3B, 0x8B, 0x9C, 0x00, 0x00, 0x00, 0x90 });
		// mov edi, [ebx+9C]
		sites.Patch("lyricsGlyphCountIndexLoop", Offsets::ptr_lyricsGlyphCountIndexLoop, { "0f b7 bb 9c 00 00 00" }, { 0x8B, 0xBB, 0x9C, 0x00, 0x00, 0x00, 0x90 });

		if (!sites.Install("Lyrics glyph count fix"))
			return;

		LOG_INFO("(BUG PREVENTION) Fixed lyrics glyph count overflow" << std::endl);
	}

	// Per phrase iteration difficulty caches. The dynamic difficulty component (+ 0x38) and the score attack difficulty
	// component (+ 0x18) each keep a fixed array of 256 ints, but the game fills one per phrase iteration with no limit. A song with more than
	// 256 phrase iterations writes over the objects after it on the heap and crashes once the song starts.
	constexpr int phraseDifficultyCapacity = 256;
	constexpr int ddPhraseDifficulties = 0x38;
	constexpr int saPhraseDifficulties = 0x18;

	/// Every phrase iteration's difficulty, for components whose song has more than fit in the object.
	std::unordered_map<uintptr_t, std::vector<int>> phraseDifficulties;

	/// 0x0043C660: the difficulty of one phrase iteration. Component in EAX, phrase iteration in ECX.
	int ComputePhraseDifficulty(uintptr_t component, int phraseIteration) {
		const uintptr_t function = Offsets::ptr_phraseDifficultyCompute.Get();
		int result;
		__asm {
			mov eax, component
			mov ecx, phraseIteration
			call function
			mov result, eax
		}
		return result;
	}

	/// Fills the cache, keeping the first 256 in the object like before and all of them on the side.
	void __stdcall FillPhraseDifficulties(uintptr_t component, int arrayOffset) {
		if (!*reinterpret_cast<uint8_t*>(component + 0x14) || !*reinterpret_cast<uint8_t*>(component + 0x15))
			return;
		const uintptr_t song = *reinterpret_cast<uintptr_t*>(*reinterpret_cast<uintptr_t*>(component + 0xC) + 0x78);
		if (!song)
			return;
		const int count = static_cast<int>(*reinterpret_cast<uintptr_t*>(song + 0x68) - *reinterpret_cast<uintptr_t*>(song + 0x64)) / 0x18;

		std::vector<int>& all = phraseDifficulties[component];
		all.assign(count > 0 ? count : 0, -1);
		for (int i = 0; i < count; i++) {
			const int difficulty = ComputePhraseDifficulty(component, i);
			all[i] = difficulty;
			if (i < phraseDifficultyCapacity)
				*reinterpret_cast<int*>(component + arrayOffset + i * 4) = difficulty;
		}
	}

	/// The cached difficulty of a phrase iteration, or -1 when there isn't one.
	int CachedPhraseDifficulty(uintptr_t component, int arrayOffset, int phraseIteration) {
		if (static_cast<uint32_t>(phraseIteration) < phraseDifficultyCapacity)
			return *reinterpret_cast<int*>(component + arrayOffset + phraseIteration * 4);
		const auto found = phraseDifficulties.find(component);
		if (phraseIteration < 0 || found == phraseDifficulties.end() || static_cast<size_t>(phraseIteration) >= found->second.size())
			return -1;
		return found->second[phraseIteration];
	}

	void __stdcall FillDDPhraseDifficulties(uintptr_t component) {
		FillPhraseDifficulties(component, ddPhraseDifficulties);
	}

	void __stdcall FillSAPhraseDifficulties(uintptr_t component) {
		FillPhraseDifficulties(component, saPhraseDifficulties);
	}

	/// Dynamic difficulty: one phrase iteration's cached difficulty.
	int __stdcall GetDDPhraseDifficulty(uintptr_t component, int phraseIteration) {
		if (!*reinterpret_cast<uint8_t*>(component + 0x14) || phraseIteration == -1)
			return 0;
		const int difficulty = CachedPhraseDifficulty(component, ddPhraseDifficulties, phraseIteration);
		return difficulty != -1 ? difficulty : 0;
	}

	/// Dynamic difficulty: one phrase iteration's cached difficulty, if there is one.
	int __stdcall ResolveDDPhraseDifficulty(uintptr_t component, int phraseIteration, int* difficulty) {
		if (!*reinterpret_cast<uint8_t*>(component + 0x14) || phraseIteration == -1 || !*reinterpret_cast<uint8_t*>(component + 0x15))
			return 0;
		const int cached = CachedPhraseDifficulty(component, ddPhraseDifficulties, phraseIteration);
		if (cached == -1)
			return 0;
		*difficulty = cached;
		return 1;
	}

	/// Score attack: one phrase iteration's cached difficulty.
	int __stdcall GetSAPhraseDifficulty(uintptr_t component, int phraseIteration) {
		if (!*reinterpret_cast<uint8_t*>(component + 0x14) || phraseIteration == -1)
			return 0;
		const int difficulty = CachedPhraseDifficulty(component, saPhraseDifficulties, phraseIteration);
		return difficulty < 0 ? 0 : difficulty;
	}

	/// A new component may reuse a freed one's address, so drop anything we kept for that address.
	void __stdcall ForgetPhraseDifficulties(uintptr_t component) {
		phraseDifficulties.erase(component);
	}

	void __declspec(naked) ddFillPhraseDifficultiesHook() {
		__asm {
			push dword ptr [esp + 4]			// Component
			call FillDDPhraseDifficulties
			ret 4
		}
	}

	void __declspec(naked) saFillPhraseDifficultiesHook() {
		__asm {
			push dword ptr [esp + 4]			// Component
			call FillSAPhraseDifficulties
			ret 4
		}
	}

	void __declspec(naked) ddGetPhraseDifficultyHook() {
		__asm {
			push dword ptr [esp + 4]			// Phrase iteration
			push ecx							// Component
			call GetDDPhraseDifficulty
			ret 4
		}
	}

	void __declspec(naked) ddResolvePhraseDifficultyHook() {
		__asm {
			push dword ptr [esp + 8]			// Difficulty out
			push dword ptr [esp + 8]			// Phrase iteration
			push ecx							// Component
			call ResolveDDPhraseDifficulty
			ret 8
		}
	}

	void __declspec(naked) saGetPhraseDifficultyHook() {
		__asm {
			push dword ptr [esp + 4]			// Phrase iteration
			push ecx							// Component
			call GetSAPhraseDifficulty
			ret 4
		}
	}

	void __declspec(naked) ddConstructedHook() {
		__asm {
			pushad
			push esi							// The new dynamic difficulty component
			call ForgetPhraseDifficulties
			popad
			pop edi								// The code we are overwriting to place this hook
			mov eax, esi						// The code we are overwriting to place this hook
			pop ebx								// The code we are overwriting to place this hook
			pop ecx								// The code we are overwriting to place this hook
			pop ebp								// The code we are overwriting to place this hook
			push offset Offsets::ptr_ddConstructedJmpBck
			jmp MemUtil::JumpToVersioned
		}
	}

	void __declspec(naked) saConstructedHook() {
		__asm {
			pushad
			push esi							// The new score attack difficulty component
			call ForgetPhraseDifficulties
			popad
			mov edi, dword ptr [esp + 0x10]		// The code we are overwriting to place this hook
			push offset Offsets::ptr_saConstructedJmpBck
			jmp MemUtil::JumpToVersioned
		}
	}

	/// <summary>
	/// The dynamic difficulty and score attack difficulty components cache every phrase
	/// iteration's difficulty in a fixed array of 256 ints inside the component. The fill writes one entry per
	/// phrase iteration without checking, so a song with more than 256 phrase iterations overwrites the next objects
	/// on the heap, and the game crashes once the song starts (usually in the gameplay update, on an object whose
	/// vtable was overwritten with difficulty numbers).
	/// This keeps the first 256 in the component as before and the rest on the side, and makes the cached difficulty
	/// lookups read from there, so every phrase iteration still gets its real difficulty.
	/// </summary>
	void FixPhraseDifficultyCacheOverflow() {
		VerifiedSites::Group sites("BUG PREVENTION");

		sites.Hook("ddFillPhraseDifficulties", Offsets::ptr_ddFillPhraseDifficulties, { "55 8b ec 51 8b 45 08" }, ddFillPhraseDifficultiesHook);
		sites.Hook("ddGetPhraseDifficulty", Offsets::ptr_ddGetPhraseDifficulty, { "55 8b ec 80 79 14 00" }, ddGetPhraseDifficultyHook);
		sites.Hook("ddResolvePhraseDifficulty", Offsets::ptr_ddResolvePhraseDifficulty, { "55 8b ec 80 79 14 00" }, ddResolvePhraseDifficultyHook);
		sites.Hook("ddConstructed", Offsets::ptr_ddConstructed, { "5f 8b c6 5b 59 5d" }, ddConstructedHook);
		sites.Hook("saFillPhraseDifficulties", Offsets::ptr_saFillPhraseDifficulties, { "55 8b ec 51 8b 45 08" }, saFillPhraseDifficultiesHook);
		sites.Hook("saGetPhraseDifficulty", Offsets::ptr_saGetPhraseDifficulty, { "55 8b ec 80 79 14 00" }, saGetPhraseDifficultyHook);
		sites.Hook("saConstructed", Offsets::ptr_saConstructed, { "8b 7c 24 10 eb 02" }, saConstructedHook);
		sites.Check("ddConstructedJmpBck", Offsets::ptr_ddConstructedJmpBck, { "c2 04 00 cc cc cc" });
		sites.Check("saConstructedJmpBck", Offsets::ptr_saConstructedJmpBck, { "51 8b c4 89 30 85" });
		sites.Check("phraseDifficultyCompute", Offsets::ptr_phraseDifficultyCompute, { "56 57 8b f9 8b 48" });

		if (!sites.Install("Phrase difficulty cache fix"))
			return;

		LOG_INFO("(BUG PREVENTION) Fixed phrase difficulty cache overflow" << std::endl);
	}

	/// <summary>
	/// Fixes crash when modifying functions in Rocksmith.
	/// </summary>
	void FixModifyingFunctions() {
		const uintptr_t rva = Offsets::ptr_ModdedPtrCrashFix.GetValue();
		const uintptr_t address = rva ? GameVersion::ModuleBase() + rva : 0;
		const auto lnp = ExpandLnpPattern<27>(
			"C7 46 30 @D9EAC4 53 33 DB 66 89 5E 34 89 46 3C 89 7E 38 C7 46 40 @D9EAB8");
		const auto buildReplacement = +[](const std::array<std::uint8_t, 27>& original,
			std::array<std::uint8_t, 27>& replacement) noexcept {
			replacement = original;
			replacement[3] = original[23];
			return true;
		};
		const auto site = MakeSite("modifying-functions pointer", address, VersionedPattern<27>{
			ExactPattern(MakeBytes(0xC7, 0x46, 0x30, 0xEC, 0xD2, 0x19, 0x01,
				0x53, 0x33, 0xDB, 0x66, 0x89, 0x5E, 0x34, 0x89, 0x46, 0x3C, 0x89, 0x7E, 0x38,
				0xC7, 0x46, 0x40, 0xE0, 0xD2, 0x19, 0x01)),
			lnp
		}, std::array<std::uint8_t, 27>{}, buildReplacement);
		InstallSites("Modifying-functions guard", CaptureSites(ReadSite, site));
	}
}
