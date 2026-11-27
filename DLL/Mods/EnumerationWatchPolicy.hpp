#pragma once

#include <chrono>
#include <cstddef>
#include <string_view>

namespace EnumerationWatchPolicy {
	inline constexpr auto kSettlePeriod = std::chrono::seconds{ 2 };
	using Clock = std::chrono::steady_clock;

	constexpr bool IsRelevantChange(std::wstring_view name, bool isDirectory) noexcept {
		if (isDirectory)
			return true;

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

	constexpr bool IsSettled(Clock::time_point lastRelevant, Clock::time_point now) noexcept {
		return now - lastRelevant >= kSettlePeriod;
	}
}
