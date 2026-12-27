#include "../stdafx.h"
#include "TuningSortMod.hpp"
#include "TuningSortInterface.hpp"
#include "TuningSortPolicy.hpp"
#include "../GameFolderPath.hpp"
#include "../GameJson.hpp"
#include "../MemUtil.hpp"

#include <fstream>
#include <sstream>

using Framework::GameVersion::Site;
using Framework::ModContext;
using Framework::SettingDef;
using Framework::SettingDefs;

namespace {
	// Every mod's settings share one key space, so keys carry the mod's name.
	constexpr char kFollowFile[] = "TuningSortFollowsFile";

	// songs::GetTuningSortKey(tuning, int* sum, string* key), cdecl. The sum it writes is the total of the absolute
	// string offsets; the tuning sort's comparator orders by it first, and a group header starts where it changes.
	constexpr Site kSortKey{ "tuning sort key", 0x0056D0B0, 0x16E860 };

	// The calls whose rows keep the sum where the list's tuning comparator reads it: +0x180 in the Learn a Song rows,
	// whose header check reads it too, and +0x160 in Score Attack's, whose sections follow the tuning names.
	constexpr std::array<Site, 5> kCalls = { {
		{ "song row", 0x00574658, 0x175CD1 },
		{ "song row arrangement", 0x005752B0, 0x1768ED },
		{ "Learn a Song list", 0x00658134, 0x258F53 },
		{ "Learn a Song list, second path", 0x00658330, 0x25914F },
		{ "Score Attack list", 0x0069EE67, 0x29F9D2 },
	} };

	using SortKeyFn = bool(__cdecl*)(std::uintptr_t tuning, int* sum, void* key);

	// The function and the order are set before any call is redirected and never change after.
	SortKeyFn g_originalSortKey = nullptr;
	TuningSortPolicy::Order g_order;
	std::atomic<bool> g_followFile = false;
	TuningSortInterface::AdjusterRegistry g_adjusters;
	TuningSortInterface::RsmodsTuningSortInfo g_info{
		sizeof(TuningSortInterface::RsmodsTuningSortInfo), TuningSortInterface::kVersion,
		TuningSortPolicy::kLargestStockSum, 0 };
	MemUtil::PreparedPatchSet g_patches;

	// The offsets are read, and a registered adjuster classifies the row, before the original: it releases the tuning.
	bool __cdecl SortKeyHook(std::uintptr_t tuning, int* sum, void* key) {
		TuningSortPolicy::Offsets offsets{};
		const bool read = GameJson::ReadStringOffsets(tuning, offsets);
		const std::uint32_t classification = g_adjusters.Classify(reinterpret_cast<const void*>(tuning));

		const bool result = g_originalSortKey(tuning, sum, key);
		if (!sum)
			return result;

		const int adjustedSum = g_adjusters.Adjust(classification, *sum);
		const TuningSortPolicy::Offsets* known = read ? &offsets : nullptr;
		const bool followFile = g_followFile.load(std::memory_order_relaxed);
		*sum = followFile ? g_order.Key(known, adjustedSum) : TuningSortPolicy::GameOrderKey(known, adjustedSum);
		return result;
	}

	// An empty order when there is no usable file; every tuning then keeps the game's order.
	TuningSortPolicy::Order LoadOrder() {
		std::ifstream file(PathNextToGame(L"RSMods\\CustomMods\\tuning.database.json"), std::ios::binary);
		if (!file)
			return {};

		std::ostringstream text;
		text << file.rdbuf();
		return TuningSortPolicy::FromTuningFile(text.str()).value_or(TuningSortPolicy::Order{});
	}

	// Stages every call's switch from the game's function to the hook; each call's bytes are checked here.
	bool PrepareCalls(std::uintptr_t sortKey) {
		std::array<MemUtil::PreparedPatchRequest, kCalls.size()> requests{};
		for (std::size_t i = 0; i < kCalls.size(); ++i) {
			const std::uintptr_t call = GameVersion::Resolve(kCalls[i]);
			if (!call)
				return false;

			requests[i] = MemUtil::CallRequest(call, sortKey, &SortKeyHook);
		}

		if (g_patches.Prepare(requests))
			return true;

		g_patches.Report("(TUNING SORT) Song-list tuning order");
		g_patches.Reset();
		return false;
	}

