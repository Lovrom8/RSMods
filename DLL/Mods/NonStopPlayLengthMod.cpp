#include "../stdafx.h"
#include "NonStopPlayLengthMod.hpp"
#include "../NonStopPlayLengthPolicy.hpp"

#include <array>
#include <atomic>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;
using Framework::GameVersion::Site;
namespace Policy = NonStopPlayLengthPolicy;

namespace {
	// Every mod's settings share one key space, so keys carry the mod's name.
	constexpr char kLength[] = "NonStopPlayLength";
	constexpr char kHours[] = "NonStopPlayLengthHours";
	constexpr char kMinutes[] = "NonStopPlayLengthMinutes";
	constexpr char kTag[] = "NONSTOP PLAY LENGTH";

	// No arguments; returns the session length in seconds from the profile.
	constexpr Site kSessionLength{ "session length", 0x004EBEC0, 0xECB50 };
	// Both builds open it with the same frame setup.
	constexpr std::uint8_t kSessionLengthPrologue[]{ 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x0C };

	// The calls to it that decide whether the session's time is up: the hub's time check, and the same check inlined
	// where the hub sets up its input. The profile load also calls it and is left alone.
	constexpr std::array kTimeUpCalls{
		Site{ "time up check", 0x004ECA7A, 0xED67A },
		Site{ "hub input time check", 0x00672753, 0x273553 },
	};

	// Nonstop Play's options menu builds its "PLAY TIME" slider item from this call up to the next item, the song
	// list. Jumping over that block leaves the slider out of the menu. Every register the code after it uses is
	// loaded again there, and the stack depth is the same at both ends.
	constexpr Site kSliderStart{ "play time slider", 0x00677D9E, 0x278ACE };
	constexpr Site kSliderEnd{ "song list item", 0x006784BE, 0x2791EE };
	// lea eax, [esp+10h]; push eax; mov ecx, <"songList">
	constexpr std::uint8_t kSliderEndBytes[]{ 0x8D, 0x44, 0x24, 0x10, 0x50, 0xB9 };

	// Read by the game thread at every time check; written on MainThread when the setting changes.
	std::atomic<std::uint32_t> sessionSeconds = 0;
	std::unique_ptr<MemUtil::PreparedPatchSet> patches;
	// The slider call's original bytes, kept alive while the patch set is prepared.
	std::array<std::uint8_t, 5> sliderCallBytes{};

	// Takes the original's place at the time-up calls: same convention, no arguments, result in EAX.
	std::uint32_t __cdecl SessionLength() {
		return sessionSeconds.load(std::memory_order_relaxed);
	}

	void UpdateLength(const ModContext& c) {
		const Policy::Mode mode = Policy::ParseMode(c.Value(kLength));
		sessionSeconds.store(Policy::SessionSeconds(mode, c.Int(kHours), c.Int(kMinutes)), std::memory_order_relaxed);
	}

	std::uintptr_t Checked(const Site& site, const std::uint8_t* bytes, std::size_t size) {
		std::array<std::uint8_t, 16> mask{};
		mask.fill(0xFF);
		return GameVersion::CheckedSite(kTag, site, bytes, mask.data(), size);
	}

	MemUtil::PreparedPatchRequest TimeUpRequest(const Site& site, std::uintptr_t original) {
		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<LPVOID>(GameVersion::Resolve(site));
		request.kind = MemUtil::PreparedPatchKind::Call;
		request.expectedTarget = original;
		request.replacementTarget = reinterpret_cast<std::uintptr_t>(&SessionLength);
		request.length = 5;
		return request;
	}

	// Replaces the slider's call to the session length with a jump past the slider item.
	MemUtil::PreparedPatchRequest HideSliderRequest(std::uintptr_t original, std::uintptr_t end) {
		const std::uintptr_t start = GameVersion::Resolve(kSliderStart);
		const auto relative = static_cast<std::uint32_t>(original - (start + sliderCallBytes.size()));
		sliderCallBytes[0] = 0xE8;
		std::memcpy(sliderCallBytes.data() + 1, &relative, sizeof(relative));

		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<LPVOID>(start);
		request.kind = MemUtil::PreparedPatchKind::Jump;
		request.expectedBytes = sliderCallBytes;
		request.replacementTarget = end;
		request.length = sliderCallBytes.size();
		return request;
	}

