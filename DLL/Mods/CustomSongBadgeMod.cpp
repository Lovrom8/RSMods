#include "../stdafx.h"
#include "CustomSongBadgeMod.hpp"

#include "../EngineString.hpp"
#include "SongSources.hpp"
#include "VerifiedSites.hpp"

#include <atomic>

using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;

// The song lists draw a black source badge on every row whose RS1Disc property is true, and the badge's
// text is the row's SKU property. Three functions copy those properties from a song entry into a row, so
// each of them gets a custom song's values from us instead. The entry itself is never changed, because the
// game sorts, filters and checks ownership with it.

namespace {
	constexpr char kEnabled[] = "CustomSongBadge";

	// The badge fits about seven characters.
	constexpr char kBadgeText[] = "CDLC";

	// Song entry fields, the same in both builds.
	constexpr uintptr_t kEntrySku = 0x198;
	constexpr uintptr_t kEntryRs1Disc = 0x1B3;

	// The patches stay in once placed, and the rows get the game's own values while this is off.
	std::atomic<bool> active{ false };

	bool HasBadge(uintptr_t entry) {
		return active.load(std::memory_order_acquire) && SongSources::IsCustom(*SongSources::GroupOf(entry));
	}

	const char* __cdecl RowSku(uintptr_t entry) {
		if (HasBadge(entry))
			return kBadgeText;

		return EngineStrings::Data(reinterpret_cast<EngineString*>(entry + kEntrySku));
	}

	bool __cdecl RowRs1Disc(uintptr_t entry) {
		const bool stock = *reinterpret_cast<const unsigned char*>(entry + kEntryRs1Disc) != 0;
		return stock || HasBadge(entry);
	}

	// --- Stubs, each called in place of the instructions that read the entry ---
	// EAX, ECX and EDX are free at every site: the game overwrites them before reading them again.

	// Entry in EAX, text wanted in EDI.
	__declspec(naked) void SkuIntoEdi() {
		__asm {
			push eax
			call RowSku
			add esp, 4
			mov edi, eax
			ret
		}
	}

	// Entry in EAX, text wanted in EAX.
	__declspec(naked) void SkuIntoEax() {
		__asm {
			push eax
			call RowSku
			add esp, 4
			ret
		}
	}

	// Entry in EBX. The game branches on the zero flag, which is set when RS1Disc is false.
	__declspec(naked) void Rs1DiscFromEbx() {
		__asm {
			push ebx
			call RowRs1Disc
			add esp, 4
			test al, al
			ret
		}
	}

	// Entry in EDI, otherwise as above.
	__declspec(naked) void Rs1DiscFromEdi() {
		__asm {
			push edi
			call RowRs1Disc
			add esp, 4
			test al, al
			ret
		}
	}

	// --- The three row builders: September 2022 VA, then Learn & Play RVA ---

	struct RowSite {
		Framework::GameVersion::Site site;
		const char* expected;
		void (*stub)();
	};

	constexpr char kSkuIntoEdiBytes[] = "39 88 AC 01 00 00 74 06 8B B8 98 01 00 00";
	constexpr char kSkuIntoEaxBytes[] = "05 98 01 00 00 8D 48 10 39 48 14 74 02 8B 00";
	constexpr char kRs1DiscFromEbxBytes[] = "80 BB B3 01 00 00 00";
	constexpr char kRs1DiscFromEdiBytes[] = "80 BF B3 01 00 00 00";

	const RowSite kSites[] = {
		{ { "Learn a Song SKU", 0x00653124, 0x00253F34 }, kSkuIntoEdiBytes, SkuIntoEdi },
		{ { "Learn a Song RS1Disc", 0x006533BC, 0x002541CC }, kRs1DiscFromEbxBytes, Rs1DiscFromEbx },
		{ { "Nonstop Play SKU", 0x0067DBDA, 0x0027E84A }, kSkuIntoEdiBytes, SkuIntoEdi },
		{ { "Nonstop Play RS1Disc", 0x0067DE3A, 0x0027EAAA }, kRs1DiscFromEdiBytes, Rs1DiscFromEdi },
		{ { "Tone Designer SKU", 0x00733FC2, 0x00334AC2 }, kSkuIntoEaxBytes, SkuIntoEax },
		{ { "Tone Designer RS1Disc", 0x007341CE, 0x00334CCE }, kRs1DiscFromEdiBytes, Rs1DiscFromEdi },
	};

	bool Install() {
		VerifiedSites::Group sites("CUSTOM SONG BADGE");
		for (const RowSite& row : kSites) {
			sites.Call(row.site.name, GameVersion::Resolve(row.site), { row.expected },
				reinterpret_cast<void*>(row.stub));
		}

		return sites.Install("Badge");
	}
}

SettingDefs CustomSongBadgeMod::Settings() const {
	return {
		SettingDef::Toggle(kEnabled, "Show a CDLC Badge on Custom Songs")
			.Default("on")
			.Hint("Shows a \"CDLC\" badge on custom songs in Learn a Song, Nonstop Play and Tone Designer, "
				"the way RS1 songs show \"RS1\".\n"
				"A song counts as custom when its package was made with the custom song tools.")
			.Heading(Framework::SettingHeading::SongsAndProfiles),
	};
}

bool CustomSongBadgeMod::IsEnabled(const ModContext& c) const {
	return c.IsOn(kEnabled);
}

void CustomSongBadgeMod::OnEnabled(ModContext&) {
	if (!installed)
		installed = Install();
	if (!installed)
		return;

	SongSources::StartScan();
	active.store(true, std::memory_order_release);
}

void CustomSongBadgeMod::OnDisabled(ModContext&) {
	active.store(false, std::memory_order_release);
}

static Framework::ModRegistrar<CustomSongBadgeMod> _customSongBadgeModReg;
