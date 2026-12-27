#include "SongKeyPolicy.hpp"

#include <optional>
#include <string>

TEST(SongKeyPolicy, FromPreviewEventAccepts) {
	using SongKeyPolicy::FromPreviewEvent;

	EXPECT_EQ(FromPreviewEvent("Play_thembones_Preview"), "thembones") << "short key";
	EXPECT_EQ(FromPreviewEvent("Play_thembones_Invalid"), "thembones") << "previews switched off";
	// 54 characters: the old 50-character limit kept the previous song's key, so Riff Repeater speed and the looper
	// asked Wwise for the wrong song.
	EXPECT_EQ(FromPreviewEvent("Play_luthankyouscientistmyfameddisappearingact_Preview"),
		"luthankyouscientistmyfameddisappearingact") << "long custom song key";
	EXPECT_EQ(FromPreviewEvent("Play_" + std::string(SongKeyPolicy::kMaxEventLength - 13, 'k') + "_Preview"),
		std::string(SongKeyPolicy::kMaxEventLength - 13, 'k')) << "longest accepted event";
}

TEST(SongKeyPolicy, FromPreviewEventRejects) {
	using SongKeyPolicy::FromPreviewEvent;

	EXPECT_EQ(FromPreviewEvent("Play_" + std::string(SongKeyPolicy::kMaxEventLength - 12, 'k') + "_Preview"),
		std::nullopt) << "longer than the limit";
	// The old suffix test accepted any ending.
	EXPECT_EQ(FromPreviewEvent("Play_thembones"), std::nullopt) << "the song's own event is not a preview";
	EXPECT_EQ(FromPreviewEvent("Play_thembones_Stop"), std::nullopt) << "other suffix";
	EXPECT_EQ(FromPreviewEvent("Stop_thembones_Preview"), std::nullopt) << "no Play_ prefix";
	EXPECT_EQ(FromPreviewEvent("Play__Preview"), std::nullopt) << "empty key";
	EXPECT_EQ(FromPreviewEvent(""), std::nullopt) << "empty";
}

TEST(SongKeyPolicy, FromManifestAccepts) {
	using SongKeyPolicy::FromManifest;

	EXPECT_EQ(FromManifest("manifests/songs_dlc_thembones/thembones_lead.json"), "thembones") << "official package";
	EXPECT_EQ(FromManifest("manifests/songs_dlc_x/ThemBones_Lead.json"), "thembones") << "returned in lowercase";
	EXPECT_EQ(FromManifest("manifests/songs_dlc_x/my_song_bass.json"), "my_song") << "only the arrangement is cut off";
}

TEST(SongKeyPolicy, FromManifestRejects) {
	using SongKeyPolicy::FromManifest;

	EXPECT_EQ(FromManifest("audio/windows/song_thembones.bnk"), std::nullopt) << "not a manifest";
	EXPECT_EQ(FromManifest("manifests/songs_dlc_x/songs_dlc_x.hsan"), std::nullopt) << "other extension";
	EXPECT_EQ(FromManifest("manifests/songs_dlc_x/thembones.json"), std::nullopt) << "no arrangement";
	EXPECT_EQ(FromManifest("manifests/songs_dlc_x/_lead.json"), std::nullopt) << "empty key";
	EXPECT_EQ(FromManifest(""), std::nullopt) << "empty";
}
