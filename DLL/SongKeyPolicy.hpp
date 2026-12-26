#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

// Song keys, and the game texts that carry one.
namespace SongKeyPolicy {
	// Custom songs can have long keys, so the limit is generous.
	inline constexpr std::size_t kMaxEventLength = 255;

	// The game doesn't keep one case for a key, so keys are compared in lowercase.
	inline std::string Lower(std::string_view key) {
		std::string lower(key);
		std::transform(lower.begin(), lower.end(), lower.begin(),
			[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return lower;
	}

	// The current song's key comes from the game's preview event, "Play_<key>_Preview", or "Play_<key>_Invalid"
	// when song previews are switched off.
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

	// The lowercase key in the name of an arrangement's manifest,
	// "manifests/<package>/<song key>_<arrangement>.json".
	inline std::optional<std::string> FromManifest(std::string_view name) {
		if (!name.starts_with("manifests/") || !name.ends_with(".json"))
			return std::nullopt;

		const std::string_view file = name.substr(name.rfind('/') + 1);
		const std::size_t underscore = file.rfind('_');
		if (underscore == std::string_view::npos || underscore == 0)
			return std::nullopt;

		return Lower(file.substr(0, underscore));
	}
}
