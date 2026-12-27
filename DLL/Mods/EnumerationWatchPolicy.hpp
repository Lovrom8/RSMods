#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <set>
#include <vector>

namespace EnumerationWatchPolicy {
	inline constexpr auto kSettlePeriod = std::chrono::seconds{ 1 };
	inline constexpr auto kFollowUpPollPeriod = std::chrono::seconds{ 1 };
	inline constexpr double kMaxWarmWaitMs = 5000.0;
	using Clock = std::chrono::steady_clock;

	constexpr bool WarmWaitExpired(double elapsedMs) noexcept {
		return elapsedMs >= kMaxWarmWaitMs;
	}

	enum class RescanProbeResult {
		Ready,
		SharingViolation,
		ChangedDuringProbe,
		OtherFailure,
	};

	constexpr RescanProbeResult ClassifyRescanProbe(bool opened, bool sharingViolation, bool stable) noexcept {
		if (!stable)
			return RescanProbeResult::ChangedDuringProbe;
		if (opened)
			return RescanProbeResult::Ready;
		return sharingViolation ? RescanProbeResult::SharingViolation : RescanProbeResult::OtherFailure;
	}

	constexpr bool ShouldDeferRescanPackage(RescanProbeResult result) noexcept {
		return result == RescanProbeResult::SharingViolation
			|| result == RescanProbeResult::ChangedDuringProbe;
	}

	// Rescan as soon as one skipped package is ready; the rescan defers the still-locked ones again.
	constexpr bool ShouldRequestFollowUp(unsigned int pending, unsigned int ready) noexcept {
		return pending != 0 && ready != 0;
	}

	enum class ChangeAction {
		Added,
		Removed,
		Modified,
		RenamedOldName,
		RenamedNewName,
		Unknown,
	};

	constexpr bool EndsWithPsarc(std::wstring_view name) noexcept {
		constexpr std::wstring_view suffix = L".psarc";
		if (name.size() < suffix.size())
			return false;

		name.remove_prefix(name.size() - suffix.size());
		for (std::size_t i = 0; i < suffix.size(); ++i) {
			wchar_t character = name[i];
			if (character >= L'A' && character <= L'Z')
				character = static_cast<wchar_t>(character + (L'a' - L'A'));
			if (character != suffix[i])
				return false;
		}
		return true;
	}

	constexpr bool HasNoExtensionInLastComponent(std::wstring_view name) noexcept {
		const std::size_t separator = name.find_last_of(L'\\');
		const std::wstring_view component = name.substr(separator == std::wstring_view::npos ? 0 : separator + 1);
		const std::size_t dot = component.find_last_of(L'.');
		return dot == std::wstring_view::npos || dot == 0;
	}

	constexpr bool IsRelevantChange(std::wstring_view name, bool isDirectory, ChangeAction action) noexcept {
		if (action == ChangeAction::Unknown)
			return false;
		if (EndsWithPsarc(name))
			return true;

		if (action == ChangeAction::Removed || action == ChangeAction::RenamedOldName) {
			return HasNoExtensionInLastComponent(name);
		}

		return isDirectory;
	}

	constexpr bool IsSettled(Clock::time_point lastRelevant, Clock::time_point now) noexcept {
		return now - lastRelevant >= kSettlePeriod;
	}

	constexpr bool ShouldRefreshSongList(bool pending, std::uint32_t state) noexcept {
		return pending && state == 0x12;
	}

	inline constexpr std::uint32_t kSongListRowStride = 0x220;
	inline constexpr int kSongListRearms = 3;
	inline constexpr auto kSongListRearmDelay = std::chrono::milliseconds{ 300 };

	// Row count from the list's row vector bounds; -1 when the bounds are not a whole number of rows.
	constexpr int SongListRowCount(std::uint32_t begin, std::uint32_t end) noexcept {
		if (!begin || end < begin || (end - begin) % kSongListRowStride != 0)
			return -1;
		return static_cast<int>((end - begin) / kSongListRowStride);
	}

	enum class RefreshFollowUp { Done, Rearm, GiveUp, Unknown };

	// After a consumed refresh: unchanged rows mean the rebuild may have run before the headers merged.
	constexpr RefreshFollowUp NextRefreshStep(int rowsBefore, int rowsNow, int rearmsLeft) noexcept {
		if (rowsBefore < 0 || rowsNow < 0)
			return RefreshFollowUp::Unknown;
		if (rowsNow != rowsBefore)
			return RefreshFollowUp::Done;
		return rearmsLeft > 0 ? RefreshFollowUp::Rearm : RefreshFollowUp::GiveUp;
	}

	// Path part of a rescan snapshot line ("path|size|time" or "path|missing").
	inline std::string_view SnapshotLinePath(std::string_view line) noexcept {
		return line.substr(0, line.find('|'));
	}

	// Paths in the previous snapshot that the new one no longer lists.
	inline std::vector<std::string> VanishedPaths(const std::vector<std::string>& before,
		const std::vector<std::string>& after, const std::vector<std::string>& deferred = {}) {
		std::set<std::string, std::less<>> present;
		for (const auto& line : after)
			present.emplace(SnapshotLinePath(line));
		for (const auto& path : deferred)
			present.emplace(path);
		std::vector<std::string> vanished;
		for (const auto& line : before) {
			const auto path = SnapshotLinePath(line);
			if (present.find(path) == present.end())
				vanished.emplace_back(path);
		}
		return vanished;
	}

	// A file that left and came back is still registered, so the game rejects it as a duplicate
	// and no registration would ask for a song-list refresh.
	constexpr bool IsReturnedUnregistered(bool wasVanished, bool registered) noexcept {
		return wasVanished && !registered;
	}

	// A menu opened during the first scan can already have a partial list.
	constexpr bool ShouldArmRefresh(unsigned int scan, bool menuStarted, bool addedPackages) noexcept {
		return addedPackages && (scan > 1 || menuStarted);
	}

	// The drain requests the refresh only once nothing is installing or loading.
	constexpr bool ShouldRequestRefresh(bool armed, bool draining, unsigned int waitingLoads, bool slotBusy) noexcept {
		return armed && !draining && waitingLoads == 0 && !slotBusy;
	}

	// On boot scan 1, report newly added DLC from cache misses (capped at loaded DLC);
	// on in-session rescans, report the delta since scan start.
	constexpr unsigned int NewDlcCount(unsigned int scanCount, unsigned int dlc,
		unsigned int dlcAtStart, unsigned int bootCacheMisses) noexcept {
		if (scanCount == 1)
			return bootCacheMisses < dlc ? bootCacheMisses : dlc;

		return dlc >= dlcAtStart ? dlc - dlcAtStart : 0;
	}
}
