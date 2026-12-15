#include "../stdafx.h"
#include "BothPlayersDisconnectedMod.hpp"
#include "../DisconnectedPolicy.hpp"
#include "../SitePatchGroup.hpp"

namespace {
	using namespace DisconnectedPolicy;
	using namespace Framework::InstructionPatch;

	constexpr char kEnabled[] = "BothPlayersDisconnectedEnabled";
	SitePatch::PatchedSiteGroup patches("Both Players Disconnected");

	// The 2022 comparison and branch have only five bytes. TEST needs one more.
	const std::uintptr_t kReset = kMode.september2022Va + 5;
	const std::uintptr_t kKeep = kExit.september2022Va;

	__declspec(naked) void CheckPlayerTwoMode() {
		__asm {
			test byte ptr [ebp - 1], kResetMask
			jz keepMode
			jmp dword ptr [kReset]
		keepMode:
			jmp dword ptr [kKeep]
		}
	}

	void Install() {
		const auto menu = SitePatch::MakeSite(kMenu.name, GameVersion::Resolve(kMenu), VersionedPattern<3>{
			ExactPattern(MakeBytes(0x88, 0x5D, 0xFD)), SitePatch::ExpandLnpPattern<3>("88 5D FD")
		}, MakeBytes(0x90, 0x90, 0x90));

		const auto address = GameVersion::Resolve(kMode);
		if (GameVersion::IsLearnAndPlay()) {
			// The getter returns InputMode in AL. Keep the native short branch.
			const auto mode = SitePatch::MakeSite(kMode.name, address, VersionedPattern<4>{
				UnavailablePattern<4>(), SitePatch::ExpandLnpPattern<4>("84 C0 74 3E")
			}, MakeBytes(0xA8, kResetMask, 0x74, 0x3E));
			patches.Install("Install", SitePatch::ReadSite, menu, mode);
			return;
		}

		std::array<std::uint8_t, 5> jump{};
		if (!BuildRelativeJump(address, reinterpret_cast<std::uintptr_t>(&CheckPlayerTwoMode), jump))
			return;

		const auto mode = SitePatch::MakeSite(kMode.name, address, VersionedPattern<5>{
			ExactPattern(MakeBytes(0x38, 0x5D, 0xFF, 0x74, 0x41)), UnavailablePattern<5>()
		}, jump);
		patches.Install("Install", SitePatch::ReadSite, menu, mode);
	}
}

Framework::SettingDefs BothPlayersDisconnected::Settings() const {
	return {
		Framework::SettingDef::Toggle(kEnabled, "Both Players Disconnected")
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
