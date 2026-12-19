#include "../stdafx.h"
#include "TuningLabelsMod.hpp"
#include "../EngineString.hpp"
#include "../GameJson.hpp"
#include "../SongTuning.hpp"
#include "../TuningLabelPolicy.hpp"

#include <atomic>
#include <memory>
#include <stdexcept>
#include <string_view>

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;
using Framework::GameVersion::Site;

namespace {
	constexpr char kEnabled[] = "TuningLabelsEnabled";
	constexpr char kTag[] = "TUNING LABELS";

	// The game's text lookup takes the key as its last stack argument and copies a key that doesn't start with '$'
	// unchanged, so swapping the key pointer at the call is enough to show our own text.
	constexpr Site kTextLookup{ "text lookup", 0x007BF420, 0x3C0150 };
	// A wrapper around the lookup that takes the key as a string object in EAX.
	constexpr Site kLocalizeWrapper{ "localize wrapper", 0x0059CDD0, 0x19E1B0 };

	constexpr std::string_view kCustomTuningKey = "$[36576]";
	constexpr std::string_view kCapoKey = "$[30357]";

	enum class Source {
		// [EBP+0xC] points at the tuning's six string offsets.
		TunerOffsets,
		// EDI is the tuning object; [EBP+offset] is the arrangement it belongs to.
		ArrangementTuning,
		// [EBP+8] is the tuning object and [EBP+0xC] its cent offset; the arrangement is found through the caller.
		SongListTuning,
		// ESI is the capo fret's number value.
		CapoValueInEsi,
		// The capo fret is an int at [ESP+offset], ESP as it is at the call.
		CapoOnStack,
		// The capo fret is an int at [EBP+offset].
		CapoInFrame,
	};

	// Where a capo site keeps the string the game is about to overwrite with its capo notice. By then that string
	// holds the tuning's name.
	enum class Register { None, Ebx, Esi, Edi };

	struct TuningText {
		Register base = Register::None;
		int offset = 0;
		// The bytes just after the call, which show the string is at base + offset.
		const char* trail = nullptr;
	};

	struct LabelSite {
		Site call;
		bool throughWrapper;
		Source source;
		int septemberOffset;
		int learnAndPlayOffset;
		// The bytes just before the call, which pin down the frame layout the source relies on. ?? skips a byte.
		const char* leadIn;
		TuningText septemberTuning{};
		TuningText learnAndPlayTuning{};
	};

	constexpr LabelSite kSites[]{
		{ { "tuner tuning name", 0x005B7B1B, 0x1B906B }, false, Source::TunerOffsets, 0, 0,
			"8B 0D ?? ?? ?? ?? 50 6A 01 51 8B CB" },
		{ { "arrangement tuning name", 0x0056C833, 0x16DFE3 }, false, Source::ArrangementTuning, -0x88, -0x88,
			"8B 0D ?? ?? ?? ?? 50 6A 01 51 8B CE" },
		{ { "song list tuning name", 0x0056CF61, 0x16E711 }, false, Source::SongListTuning, 0, 0,
			"8B 0D ?? ?? ?? ?? 50 6A 01 51 8D 4D B4" },
		{ { "song details capo", 0x0075C694, 0x35D204 }, false, Source::CapoValueInEsi, 0, 0,
			"8B 0D ?? ?? ?? ?? 50 6A 01 51 8D 4D 88",
			{ Register::Ebx, 0, "8D 55 88 83 C4 0C 3B D3" },
			{ Register::Ebx, 0, "8D 55 88 83 C4 0C 3B D3" } },
		{ { "song list capo", 0x0069EF12, 0x29FA7D }, false, Source::CapoValueInEsi, 0, 0,
			"50 A1 ?? ?? ?? ?? 6A 01 50 8D 8C 24 98 01 00 00",
			{ Register::Edi, 0x114, "8D 8C 24 98 01 00 00 8D 87 14 01 00 00" },
			{ Register::Edi, 0x114, "8D 8C 24 98 01 00 00 8D 87 14 01 00 00" } },
		{ { "song row capo", 0x00574789, 0x175E02 }, false, Source::CapoOnStack, 0x54, 0x54,
			"50 A1 ?? ?? ?? ?? 6A 01 50 8D 8C 24 ?? ?? 00 00",
			{ Register::Esi, 0, "8D 8C 24 E8 01 00 00 83 C4 0C 3B CE" },
			{ Register::Esi, 0x138, "8D 8C 24 00 02 00 00 8D 86 38 01 00 00" } },
		{ { "song row arrangement capo", 0x00575340, 0x17697D }, false, Source::CapoOnStack, 0x40, 0x50,
			"50 A1 ?? ?? ?? ?? 6A 01 50 8D 8C 24 D8 00 00 00",
			{ Register::Esi, 0, "8D 8C 24 D8 00 00 00 83 C4 0C 3B CE" },
			{ Register::Edi, 0x138, "8D 8C 24 D8 00 00 00 8D 87 38 01 00 00" } },
		{ { "song options capo", 0x00627510, 0x2281E0 }, true, Source::CapoInFrame, -0x204, -0x204,
			"8D 85 70 FF FF FF 8D B5 40 FF FF FF",
			{ Register::Ebx, 0, "8B F3 E8" },
			{ Register::Ebx, 0, "8B F3 E8" } },
	};
	constexpr std::size_t kSiteCount = std::size(kSites);

