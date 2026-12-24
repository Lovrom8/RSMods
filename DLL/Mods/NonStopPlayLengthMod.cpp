#include "../stdafx.h"
#include "NonStopPlayLengthMod.hpp"
#include "../NonStopPlayLengthPolicy.hpp"

#include <array>
#include <cstring>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;
using Framework::GameVersion::Site;
namespace Policy = NonStopPlayLengthPolicy;

namespace {
	// Every mod's settings share one key space, so keys carry the mod's name.
	constexpr char kEnabled[] = "NonStopPlayLengthEnabled";
	constexpr char kOptions[] = "NonStopPlayLengthOptions";
	constexpr char kTag[] = "NONSTOP PLAY LENGTH";

	// No arguments; returns the session length in seconds from the profile.
	constexpr Site kGetLength{ "get session length", 0x004EBEC0, 0xECB50 };
	// Takes the session length in seconds on the stack and pops it; saves it to the profile.
	constexpr Site kSetLength{ "set session length", 0x004EBF90, 0xECC20 };
	constexpr std::uint8_t kGetLengthPrologue[]{ 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xF8, 0x83, 0xEC, 0x0C };
	constexpr std::uint8_t kSetLengthPrologue[]{ 0x55, 0x8B, 0xEC, 0x83, 0xE4, 0xC0, 0x83, 0xEC, 0x34 };

	// The calls that decide whether the session's time is up: the session's time check, and the same check where the
	// session sets up its input. They get the real length back from what the profile holds.
	constexpr std::array kTimeUpCalls{
		Site{ "time up check", 0x004ECA7A, 0xED67A },
		Site{ "input time check", 0x00672753, 0x273553 },
	};

	// The options menu reads the saved length here to pick the slider's starting notch.
	constexpr Site kStartNotchCall{ "slider start notch", 0x00677D9E, 0x278ACE };
	// Moving the slider saves (notch + 1) * 300 seconds here.
	constexpr Site kSaveNotchCall{ "slider save", 0x0067A53D, 0x27B27D };

	// The loop that adds one slider choice per pass. EBX is the choice's index times four throughout.
	// Top of the loop: mov ecx, [esp+1Ch] (the minutes to print); lea edx, [esp+4Ch].
	constexpr Site kLoopTop{ "slider choice minutes", 0x00678257, 0x278F87 };
	constexpr std::array<std::uint8_t, 8> kLoopTopBytes{ 0x8B, 0x4C, 0x24, 0x1C, 0x8D, 0x54, 0x24, 0x4C };
	// push <label end>; mov [esp+4Ch], eax; push <label start>: the "[n] MINUTES" text the choice is labelled with.
	constexpr Site kLabelPush{ "slider choice label", 0x00678288, 0x278FB8 };
	constexpr Site kMinutesLabelEnd{ "minutes label end", 0x011B935F, 0xDBABDF };
	constexpr Site kMinutesLabelStart{ "minutes label start", 0x011B9350, 0xDBABD0 };
	// cmp ebx, 48h: the loop ends after 18 choices.
	constexpr Site kLoopEnd{ "slider choice count", 0x00678417, 0x279147 };

	// The game's localized "[n] MINUTES"; a label without the leading '$' is shown as written.
	constexpr char kMinutesLabel[] = "$[35891]MINUTES";

	// The choices, read by the game thread while the patches are in. They are built once, at the first install, and
	// never change afterwards: a menu already on screen keeps the choices it was built with, and a stub that is still
	// running while the patches come out never reads a half-written table. A new list takes effect at the next start.
	std::array<Policy::Option, Policy::kMaxOptions> options{};
	std::size_t optionCount = 0;
	// Per choice, indexed by EBX in the stubs: the number printed into the label, and the label's start and end.
	std::uint32_t labelNumbers[Policy::kMaxOptions]{};
	const char* labelStarts[Policy::kMaxOptions]{};
	const char* labelEnds[Policy::kMaxOptions]{};
	std::array<std::array<char, 16>, Policy::kMaxOptions> literalLabels{};

