#include "stdafx.h"
#include "ReferenceBuilderHook.hpp"

#include "Framework/DetectionReference.hpp"
#include "GameReads/HeardNoteReads.hpp"
#include "LnpSiteCheck.hpp"
#include "SongTuning.hpp"

#include <array>
#include <cmath>
#include <optional>
#include <span>

namespace {
	// Steam's executable isn't relocated, so its spans are RVAs from its fixed base like Learn & Play's. Its absolute
	// operands other than the reference constant True Tuning already checks aren't known, so it is checked as the
	// two runs without them: the entry through the cent test, and the constant through the stamp.
	constexpr std::array<LnpSites::Span, 2> kSteamBuilder = { {
		{ 0xDCCB0, "55 8B EC 83 E4 F8 83 EC 10 83 7D 08 00 53 57 74 31 DB 45 08 83 EC 08" },
		{ 0xDCCF2, "D9 05 @E24468 33 C0 D9 9E 5C 13 00 00" },
	} };

	constexpr std::array<LnpSites::Span, 1> kLnpBuilder = { LnpSites::kPitchReference };

	// push ebp; mov ebp, esp; and esp, -8: what the detour moves into the gateway.
	constexpr std::array<unsigned char, 6> kEntryBytes = { 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8 };

	// Where the builder stamps the reference: fstp [esi + 0x135C].
	constexpr std::uintptr_t kReferenceOffset = 0x135C;

	// Closer than this, a stamp already holds its target; the game's x87 maths and ours round differently.
	constexpr float kSameHz = 0.001f;

	bool g_hooked = false;

	std::span<const LnpSites::Span> BuilderForThisGame() {
		if (GameVersion::IsSeptember2022())
			return kSteamBuilder;
		if (GameVersion::IsLearnAndPlay())
			return kLnpBuilder;

		return {};
	}

	bool MatchesAll(std::span<const LnpSites::Span> spans) {
		for (const LnpSites::Span& span : spans) {
			if (!LnpSites::Matches(span))
				return false;
		}

		return !spans.empty();
	}

	bool Hook() {
		const std::span<const LnpSites::Span> builder = BuilderForThisGame();
		if (!MatchesAll(builder)) {
			LOG_WARNING("(DETECTION) The reference builder doesn't match this game build; not hooked" << std::endl);
			return false;
		}

		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<LPVOID>(LnpSites::At(builder.front()));
		request.kind = MemUtil::PreparedPatchKind::Jump;
		request.expectedBytes = kEntryBytes;
		request.replacementTarget = reinterpret_cast<uintptr_t>(&ReferenceBuilderHook::Detail::Stub);
		request.captureNativeEntry = true;

		// Never freed: the loading thread may still be inside the gateway as the game exits.
		auto* patches = new MemUtil::PreparedPatchSet();
		if (!patches->Prepare({ &request, 1 })) {
			LOG_WARNING("(DETECTION) The reference builder hook could not be prepared" << std::endl);
			return false;
		}

		ReferenceBuilderHook::Detail::original = reinterpret_cast<uintptr_t>(patches->NativeEntry(0));
		if (patches->Commit() != MemUtil::PatchResult::Installed) {
			LOG_WARNING("(DETECTION) The reference builder hook was not confirmed" << std::endl);
			return false;
		}

		LOG_INFO("(DETECTION) Hooked the reference builder" << std::endl);
		return true;
	}

	bool AnyShift() {
		for (std::uint32_t player = 0; player < Framework::kDetectionPlayers; ++player) {
			if (Framework::Detection().Shift(player) != 0)
				return true;
		}

		return false;
	}

	// Player 2's detection object, or 0 when it is gone: the game frees it with its song and may reuse the memory.
	std::uintptr_t LivePlayerTwo() {
		const auto manager = Offsets::GameAddressOf(Offsets::ptr_trueTuning);
		const auto detector = HeardNoteReads::DetectorOf(MemUtil::LiveMemory(), manager, 1);
		const std::uintptr_t playerTwo = Framework::Detection().PlayerTwo();
		return detector && *detector == playerTwo ? playerTwo : 0;
	}

	// Moves `player`'s stamped reference to its target, if the object still holds a plausible reference.
	void KeepStamp(std::uint32_t player, std::uintptr_t detection) {
		if (!detection)
			return;

		const std::uintptr_t address = detection + kReferenceOffset;
		float stamped = 0.0f;
		if (!MemUtil::TryRead(address, stamped) || !Framework::PlausibleReference(stamped))
			return;

		Framework::Detection().AdoptStamp(player, stamped);
		const std::optional<float> target = Framework::Detection().TargetHz(player);
		if (!target || std::fabs(stamped - *target) < kSameHz)
			return;

		// Heap data the game rewrites per arrangement, not code, so it needs no PreparedPatchSet.
		*reinterpret_cast<volatile float*>(address) = *target;
	}
}

bool ReferenceBuilderHook::Install() {
	static const bool hooked = Hook();
	g_hooked = hooked;
	return hooked;
}

void ReferenceBuilderHook::Tick() {
	if (!g_hooked)
		return;

	const std::uintptr_t playerOne = SongTuning::PlayerOneDetection();
	Framework::Detection().Identify(playerOne);

	// Nothing is written until a mod first shifts, so a game nobody shifts keeps the game's own stamps.
	static bool shifted = false;
	shifted = shifted || AnyShift();
	if (!shifted)
		return;

	KeepStamp(0, playerOne);
	KeepStamp(1, LivePlayerTwo());
}

std::int32_t __cdecl ReferenceBuilderHook::Detail::OnBuilt(std::uintptr_t detection, std::int32_t cents) noexcept {
	SongTuning::OnPitchReferenceBuilt(detection);
	return Framework::Detection().OnBuilt(detection, cents);
}