	// The song list builders that ask for a tuning name, and where each keeps the arrangement it is naming.
	// savedRegisterSlot is where the tuning name function saved the caller's register, relative to its EBP.
	struct SongListCaller {
		Site returnAddress;
		int savedRegisterSlot;
		bool registerHoldsPointerToArrangement;
	};

	constexpr int kSavedEbx = -0x120;
	constexpr int kSavedEdi = -0x128;
	constexpr SongListCaller kSongListCallers[]{
		{ { "song row", 0x00574634, 0x175CAF }, kSavedEbx, true },
		{ { "song row arrangement", 0x0057528C, 0x1768CB }, kSavedEdi, true },
		{ { "song list", 0x0069EE45, 0x29F9B0 }, kSavedEbx, false },
	};
	// The two builds keep the first two arrangements in swapped registers.
	constexpr SongListCaller kSongListCallersLearnAndPlay[]{
		{ { "song row", 0x00574634, 0x175CAF }, kSavedEdi, true },
		{ { "song row arrangement", 0x0057528C, 0x1768CB }, kSavedEbx, true },
		{ { "song list", 0x0069EE45, 0x29F9B0 }, kSavedEbx, false },
	};

	// Filled at install, read by the stubs on the game's UI thread.
	struct ResolvedSite {
		std::uintptr_t call = 0;
		int offset = 0;
		// Register::None when the bytes after the call didn't match, so the capo label stands alone.
		TuningText tuning{};
	};
	std::array<ResolvedSite, kSiteCount> resolvedSites{};
	std::array<std::uintptr_t, std::size(kSongListCallers)> resolvedCallers{};
	std::uintptr_t textLookup = 0;
	std::uintptr_t localizeWrapper = 0;
	std::atomic<bool> active = false;

	// The registers and arguments the stubs leave on the stack, lowest address first.
	struct CallFrame {
		std::uintptr_t edi, esi, ebp, esp, ebx, edx, ecx, eax;
		std::uintptr_t flags;
		std::uintptr_t returnAddress;
		// Only a text lookup call has these.
		std::uintptr_t service;
		std::uintptr_t count;
		const char* key;
	};

	using GameJson::NumberOf;
	using GameJson::ReadInt;
	using GameJson::ReadObject;
	using GameJson::ReadStringOffsets;

	bool IsBassArrangement(std::uintptr_t arrangement) {
		int bass = 0;
		const std::uintptr_t properties = ReadObject(arrangement, "ArrangementProperties");
		return properties && ReadInt(properties, "pathBass", bass) && bass != 0;
	}

	std::uintptr_t SongListArrangement(std::uintptr_t ebp) {
		std::uintptr_t returnAddress = 0;
		if (!MemUtil::TryRead(ebp + 4, returnAddress))
			return 0;

		const auto& callers = GameVersion::IsLearnAndPlay() ? kSongListCallersLearnAndPlay : kSongListCallers;
		for (std::size_t i = 0; i < resolvedCallers.size(); ++i) {
			if (!resolvedCallers[i] || resolvedCallers[i] != returnAddress)
				continue;

			std::uintptr_t savedRegister = 0;
			if (!MemUtil::TryRead(ebp + callers[i].savedRegisterSlot, savedRegister))
				return 0;
			if (!callers[i].registerHoldsPointerToArrangement)
				return savedRegister;

			std::uintptr_t arrangement = 0;
			return MemUtil::TryRead(savedRegister, arrangement) ? arrangement : 0;
		}
		return 0;
	}

