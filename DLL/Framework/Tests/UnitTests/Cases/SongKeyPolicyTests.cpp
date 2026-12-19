#include "SongKeyPolicy.hpp"

#include <optional>
#include <string>

namespace {
	testing::AssertionResult Is(const std::optional<std::string>& actual, const std::optional<std::string>& expected) {
		if (actual == expected)
			return testing::AssertionSuccess();

		return testing::AssertionFailure() << "expected: [" << expected.value_or("<none>") << "]\n    actual:   ["
			<< actual.value_or("<none>") << "]";
	}
}

TEST(SongKeyPolicy, FromPreviewEventAccepts) {
	using SongKeyPolicy::FromPreviewEvent;

	EXPECT_TRUE(Is(FromPreviewEvent("Play_thembones_Preview"), "thembones")) << "short key";
	EXPECT_TRUE(Is(FromPreviewEvent("Play_thembones_Invalid"), "thembones")) << "previews switched off";
	// 54 characters: the old 50-character limit kept the previous song's key, so Riff Repeater speed and the looper
	// asked Wwise for the wrong song.
	EXPECT_TRUE(Is(FromPreviewEvent("Play_luthankyouscientistmyfameddisappearingact_Preview"),
		"luthankyouscientistmyfameddisappearingact")) << "long custom song key";
	EXPECT_TRUE(Is(FromPreviewEvent("Play_" + std::string(SongKeyPolicy::kMaxEventLength - 13, 'k') + "_Preview"),
		std::string(SongKeyPolicy::kMaxEventLength - 13, 'k'))) << "longest accepted event";
}

TEST(SongKeyPolicy, FromPreviewEventRejects) {
	using SongKeyPolicy::FromPreviewEvent;

	EXPECT_TRUE(Is(FromPreviewEvent("Play_" + std::string(SongKeyPolicy::kMaxEventLength - 12, 'k') + "_Preview"),
		std::nullopt)) << "longer than the limit";
	// The old suffix test accepted any ending.
	EXPECT_TRUE(Is(FromPreviewEvent("Play_thembones"), std::nullopt)) << "the song's own event is not a preview";
	EXPECT_TRUE(Is(FromPreviewEvent("Play_thembones_Stop"), std::nullopt)) << "other suffix";
	EXPECT_TRUE(Is(FromPreviewEvent("Stop_thembones_Preview"), std::nullopt)) << "no Play_ prefix";
	EXPECT_TRUE(Is(FromPreviewEvent("Play__Preview"), std::nullopt)) << "empty key";
	EXPECT_TRUE(Is(FromPreviewEvent(""), std::nullopt)) << "empty";
}
