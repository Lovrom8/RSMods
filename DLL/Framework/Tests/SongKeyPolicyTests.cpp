#include "../../SongKeyPolicy.hpp"

#include <iostream>
#include <optional>
#include <string>

namespace {
	int g_failures = 0;

	void Check(const std::string& name, const std::optional<std::string>& actual, const std::optional<std::string>& expected) {
		if (actual == expected) {
			std::cout << "  PASS  " << name << "\n";
			return;
		}
		++g_failures;
		std::cout << "  FAIL  " << name << "\n    expected: [" << expected.value_or("<none>") << "]\n    actual:   ["
			<< actual.value_or("<none>") << "]\n";
	}
}

int main() {
	std::cout << "SongKey policy tests\n";
	using SongKeyPolicy::FromPreviewEvent;

	Check("short key", FromPreviewEvent("Play_thembones_Preview"), "thembones");
	Check("previews switched off", FromPreviewEvent("Play_thembones_Invalid"), "thembones");
	// 54 characters: the old 50-character limit kept the previous song's key, so Riff Repeater speed and the looper
	// asked Wwise for the wrong song.
	Check("long custom song key", FromPreviewEvent("Play_luthankyouscientistmyfameddisappearingact_Preview"),
		"luthankyouscientistmyfameddisappearingact");
	Check("longest accepted event", FromPreviewEvent("Play_" + std::string(SongKeyPolicy::kMaxEventLength - 13, 'k') + "_Preview"),
		std::string(SongKeyPolicy::kMaxEventLength - 13, 'k'));
	Check("longer than the limit", FromPreviewEvent("Play_" + std::string(SongKeyPolicy::kMaxEventLength - 12, 'k') + "_Preview"),
		std::nullopt);
	// The old suffix test accepted any ending.
	Check("the song's own event is not a preview", FromPreviewEvent("Play_thembones"), std::nullopt);
	Check("other suffix", FromPreviewEvent("Play_thembones_Stop"), std::nullopt);
	Check("no Play_ prefix", FromPreviewEvent("Stop_thembones_Preview"), std::nullopt);
	Check("empty key", FromPreviewEvent("Play__Preview"), std::nullopt);
	Check("empty", FromPreviewEvent(""), std::nullopt);

	if (g_failures) {
		std::cout << g_failures << " FAILED\n";
		return 1;
	}
	std::cout << "SongKey policy ALL PASS\n";
	return 0;
}