	bool TuningLabel(const CallFrame& frame, Source source, int offset, std::span<char> out) {
		std::array<int, 6> offsets{};
		int cents = 0;
		bool bass = false;

		switch (source) {
		case Source::TunerOffsets: {
			std::uintptr_t tuning = 0;
			if (!MemUtil::TryRead(frame.ebp + 0xC, tuning) || !MemUtil::TryRead(tuning, offsets))
				return false;
			bass = SongTuning::IsOnBassPath();
			break;
		}
		case Source::ArrangementTuning: {
			std::uintptr_t arrangement = 0;
			if (!ReadStringOffsets(frame.edi, offsets) || !MemUtil::TryRead(frame.ebp + offset, arrangement))
				return false;
			ReadInt(arrangement, "CentOffset", cents);
			bass = IsBassArrangement(arrangement);
			break;
		}
		case Source::SongListTuning: {
			std::uintptr_t tuning = 0;
			if (!MemUtil::TryRead(frame.ebp + 8, tuning) || !MemUtil::TryRead(frame.ebp + 0xC, cents)
				|| !ReadStringOffsets(tuning, offsets))
				return false;
			bass = IsBassArrangement(SongListArrangement(frame.ebp));
			break;
		}
		default:
			return false;
		}

		return TuningLabelPolicy::FormatNotes(offsets, bass, out) && TuningLabelPolicy::AppendReference(cents, out);
	}

	// The text of the string at the site's tuning location, or empty if there is none or it can't be read.
	std::string_view ReadTuningText(const CallFrame& frame, const TuningText& where,
		std::array<char, TuningLabelPolicy::kLabelCapacity>& buffer) {
		std::uintptr_t base = 0;
		switch (where.base) {
		case Register::Ebx: base = frame.ebx; break;
		case Register::Esi: base = frame.esi; break;
		case Register::Edi: base = frame.edi; break;
		default: return {};
		}
		if (!base)
			return {};

		const std::uintptr_t address = base + where.offset;
		EngineString text{};
		if (!MemUtil::TryRead(address, text))
			return {};

		const std::uintptr_t start = text.endOfStorage == reinterpret_cast<char*>(address + offsetof(EngineString, finish))
			? address : reinterpret_cast<std::uintptr_t>(text.data);
		const std::uintptr_t end = reinterpret_cast<std::uintptr_t>(text.finish);
		if (!start || end <= start || end - start >= buffer.size())
			return {};
		if (!MemUtil::TryReadBytes(start, buffer.data(), end - start))
			return {};
		return std::string_view(buffer.data(), end - start);
	}

	bool CapoLabel(const CallFrame& frame, Source source, int offset, const TuningText& tuning, std::span<char> out) {
		// ESP as it was at the call, before the return address went on the stack.
		const std::uintptr_t callEsp = reinterpret_cast<std::uintptr_t>(&frame.returnAddress) + 4;
		int fret = 0;

		switch (source) {
		case Source::CapoValueInEsi:
			if (!NumberOf(frame.esi, fret))
				return false;
			break;
		case Source::CapoOnStack:
			if (!MemUtil::TryRead(callEsp + offset, fret))
				return false;
			break;
		case Source::CapoInFrame:
			if (!MemUtil::TryRead(frame.ebp + offset, fret))
				return false;
			break;
		default:
			return false;
		}

		std::array<char, TuningLabelPolicy::kLabelCapacity> buffer{};
		return TuningLabelPolicy::FormatTuningWithCapo(ReadTuningText(frame, tuning, buffer), fret, out);
	}

	bool StartsWith(const char* text, std::string_view prefix) {
		std::array<char, 8> start{};
		static_assert(sizeof(start) >= kCustomTuningKey.size() && sizeof(start) >= kCapoKey.size());
		if (!text || !MemUtil::TryReadBytes(reinterpret_cast<std::uintptr_t>(text), start.data(), prefix.size()))
			return false;
		return std::string_view(start.data(), prefix.size()) == prefix;
	}

	thread_local std::array<char, TuningLabelPolicy::kLabelCapacity> label{};

