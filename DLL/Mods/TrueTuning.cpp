#include "../stdafx.h"
#include "../SitePatchGroup.hpp"
#include "../VersioningStruct.h"
#include "TrueTuning.hpp"

namespace {
	using namespace Framework::InstructionPatch;
	using namespace SitePatch;

	PatchedSiteGroup tuningPatch("TRUE TUNING");

	SiteDescriptor<2> TuningGateSite() {
		return MakeSite("tuning gate", Offsets::ptr_disableTrueTuningGate.GetValue(), VersionedPattern<2>{
			ExactPattern(MakeBytes(0x74, 0x31)), ExactPattern(MakeBytes(0x74, 0x31))
		}, MakeBytes(0xEB, 0x31));
	}

	SiteDescriptor<6> TuningInstructionSite(const std::array<std::uint8_t, 6>& replacement) {
		return MakeSite("tuning instruction", Offsets::ptr_disableTrueTuning.GetValue(), VersionedPattern<6>{
			ExactPattern(MakeBytes(0xD9, 0x05, 0x68, 0x44, 0x22, 0x01)),
			ExpandLnpPattern<6>("D9 05 @E25D00")
		}, replacement);
	}
}

const float ForcedTrueTuning = 440.0f;

/// <summary>
/// If the user is in some menus, we should not trigger this mod or some issues may arise.
/// </summary>
bool __cdecl CanDisableTrueTuning()
{
	if (GameState::currentMenu.size() < 1)
	{
		return false;
	}

	return GameState::currentMenu[0] != 83;
}

void __declspec(naked) disableTrueTuning()
{
	__asm
	{
		// We don't need to worry about replacing commands.
		// I placed this so we always call this code when doing true tuning calculations
		// Hence the change of 0x004DCCBF to 0xEB (JMP) from 0x74 (JE), so we can guarantee that we run without any issues.

		push EAX // Save EAX to the stack

		call CanDisableTrueTuning	// Check if we should disable true tuning on this song.
		je forceUserToTrueTune		// If we can't disable true tuning, then force the user to true tune.

		cmp [EBP + 0x8], -1200	// [EBP + 0x8] = CentOffset. If CentOffset == -1200, we need to use the true tuning or bass can break on some songs.
		jne trueTuningForceA440 // If this song does not have a CentOffset of -1200, then continue with forcing A440.

		forceUserToTrueTune:
		pop EAX										// Restore EAX from the stack

		push offset Offsets::ptr_disableTrueTuning_forceTT
		jmp MemUtil::JumpToVersioned

		trueTuningForceA440:
		pop EAX										// Restore EAX from the stack
		fld ForcedTrueTuning						// Set ST(0) to 440 | A440. This tells note detection that we want to use A440 as our true tuning.

		push offset Offsets::ptr_disableTrueTuning_jmpBck
		jmp MemUtil::JumpToVersioned
	}
}

/// <summary>
/// Disable true tuning by telling note detection that it should use A440 as the base-point.
/// </summary>
void TrueTuning::DisableTrueTuning()
{
	const auto address = Offsets::ptr_disableTrueTuning.GetValue();
	std::array<std::uint8_t, 6> hookBytes{};
	if (!BuildRelativeJump(address, reinterpret_cast<std::uintptr_t>(&disableTrueTuning), hookBytes)) {
		LogUnavailable("TRUE TUNING", "Disable", "tuning instruction");
		return;
	}

	tuningPatch.Install("Disable", ReadSite, TuningInstructionSite(hookBytes), TuningGateSite());
}

/// <summary>
/// Re-enable True Tuning
/// </summary>
void TrueTuning::EnableTrueTuning()
{
	tuningPatch.Restore("Enable");
}
