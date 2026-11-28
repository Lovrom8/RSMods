#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace EnumerationWatchPolicy {
	inline constexpr auto kSettlePeriod = std::chrono::seconds{ 2 };
	using Clock = std::chrono::steady_clock;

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

	// The drain requests the refresh only once nothing is installing or loading.
	constexpr bool ShouldRequestRefresh(bool armed, bool draining, unsigned int waitingLoads, bool slotBusy) noexcept {
		return armed && !draining && waitingLoads == 0 && !slotBusy;
	}
}
