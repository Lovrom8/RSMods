// The string colors made from the one color a user picks per string: a white, grey or black pick has no hue, and
// every color made from it must come out the same for every string instead of from whatever hue was left over.
#include "Mods/CollectColors.hpp"

namespace {
	bool IsGrey(const RSColor& c) {
		return std::fabs(c.r - c.g) < 0.002f && std::fabs(c.g - c.b) < 0.002f;
	}

	bool Same(const RSColor& a, const RSColor& b) {
		return std::fabs(a.r - b.r) < 0.002f && std::fabs(a.g - b.g) < 0.002f && std::fabs(a.b - b.b) < 0.002f;
	}

	float Lightness(const RSColor& c) {
		return CollectColors::ToHSL(c).l;
	}
}

TEST(CollectColors, GreyHasNoHueOrSaturation) {
	for (const float level : { 0.0f, 0.5f, 1.0f }) {
		int h = 123;
		float s = 0.77f;
		float l = -1.0f;
		CollectColors::RGB2HSL(level, level, level, h, s, l);
		EXPECT_EQ(h, 0) << "grey " << level << " sets the hue instead of keeping the caller's";
		EXPECT_EQ(s, 0.0f) << "grey " << level << " sets the saturation instead of keeping the caller's";
		EXPECT_FLOAT_EQ(l, level) << "grey " << level << " lightness";
	}

	int h = 0;
	float s = 0.0f;
	float l = 0.0f;
	CollectColors::RGB2HSL(0.0f, 0.0f, 1.0f, h, s, l);
	EXPECT_EQ(h, 240) << "blue keeps its hue";
	EXPECT_FLOAT_EQ(s, 1.0f) << "blue keeps its saturation";
}

TEST(CollectColors, WhiteStringColorsStayGrey) {
	const RSColor white(1.0f, 1.0f, 1.0f);

	for (const bool colorBlind : { false, true }) {
		const std::string ext = colorBlind ? "_CB" : "_N";
		const ColorMap first = CollectColors::BuildStringColors(white, 0, colorBlind);

		for (const char* name : { "Ambient", "Disabled", "Glow", "PegsTuning", "PegsInTune", "TextIndicator",
			"ForkParticles", "NotewayNormal", "NotewayAccent", "NotewayPreview" }) {
			const RSColor& color = first.at(name + ext);
			EXPECT_TRUE(IsGrey(color)) << name << ext << " made from white is grey, not tinted";

			// Every string picked white looks the same: no color depends on a hue left over from another string.
			for (int strIdx = 1; strIdx < 6; strIdx++)
				EXPECT_TRUE(Same(CollectColors::BuildStringColors(white, strIdx, colorBlind).at(name + ext), color))
					<< name << ext << " is the same on string " << strIdx << " as on string 0";
		}

		EXPECT_TRUE(Same(first.at("Enabled" + ext), white)) << "the string itself is the picked color";
		EXPECT_GE(Lightness(first.at("Glow" + ext)), Lightness(white) - 0.002f) << "a white string's highlight is white";
	}
}

TEST(CollectColors, GreyAfterColoredStringIgnoresItsHue) {
	// The derived colors share state; a colored string built first must not leak its hue into a grey one.
	const RSColor grey(0.5f, 0.5f, 0.5f);
	const ColorMap alone = CollectColors::BuildStringColors(grey, 2, true);
	CollectColors::BuildStringColors(RSColor(0.0f, 1.0f, 0.0f), 1, true);
	const ColorMap after = CollectColors::BuildStringColors(grey, 2, true);

	for (const auto& [key, color] : alone)
		EXPECT_TRUE(Same(after.at(key), color)) << key << " for a grey string doesn't depend on the string built before it";
}

TEST(CollectColors, RedStringDoesNotReuseLastColor) {
	// Red is hue 0; the colorblind ambient shifts it to -1. It must still be a red, whatever was made before it.
	const RSColor red(1.0f, 0.0f, 0.0f);
	CollectColors::BuildStringColors(RSColor(0.0f, 0.0f, 1.0f), 0, true);
	const RSColor afterBlue = CollectColors::BuildStringColors(red, 0, true).at("Ambient_CB");
	CollectColors::BuildStringColors(RSColor(0.0f, 1.0f, 0.0f), 0, true);
	const RSColor afterGreen = CollectColors::BuildStringColors(red, 0, true).at("Ambient_CB");

	EXPECT_TRUE(Same(afterBlue, afterGreen)) << "red's ambient doesn't depend on the color made before it";
	const float hue = CollectColors::ToHSL(afterBlue).h;
	EXPECT_TRUE(hue <= 10.0f || hue >= 350.0f) << "red's ambient is red, hue " << hue;
}

TEST(CollectColors, ColoredStringKeepsItsHue) {
	const RSColor blue(0.2f, 0.4f, 1.0f);
	const ColorMap colors = CollectColors::BuildStringColors(blue, 0, true);

	EXPECT_TRUE(Same(colors.at("Enabled_CB"), blue)) << "the string itself is the picked color";
	EXPECT_FALSE(IsGrey(colors.at("Glow_CB"))) << "a colored string's highlight keeps a hue";
	EXPECT_NEAR(CollectColors::ToHSL(colors.at("Glow_CB")).h, CollectColors::ToHSL(blue).h, 8.0f)
		<< "the highlight is near the picked hue";
	EXPECT_FALSE(IsGrey(colors.at("NotewayAccent_CB"))) << "colorblind noteway accent is tinted, not pure white";
	EXPECT_NEAR(CollectColors::ToHSL(colors.at("NotewayAccent_CB")).h, CollectColors::ToHSL(blue).h, 8.0f)
		<< "colorblind noteway accent is near the picked hue";
}