	std::uintptr_t loopTopResume = 0;
	std::uintptr_t labelResume = 0;
	using GetLengthFn = std::uint32_t(__cdecl*)();
	using SetLengthFn = void(__stdcall*)(std::uint32_t);
	GetLengthFn getLength = nullptr;
	SetLengthFn setLength = nullptr;

	std::unique_ptr<MemUtil::PreparedPatchSet> patches;
	bool optionsLoaded = false;
	// The list the choices were built from.
	std::string loadedList;
	// Set when the game's code could not be put back; the mod then leaves the sites alone until the game restarts.
	bool faulted = false;
	// Expected and replacement bytes, kept alive while a patch set is prepared.
	std::array<std::uint8_t, 14> labelPushBytes{};
	std::array<std::uint8_t, 3> loopEndBytes{};

	__declspec(naked) void LoopTopStub() {
		__asm {
			mov ecx, dword ptr labelNumbers[ebx]
			lea edx, [esp + 0x4C]
			jmp dword ptr [loopTopResume]
		}
	}

	__declspec(naked) void LabelStub() {
		__asm {
			push dword ptr labelEnds[ebx]
			mov dword ptr [esp + 0x4C], eax
			push dword ptr labelStarts[ebx]
			jmp dword ptr [labelResume]
		}
	}

	// Stands in for the time-up checks' read of the saved length: the real length of the choice the profile holds.
	std::uint32_t __cdecl RealLength() {
		return Policy::FromProfile(getLength()).seconds;
	}

	// Stands in for the menu's read of the saved length: the stand-in the game turns into the matching notch.
	// The slider saves only when the player moves it, so if the saved length isn't one of the choices, or was saved
	// in another form, the choice the slider starts on is saved now; otherwise the session would run for a length
	// the slider doesn't show.
	std::uint32_t __cdecl StartNotch() {
		const std::uint32_t saved = getLength();
		const std::size_t notch = Policy::ClosestOption(std::span(options.data(), optionCount),
			Policy::FromProfile(saved).seconds);
		const std::uint32_t stored = Policy::ToProfile(options[notch]);
		if (stored != saved)
			setLength(stored);
		return Policy::NotchStandIn(notch);
	}

	// Stands in for the slider's save: the game passes a stand-in for the notch; save that choice.
	void __stdcall SaveNotch(std::uint32_t standIn) {
		const std::size_t notch = Policy::NotchFromStandIn(standIn);
		if (notch < optionCount)
			setLength(Policy::ToProfile(options[notch]));
	}

	void LoadOptions(const ModContext& c) {
		if (optionsLoaded)
			return;
		optionsLoaded = true;
		loadedList = c.Value(kOptions);
		std::vector<Policy::Option> parsed = Policy::ParseOptions(loadedList);
		if (parsed.empty())
			parsed = Policy::ParseOptions(Policy::kGameOptions);

		optionCount = parsed.size();
		for (std::size_t i = 0; i < optionCount; ++i) {
			options[i] = parsed[i];
			labelNumbers[i] = parsed[i].Minutes();

			if (Policy::LabelFor(parsed[i]) == Policy::LabelKind::Minutes) {
				labelStarts[i] = kMinutesLabel;
				labelEnds[i] = kMinutesLabel + std::strlen(kMinutesLabel);
				continue;
			}

			const std::string text = Policy::LiteralLabel(parsed[i]);
			auto& slot = literalLabels[i];
			const std::size_t length = std::min(text.size(), slot.size() - 1);
			std::memcpy(slot.data(), text.data(), length);
			slot[length] = '\0';
			labelStarts[i] = slot.data();
			labelEnds[i] = slot.data() + length;
		}
	}

	std::uintptr_t Checked(const Site& site, const std::uint8_t* bytes, std::size_t size) {
		std::array<std::uint8_t, 16> mask{};
		mask.fill(0xFF);
		return GameVersion::CheckedSite(kTag, site, bytes, mask.data(), size);
	}

	std::uintptr_t Required(std::uintptr_t address, const char* what) {
		if (!address)
			throw std::runtime_error(std::string("Nonstop Play length: ") + what + " did not match this game version");
		return address;
	}

