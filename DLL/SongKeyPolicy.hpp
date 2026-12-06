#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

// The current song's key comes from the game's preview event, "Play_<key>_Preview", or "Play_<key>_Invalid" when
// song previews are switched off. Custom songs can have long keys, so the limit is generous.
namespace SongKeyPolicy {
	inline constexpr std::size_t kMaxEventLength = 255;

	inline std::optional<std::string> FromPreviewEvent(std::string_view event) {
		constexpr std::string_view prefix = "Play_";
		constexpr std::array<std::string_view, 2> suffixes{ "_Preview", "_Invalid" };
		if (event.size() > kMaxEventLength || !event.starts_with(prefix))
			return std::nullopt;

		for (const auto suffix : suffixes) {
			if (event.size() > prefix.size() + suffix.size() && event.ends_with(suffix))
				return std::string(event.substr(prefix.size(), event.size() - prefix.size() - suffix.size()));
		}
		return std::nullopt;
	}
}
