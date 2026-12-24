#include "../stdafx.h"
#include "BothPlayersDisconnectedMod.hpp"
#include "../DisconnectedPolicy.hpp"
#include "../SitePatchGroup.hpp"

#include <stdexcept>

namespace {
	using namespace DisconnectedPolicy;
	using namespace Framework::InstructionPatch;

	constexpr char kEnabled[] = "BothPlayersDisconnectedEnabled";
	constexpr char kTag[] = "Both Players Disconnected";
	SitePatch::PatchedSiteGroup patches(kTag);

	// The 2022 comparison and branch have only five bytes. TEST needs one more.
	const std::uintptr_t kReset = kMode.september2022Va + 5;
	const std::uintptr_t kKeep = kExit.september2022Va;

	bool resetHookInstalled = false;
	volatile bool suppressReset = false;

	__declspec(naked) void CheckPlayerTwoMode() {
		__asm {
			cmp byte ptr [suppressReset], 0
			jne keepMode
			test byte ptr [ebp - 1], kResetMask
			jz keepMode
			jmp dword ptr [kReset]
		keepMode:
			jmp dword ptr [kKeep]
		}
	}

	void LogSite(const char* name, ValidationFailure failure, MemUtil::PatchResult result) {
		if (result == MemUtil::PatchResult::Installed) {
			LOG_INFO("(" << kTag << ") " << name << " applied" << std::endl);
			return;
		}

		const char* reason = "unchanged";
		if (failure == ValidationFailure::Mismatch)
			reason = "mismatch";
		else if (failure != ValidationFailure::None)
			reason = FailureName(failure);
		else if (result == MemUtil::PatchResult::RollbackIncomplete)
			reason = "indeterminate";
		LOG_WARNING("(" << kTag << ") " << name << " " << reason << std::endl);
	}

	template <std::size_t Size>
	void InstallPair(const SiteDescriptor<3>& menu, const SiteDescriptor<Size>& mode) {
		// Check both sites even if the first mismatches. Only commit the pair.
		CaptureResult captured;
		captured.sites.resize(2);
		const auto menuFailure = CaptureSite(menu, SitePatch::ReadSite, captured.sites[0]);
		const auto modeFailure = CaptureSite(mode, SitePatch::ReadSite, captured.sites[1]);

		auto result = MemUtil::PatchResult::Original;
		if (menuFailure == ValidationFailure::None && modeFailure == ValidationFailure::None)
			result = patches.InstallCaptured("Install", std::move(captured));

		LogSite(menu.name, menuFailure, result);
		LogSite(mode.name, modeFailure, result);
		if (result != MemUtil::PatchResult::Installed)
			throw std::runtime_error("Both Players Disconnected could not be installed");
	}

	void Install() {
		constexpr auto flag = ExactPattern(MakeBytes(0x88, 0x5D, 0xFD));
		const auto menu = SitePatch::MakeSite(kMenu.name, GameVersion::Resolve(kMenu), VersionedPattern<3>{
			flag, flag
		}, MakeBytes(0x90, 0x90, 0x90));

		const auto address = GameVersion::Resolve(kMode);
		if (GameVersion::IsLearnAndPlay()) {
			// The getter returns InputMode in AL. Keep the native short branch.
			const auto mode = SitePatch::MakeSite(kMode.name, address, VersionedPattern<4>{
				UnavailablePattern<4>(), ExactPattern(MakeBytes(0x84, 0xC0, 0x74, 0x3E))
			}, MakeBytes(0xA8, kResetMask, 0x74, 0x3E));
			InstallPair(menu, mode);
			return;
		}

		std::array<std::uint8_t, 5> jump{};
		if (!BuildRelativeJump(address, reinterpret_cast<std::uintptr_t>(&CheckPlayerTwoMode), jump)) {
			LogSite(menu.name, ValidationFailure::None, MemUtil::PatchResult::Original);
			LogSite(kMode.name, ValidationFailure::Unavailable, MemUtil::PatchResult::Original);
			throw std::runtime_error("Cannot encode P2 input reset jump");
		}

		const auto mode = SitePatch::MakeSite(kMode.name, address, VersionedPattern<5>{
			ExactPattern(MakeBytes(0x38, 0x5D, 0xFF, 0x74, 0x41)), UnavailablePattern<5>()
		}, jump);
		InstallPair(menu, mode);
		resetHookInstalled = true;
	}
}

bool BothPlayersDisconnected::OwnsPlayerTwoReset() {
	if (!resetHookInstalled)
		return false;

	std::array<std::uint8_t, 5> jump{};
	return Framework::InstructionPatch::BuildRelativeJump(DisconnectedPolicy::kMode.september2022Va,
		reinterpret_cast<std::uintptr_t>(&CheckPlayerTwoMode), jump)
		&& MemUtil::MatchesBytes(DisconnectedPolicy::kMode.september2022Va, jump);
}

void BothPlayersDisconnected::SuppressPlayerTwoReset(bool suppress) {
	suppressReset = suppress;
}

Framework::SettingDefs BothPlayersDisconnected::Settings() const {
	return {
		Framework::SettingDef::Toggle(kEnabled, "Both Players Disconnected")
			.HoldableAs(Framework::Holdable::Never)
			.Default("off")
			.Hint("Allow Multiplayer with Disconnected selected on both profiles. Restart the game to apply.")
			.Heading(Framework::SettingHeading::GameAndWindow),
	};
}

void BothPlayersDisconnected::OnInitialize(Framework::ModContext& c) {
	if (c.IsOn(kEnabled) && GameVersion::Current() != Framework::GameVersion::Build::Unknown)
		Install();
}

static Framework::ModRegistrar<BothPlayersDisconnected> _bothPlayersDisconnectedModReg;