	MemUtil::PreparedPatchRequest CallRequest(const Site& site, std::uintptr_t original, const void* replacement) {
		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<LPVOID>(GameVersion::Resolve(site));
		request.kind = MemUtil::PreparedPatchKind::Call;
		request.expectedTarget = original;
		request.replacementTarget = reinterpret_cast<std::uintptr_t>(replacement);
		request.length = 5;
		return request;
	}

	MemUtil::PreparedPatchRequest JumpRequest(const Site& site, std::span<const std::uint8_t> expected, void (*stub)(),
		std::uintptr_t& resume) {
		const std::uintptr_t address = GameVersion::Resolve(site);
		resume = address ? address + expected.size() : 0;

		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<LPVOID>(address);
		request.kind = MemUtil::PreparedPatchKind::Jump;
		request.expectedBytes = expected;
		request.replacementTarget = reinterpret_cast<std::uintptr_t>(stub);
		request.length = expected.size();
		return request;
	}

	// push <end>; mov [esp+4Ch], eax; push <start>, with the label's addresses for the running build.
	void BuildLabelPushBytes() {
		const auto end = static_cast<std::uint32_t>(Required(GameVersion::Resolve(kMinutesLabelEnd), kMinutesLabelEnd.name));
		const auto start = static_cast<std::uint32_t>(Required(GameVersion::Resolve(kMinutesLabelStart), kMinutesLabelStart.name));
		labelPushBytes = { 0x68, 0, 0, 0, 0, 0x89, 0x44, 0x24, 0x4C, 0x68, 0, 0, 0, 0 };
		std::memcpy(labelPushBytes.data() + 1, &end, sizeof(end));
		std::memcpy(labelPushBytes.data() + 10, &start, sizeof(start));
	}

	MemUtil::PreparedPatchRequest LoopEndRequest() {
		static constexpr std::uint8_t kOriginal[]{ 0x83, 0xFB, 0x48 };
		loopEndBytes = { 0x83, 0xFB, static_cast<std::uint8_t>(optionCount * 4) };

		MemUtil::PreparedPatchRequest request{};
		request.address = reinterpret_cast<LPVOID>(GameVersion::Resolve(kLoopEnd));
		request.kind = MemUtil::PreparedPatchKind::Bytes;
		request.expectedBytes = kOriginal;
		request.replacementBytes = loopEndBytes;
		request.length = loopEndBytes.size();
		return request;
	}

	std::vector<MemUtil::PreparedPatchRequest> Requests() {
		const std::uintptr_t get = Required(Checked(kGetLength, kGetLengthPrologue, sizeof(kGetLengthPrologue)), kGetLength.name);
		const std::uintptr_t set = Required(Checked(kSetLength, kSetLengthPrologue, sizeof(kSetLengthPrologue)), kSetLength.name);
		getLength = reinterpret_cast<GetLengthFn>(get);
		setLength = reinterpret_cast<SetLengthFn>(set);
		BuildLabelPushBytes();

		std::vector<MemUtil::PreparedPatchRequest> requests{
			CallRequest(kTimeUpCalls[0], get, reinterpret_cast<const void*>(&RealLength)),
			CallRequest(kTimeUpCalls[1], get, reinterpret_cast<const void*>(&RealLength)),
			CallRequest(kStartNotchCall, get, reinterpret_cast<const void*>(&StartNotch)),
			CallRequest(kSaveNotchCall, set, reinterpret_cast<const void*>(&SaveNotch)),
			JumpRequest(kLoopTop, kLoopTopBytes, &LoopTopStub, loopTopResume),
			JumpRequest(kLabelPush, labelPushBytes, &LabelStub, labelResume),
			LoopEndRequest(),
		};
		for (const auto& request : requests) {
			if (!request.address)
				throw std::runtime_error("Nonstop Play length is not mapped for this game version");
		}
		return requests;
	}