	// The text for the call that just happened, or null to keep the game's own.
	const char* Replacement(const CallFrame& frame, const char* key) {
		if (!active.load(std::memory_order_acquire))
			return nullptr;

		const std::uintptr_t call = frame.returnAddress - 5;
		for (std::size_t i = 0; i < kSiteCount; ++i) {
			if (resolvedSites[i].call != call)
				continue;

			const LabelSite& site = kSites[i];
			const bool capo = site.source == Source::CapoValueInEsi || site.source == Source::CapoOnStack
				|| site.source == Source::CapoInFrame;
			if (!StartsWith(key, capo ? kCapoKey : kCustomTuningKey))
				return nullptr;

			const bool made = capo
				? CapoLabel(frame, site.source, resolvedSites[i].offset, resolvedSites[i].tuning, label)
				: TuningLabel(frame, site.source, resolvedSites[i].offset, label);
			return made ? label.data() : nullptr;
		}
		return nullptr;
	}

	void __stdcall SwapLookupKey(CallFrame* frame) {
		if (const char* text = Replacement(*frame, frame->key))
			frame->key = text;
	}

	// Points the wrapper at a string object holding our text; the caller's own key object is left alone.
	thread_local EngineString replacementKey{};

	void __stdcall SwapWrapperKey(CallFrame* frame) {
		const auto* key = reinterpret_cast<EngineString*>(frame->eax);
		EngineString copy{};
		if (!MemUtil::TryRead(frame->eax, copy))
			return;

		const char* text = copy.endOfStorage == reinterpret_cast<const char*>(&key->finish)
			? reinterpret_cast<const char*>(key) : copy.data;
		const char* replacement = Replacement(*frame, text);
		if (!replacement)
			return;

		const std::size_t length = std::string_view(replacement).size();
		replacementKey.data = const_cast<char*>(replacement);
		replacementKey.finish = const_cast<char*>(replacement) + length;
		replacementKey.endOfStorage = replacementKey.finish + 1;
		frame->eax = reinterpret_cast<std::uintptr_t>(&replacementKey);
	}

	__declspec(naked) void LookupCallStub() {
		__asm {
			pushfd
			pushad
			push esp
			call SwapLookupKey
			popad
			popfd
			jmp dword ptr [textLookup]
		}
	}

	__declspec(naked) void WrapperCallStub() {
		__asm {
			pushfd
			pushad
			push esp
			call SwapWrapperKey
			popad
			popfd
			jmp dword ptr [localizeWrapper]
		}
	}

	struct LeadIn {
		std::array<std::uint8_t, 24> bytes{};
		std::array<std::uint8_t, 24> mask{};
		std::size_t length = 0;
	};

	bool ParseLeadIn(const char* text, LeadIn& out) {
		for (const char* p = text; *p;) {
			if (*p == ' ') {
				++p;
				continue;
			}
			if (out.length == out.bytes.size() || !p[1])
				return false;

			if (p[0] == '?' && p[1] == '?') {
				out.mask[out.length++] = 0x00;
			}
			else {
				const int value = std::stoi(std::string(p, 2), nullptr, 16);
				out.bytes[out.length] = static_cast<std::uint8_t>(value);
				out.mask[out.length++] = 0xFF;
			}
			p += 2;
		}
		return out.length > 0;
	}

	// The call site's address if its lead-in bytes are the ones the frame reads were worked out from.
	std::uintptr_t CheckedCall(const LabelSite& site) {
		LeadIn leadIn;
		if (!ParseLeadIn(site.leadIn, leadIn))
			return 0;

		const auto back = [&](std::uintptr_t address) { return address ? address - leadIn.length : 0; };
		const Site start{ site.call.name, back(site.call.september2022Va), back(site.call.learnAndPlayRva) };
		const std::uintptr_t checked = GameVersion::CheckedSite(kTag, start, leadIn.bytes.data(), leadIn.mask.data(),
			leadIn.length);
		return checked ? checked + leadIn.length : 0;
	}

