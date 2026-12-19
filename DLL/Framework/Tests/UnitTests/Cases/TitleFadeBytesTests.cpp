#include "Mods/TitleFadeBytes.hpp"

#include <cstdint>

TEST(TitleFadeBytes, PatchFragment) {
	for (const auto* site : { &TitleFadeBytes::kSite, &TitleOutBytes::kSite, &MainMenuFadeBytes::kSite }) {
		auto action = site->action;
		for (size_t i = 0; i < action.size(); ++i) {
			auto changed = site->action;
			changed[i] ^= 1;
			auto buffer = site->action;
			EXPECT_TRUE(!GfxDurationBytes::PatchFragment(*site, buffer, site->actionOffset, changed)) << "byte " << i;
			EXPECT_TRUE(buffer == site->action) << "byte " << i;
		}
		unsigned int mask = 0;
		for (uint32_t i = 0; i < GfxDurationBytes::kDurationSize; ++i) {
			unsigned char fragment = site->action[4 + i];
			EXPECT_TRUE(GfxDurationBytes::PatchFragment(*site, { &fragment, 1 }, site->DurationOffset() + i, action))
				<< "duration byte " << i;
			EXPECT_TRUE(fragment == site->duration[i]) << "duration byte " << i;
			mask |= GfxDurationBytes::DurationMask(*site, site->DurationOffset() + i, 1);
		}
		EXPECT_TRUE(mask == GfxDurationBytes::kDurationFullMask);
		auto buffer = action;
		EXPECT_TRUE(GfxDurationBytes::PatchFragment(*site, buffer, site->actionOffset, action));
		for (size_t i = 0; i < buffer.size(); ++i)
			EXPECT_TRUE(buffer[i] == (i >= 4 && i < 12 ? site->duration[i - 4] : action[i])) << "byte " << i;
	}
}