	// A teardown that could not put the game's code back keeps its patch set, so nothing is rewritten over it.
	// A patch set that could not put the game's code back is kept, so nothing is ever written over it, and the mod
	// throws so the framework marks it faulted.
	[[noreturn]] void Fault(std::unique_ptr<MemUtil::PreparedPatchSet> set, const char* what) {
		set->Report(what);
		patches = std::move(set);
		faulted = true;
		throw std::runtime_error("Nonstop Play length: the game's code could not be put back");
	}

	// Runs once, while the game starts (see IsEnabled), before any menu exists.
	void Install(const ModContext& c) {
		if (faulted)
			throw std::runtime_error("Nonstop Play length is faulted until the game restarts");
		if (patches)
			return;

		LoadOptions(c);
		const auto requests = Requests();

		auto prepared = std::make_unique<MemUtil::PreparedPatchSet>();
		if (!prepared->Prepare(requests)) {
			prepared->Report("(NONSTOP PLAY LENGTH) Install");
			throw std::runtime_error("Nonstop Play length could not be installed");
		}

		const MemUtil::PatchResult result = prepared->Commit();
		if (result == MemUtil::PatchResult::RollbackIncomplete)
			Fault(std::move(prepared), "(NONSTOP PLAY LENGTH) Install");
		if (result != MemUtil::PatchResult::Installed) {
			prepared->Report("(NONSTOP PLAY LENGTH) Install");
			throw std::runtime_error("Nonstop Play length could not be installed");
		}

		patches = std::move(prepared);
		LOG_INFO("(" << kTag << ") Installed at " << requests.size() << " sites with " << optionCount << " choices"
			<< std::endl);
	}

	void Restore() {
		if (faulted)
			throw std::runtime_error("Nonstop Play length is faulted until the game restarts");
		if (!patches)
			return;

		if (patches->Rollback() != MemUtil::PatchResult::Original)
			Fault(std::move(patches), "(NONSTOP PLAY LENGTH) Restore");
		patches.reset();
		LOG_INFO("(" << kTag << ") Restored" << std::endl);
	}

	// Whether the mod is on, as read when the game started. Switching it while the game runs would change the slider
	// under a menu that may already be built with the other choices, so it waits for the next start instead.
	std::optional<bool> enabledAtStart;
	bool toldAboutRestart = false;
}

SettingDefs NonStopPlayLengthMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Custom Nonstop Play Limits")
			.HoldableAs(Framework::Holdable::Never)
			.Default("off")
			.Hint("Replaces the choices on Nonstop Play's PLAY TIME slider with your own list, so you can pick "
				"longer sessions, or no limit, in the game. Changes take effect the next time the game starts.")
			.Heading(Framework::SettingHeading::Practice),
		SettingDef::String(kOptions, "Play time choices")
			.Hint("Minutes, separated by commas; 0 is no limit, which keeps playing until you leave Nonstop Play. "
				"Up to 31 choices of up to 24 hours (1440 minutes) each.")
			.Ini("Mod Settings", "NonStopPlayLengthOptions")
			.Default(Policy::kGameOptions)
			.WithEditor("PlayTimeList")
			.WithVisibleWhen(kEnabled),
	};
}

bool NonStopPlayLengthMod::IsEnabled(const ModContext& c) const {
	const bool requested = c.IsOn(kEnabled);
	if (!enabledAtStart)
		enabledAtStart = requested;
	else if (requested != *enabledAtStart && !toldAboutRestart) {
		toldAboutRestart = true;
		LOG_INFO("(" << kTag << ") Turning the mod " << (requested ? "on" : "off")
			<< " takes effect the next time the game starts" << std::endl);
	}
	return *enabledAtStart;
}

void NonStopPlayLengthMod::OnEnabled(ModContext& c) {
	Install(c);
}

// The choices are built once per game start (see LoadOptions), so a new list waits for the next start.
void NonStopPlayLengthMod::OnSettingsChanged(ModContext& c) {
	if (optionsLoaded && c.Value(kOptions) != loadedList)
		LOG_INFO("(" << kTag << ") The new play time choices take effect the next time the game starts" << std::endl);
}

void NonStopPlayLengthMod::OnDisabled(ModContext&) {
	Restore();
}

static Framework::ModRegistrar<NonStopPlayLengthMod> _nonStopPlayLengthModReg;