	// RSXR's struct, or nothing when dinput8.dll has no such export. Install path only: GetModuleHandleW and
	// GetProcAddress take the loader lock, which the song list's threads must never wait on.
	std::optional<TuningSortInterface::RsxrTuningSortInfo> ReadRsxrInfo() {
		const HMODULE dinput8 = GetModuleHandleW(L"dinput8.dll");
		if (!dinput8)
			return std::nullopt;

		const FARPROC getter = GetProcAddress(dinput8, "rsxr_get_tuning_sort_info");
		if (!getter)
			return std::nullopt;

		using GetInfoFn = const void*(__cdecl*)();
		const void* info = reinterpret_cast<GetInfoFn>(getter)();

		TuningSortInterface::RsxrTuningSortInfo copy{};
		if (!MemUtil::TryReadBytes(reinterpret_cast<std::uintptr_t>(info), &copy, sizeof(copy)))
			return std::nullopt;

		return copy;
	}

	// RSXR is asked only when the entry is not the game's own.
	TuningSortInterface::SortEntry ClassifyEntry(std::uintptr_t sortKey) {
		TuningSortInterface::EntryBytes bytes{};
		if (!MemUtil::TryReadBytes(sortKey, bytes.data(), bytes.size()))
			return TuningSortInterface::SortEntry::Unknown;

		const auto entry = TuningSortInterface::ClassifySortEntry(bytes, sortKey, nullptr);
		if (entry != TuningSortInterface::SortEntry::Unknown)
			return entry;

		const auto info = ReadRsxrInfo();
		return TuningSortInterface::ClassifySortEntry(bytes, sortKey, info ? &*info : nullptr);
	}

	// The flag is read by another mod's install path, which then registers instead of hooking the entry.
	void PublishEntryOwnership() {
		g_adjusters.SetOwnsEntry();
		std::atomic_ref<std::uint32_t> flags(g_info.flags);
		flags.store(TuningSortInterface::kOwnsSortEntry, std::memory_order_release);
	}

	void InstallSortKeyHook() {
		const std::uintptr_t sortKey = GameVersion::Resolve(kSortKey);
		if (!sortKey)
			return;

		const auto entry = ClassifyEntry(sortKey);
		if (entry == TuningSortInterface::SortEntry::Unknown) {
			LOG_WARNING("(TUNING SORT) Tuning sort key did not match; the game's tuning order stays" << std::endl);
			return;
		}

		const bool chained = entry == TuningSortInterface::SortEntry::Chained;

		g_order = LoadOrder();
		g_originalSortKey = reinterpret_cast<SortKeyFn>(sortKey);
		if (!PrepareCalls(sortKey))
			return;

		LOG_INFO("(TUNING SORT) " << g_order.Size() << " tunings in the tuning file" << std::endl);
		const auto result = g_patches.Commit();
		g_patches.Report("(TUNING SORT) Song-list tuning order");
		if (result != MemUtil::PatchResult::Installed && result != MemUtil::PatchResult::RollbackIncomplete)
			g_patches.Reset();

		if (result == MemUtil::PatchResult::Installed && chained)
			LOG_INFO("(TUNING SORT) entry hooked by RSXR, chained" << std::endl);
		else if (result == MemUtil::PatchResult::Installed)
			PublishEntryOwnership();
	}
}

SettingDefs TuningSortMod::Settings() const {
	return {
		SettingDef::Toggle(kFollowFile, "Sort Tunings in Tuning File Order")
			.Hint("When a song list is sorted by tuning, the tunings follow their order in RSMods' custom tunings "
				"file (CustomMods/tuning.database.json). Tunings that aren't in the file come after them. "
				"Applies the next time a song list opens, but a changed file needs a game restart.")
			.Heading(Framework::SettingHeading::Tuning),
	};
}

void TuningSortMod::OnInitialize(ModContext& c) {
	OnSettingsChanged(c);
	InstallSortKeyHook();
}

void TuningSortMod::OnSettingsChanged(ModContext& c) {
	g_followFile.store(c.IsOn(kFollowFile), std::memory_order_relaxed);
}

// RSXR reads this once at its install. A plain read: no allocation, lock, log or game call.
extern "C" __declspec(dllexport) const TuningSortInterface::RsmodsTuningSortInfo* __cdecl GetTuningSortInfo() {
	return &g_info;
}

// RSXR hands the sort its adjuster at its install. 1 when taken, 0 when refused.
extern "C" __declspec(dllexport) std::int32_t __cdecl RegisterTuningSortAdjuster(std::uint32_t version,
	TuningSortInterface::RsxrSortClassifyFn classify, TuningSortInterface::RsxrSortAdjustFn adjust) {
	return g_adjusters.Register(version, classify, adjust);
}

static Framework::ModRegistrar<TuningSortMod> _tuningSortModReg;