	// The site's tuning location for this build if the bytes after its call match, so a capo label can keep the
	// tuning in front of it.
	TuningText CheckedTuningText(const LabelSite& site) {
		const TuningText& wanted = GameVersion::IsLearnAndPlay() ? site.learnAndPlayTuning : site.septemberTuning;
		LeadIn trail;
		if (wanted.base == Register::None || !wanted.trail || !ParseLeadIn(wanted.trail, trail))
			return {};

		const auto after = [](std::uintptr_t address) { return address ? address + 5 : 0; };
		const Site start{ site.call.name, after(site.call.september2022Va), after(site.call.learnAndPlayRva) };
		if (!GameVersion::CheckedSite(kTag, start, trail.bytes.data(), trail.mask.data(), trail.length))
			return {};
		return wanted;
	}

	std::unique_ptr<MemUtil::PreparedPatchSet> patches;

	void ResolveSites() {
		textLookup = GameVersion::Resolve(kTextLookup);
		localizeWrapper = GameVersion::Resolve(kLocalizeWrapper);
		for (std::size_t i = 0; i < kSiteCount; ++i) {
			const bool learnAndPlay = GameVersion::IsLearnAndPlay();
			resolvedSites[i].call = CheckedCall(kSites[i]);
			resolvedSites[i].offset = learnAndPlay ? kSites[i].learnAndPlayOffset : kSites[i].septemberOffset;
			resolvedSites[i].tuning = resolvedSites[i].call ? CheckedTuningText(kSites[i]) : TuningText{};
		}
		for (std::size_t i = 0; i < resolvedCallers.size(); ++i)
			resolvedCallers[i] = GameVersion::Resolve(kSongListCallers[i].returnAddress);
	}

	void Install() {
		ResolveSites();
		if (!textLookup || !localizeWrapper)
			throw std::runtime_error("Tuning labels are not mapped for this game version");

		std::vector<MemUtil::PreparedPatchRequest> requests;
		for (std::size_t i = 0; i < kSiteCount; ++i) {
			if (!resolvedSites[i].call)
				continue;

			MemUtil::PreparedPatchRequest request{};
			request.address = reinterpret_cast<LPVOID>(resolvedSites[i].call);
			request.kind = MemUtil::PreparedPatchKind::Call;
			request.expectedTarget = kSites[i].throughWrapper ? localizeWrapper : textLookup;
			request.replacementTarget = reinterpret_cast<std::uintptr_t>(kSites[i].throughWrapper
				? &WrapperCallStub : &LookupCallStub);
			request.length = 5;
			requests.push_back(request);
		}
		if (requests.empty())
			throw std::runtime_error("No tuning label site matched this game version");

		auto prepared = std::make_unique<MemUtil::PreparedPatchSet>();
		active.store(true, std::memory_order_release);
		if (!prepared->Prepare(requests) || prepared->Commit() != MemUtil::PatchResult::Installed) {
			active.store(false, std::memory_order_release);
			prepared->Report("(TUNING LABELS) Install");
			throw std::runtime_error("Tuning labels could not be installed");
		}

		patches = std::move(prepared);
		const auto withTuning = std::count_if(resolvedSites.begin(), resolvedSites.end(),
			[](const ResolvedSite& site) { return site.tuning.base != Register::None; });
		LOG_INFO("(" << kTag << ") Installed at " << requests.size() << " of " << kSiteCount << " sites; "
			<< withTuning << " capo sites keep the tuning" << std::endl);
	}

	void Restore() {
		if (!patches)
			return;

		// A label request already inside a stub finishes on its own; new ones go straight to the game.
		active.store(false, std::memory_order_release);
		const auto result = patches->Rollback();
		if (result != MemUtil::PatchResult::Original) {
			patches->Report("(TUNING LABELS) Restore");
			return;
		}
		patches.reset();
		LOG_INFO("(" << kTag << ") Restored" << std::endl);
	}
}

SettingDefs TuningLabelsMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Show Tuning Notes and Capo Fret")
			.Default("off")
			.Hint("Shows a custom tuning's open-string notes (like \"D A D G B E\") instead of \"CUSTOM TUNING\", "
				"and the tuning with its capo fret (like \"E Standard | Capo 2\", or \"Capo 2nd Fret\" when there is "
				"no room for both) instead of \"Requires Capo\".")
			.Heading(Framework::SettingHeading::Tuning),
	};
}

bool TuningLabelsMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);
}

void TuningLabelsMod::OnEnabled(ModContext&) {
	Install();
}

void TuningLabelsMod::OnDisabled(ModContext&) {
	Restore();
}

static Framework::ModRegistrar<TuningLabelsMod> _tuningLabelsModReg;
