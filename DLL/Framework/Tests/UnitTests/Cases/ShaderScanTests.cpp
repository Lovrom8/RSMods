#include "Framework/ShaderScan.hpp"

#include <string>
#include <string_view>

namespace {
	const auto kSong = "appid.appid\nsongs/arr/song_lead.xml\naudio/windows/song.wem\n";
}

TEST(ShaderScan, ProvesNoShaders) {
	using Framework::ShaderScan::ProvesNoShaders;
	EXPECT_TRUE(ProvesNoShaders(kSong, 3));
	EXPECT_TRUE(ProvesNoShaders("appid.appid\nsongs\\arr\\song.json", 2));
}

TEST(ShaderScan, ShaderFilesAreNotProof) {
	using Framework::ShaderScan::ProvesNoShaders;
	for (const auto name : { "Shaders/Generated/cache.sha1", "shaders/generated/cache",
		"data/SHADERS/GENERATED/cache", "Shaders\\Generated\\cache.sha1", "cache.cso",
		"material.fx", "program.hlsl", "cache.nsb", "some_shader.bin" }) {
		EXPECT_TRUE(!ProvesNoShaders(std::string("appid.appid\n") + name, 2)) << name;
	}
}

TEST(ShaderScan, MalformedListsAreNotProof) {
	using Framework::ShaderScan::ProvesNoShaders;
	EXPECT_TRUE(!ProvesNoShaders({}, 0));
	EXPECT_TRUE(!ProvesNoShaders({}, 1));
	EXPECT_TRUE(!ProvesNoShaders(kSong, 2));
	EXPECT_TRUE(!ProvesNoShaders(kSong, 4));
	EXPECT_TRUE(!ProvesNoShaders("appid.appid\n\nsong.json", 3));
	EXPECT_TRUE(!ProvesNoShaders(std::string_view("appid.appid\0song.json", 21), 1));
	for (const auto name : { "../song.json", "songs/../song.json", "songs/./song.json",
		"/song.json", "c:/song.json", "songs/", "songs//song.json", "song.json\r" }) {
		EXPECT_TRUE(!ProvesNoShaders(name, 1)) << name;
	}
}

TEST(ShaderScan, ShouldSkip) {
	using Framework::ShaderScan::ShouldSkip;
	for (const bool enabled : { false, true })
		for (const bool installing : { false, true })
			for (const bool proven : { false, true })
				EXPECT_TRUE(ShouldSkip(enabled, installing, proven) == (enabled && installing && proven))
					<< enabled << installing << proven;
}