	std::array<MemUtil::PreparedPatchRequest, kTimeUpCalls.size() + 1> Requests() {
		const std::uintptr_t original = Checked(kSessionLength, kSessionLengthPrologue, sizeof(kSessionLengthPrologue));
		const std::uintptr_t sliderEnd = Checked(kSliderEnd, kSliderEndBytes, sizeof(kSliderEndBytes));
		if (!original || !sliderEnd)
			throw std::runtime_error("Nonstop Play length did not match this game version");

		std::array<MemUtil::PreparedPatchRequest, kTimeUpCalls.size() + 1> requests{};
		for (std::size_t i = 0; i < kTimeUpCalls.size(); ++i)
			requests[i] = TimeUpRequest(kTimeUpCalls[i], original);
		requests.back() = HideSliderRequest(original, sliderEnd);

		for (const auto& request : requests) {
			if (!request.address)
				throw std::runtime_error("Nonstop Play length is not mapped for this game version");
		}
		return requests;
	}

	void Install() {
		const auto requests = Requests();

		auto prepared = std::make_unique<MemUtil::PreparedPatchSet>();
		if (!prepared->Prepare(requests) || prepared->Commit() != MemUtil::PatchResult::Installed) {
			prepared->Report("(NONSTOP PLAY LENGTH) Install");
			throw std::runtime_error("Nonstop Play length could not be installed");
		}

		patches = std::move(prepared);
		LOG_INFO("(" << kTag << ") Installed at " << requests.size() << " sites" << std::endl);
	}

	void Restore() {
		if (!patches)
			return;

		if (patches->Rollback() != MemUtil::PatchResult::Original) {
			patches->Report("(NONSTOP PLAY LENGTH) Restore");
			return;
		}
		patches.reset();
		LOG_INFO("(" << kTag << ") Restored" << std::endl);
	}
}

SettingDefs NonStopPlayLengthMod::Settings() const {
	return {
		SettingDef::Enum(kLength, "Nonstop Play Session Length")
			.Hint("Replaces the play time chosen in Nonstop Play (5 to 90 minutes) and hides its slider. \"custom\" "
				"plays for the hours and minutes below; \"no limit\" keeps playing until you leave Nonstop Play, "
				"and skips the end-of-session results.")
			.Ini("Toggle Switches", "NonStopPlayLength")
			.Choices({ std::string(Policy::kGameChoice), std::string(Policy::kCustomChoice),
				std::string(Policy::kNoLimitChoice) }, Policy::kGameChoice)
			.Heading(Framework::SettingHeading::Practice),
		SettingDef::Numeric(kHours, "Hours")
			.Hint("Hours in a Nonstop Play session. Added to the minutes; the total is kept between 1 minute and "
				"24 hours.")
			.Ini("Mod Settings", "NonStopPlayLengthHours")
			.Default("2")
			.Range(0, Policy::kMaxHours)
			.WithVisibleWhen(kLength, Policy::kCustomChoice),
		SettingDef::Numeric(kMinutes, "Minutes")
			.Hint("Minutes in a Nonstop Play session, added to the hours.")
			.Ini("Mod Settings", "NonStopPlayLengthMinutes")
			.Default("0")
			.Range(0, 59)
			.WithVisibleWhen(kLength, Policy::kCustomChoice),
	};
}

bool NonStopPlayLengthMod::IsEnabled(const ModContext& c) const {
	return Policy::ParseMode(c.Value(kLength)) != Policy::Mode::Game;
}

void NonStopPlayLengthMod::OnEnabled(ModContext& c) {
	UpdateLength(c);
	Install();
}

void NonStopPlayLengthMod::OnSettingsChanged(ModContext& c) {
	UpdateLength(c);
}

void NonStopPlayLengthMod::OnDisabled(ModContext&) {
	Restore();
}

static Framework::ModRegistrar<NonStopPlayLengthMod> _nonStopPlayLengthModReg;
