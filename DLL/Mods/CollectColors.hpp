#pragma once

#include "../RSColor.h"

namespace CollectColors {
	RSColor GetAmbientStringColor(int stringHue, bool colorBlind);
	RSColor GetDisabledStringColor(int stringHue, float stringSaturation, float stringLightness, bool colorBlind);
	RSColor GetGlowStringColor(int stringHue);
	RSColor GetTuningPegColor(int stringHue);
	RSColor GetPegResetColor();
	RSColor GetPegSuccessColor(bool colorBlind);
	RSColor GetPegInTuneColor(int stringHue, bool colorBlind);
	RSColor GetPegOutTuneColor();
	RSColor GetRegTextIndicatorColor(int stringHue, bool colorBlind);
	RSColor GetRegForkParticlesColor(int stringHue, bool colorBlind);
	RSColor GetNotewayNormalColor(int stringHue, float stringSaturation, float stringLightness, bool colorBlind);
	RSColor GetNotewayAccentColor(int stringHue, bool colorBlind);
	RSColor GetNotewayPreviewColor(int stringHue, bool colorBlind);
	RSColor GetGuitarcadeMainColor(int stringHue, int stringNumber, bool colorBlind);
	RSColor GetGuitarcadeAdditiveColor(int stringHue, int stringNumber, bool colorBlind);
	RSColor GetGuitarcadeUIColor(int stringHue, int stringNumber, bool colorBlind);

	// Every string color (Ambient_N, Glow_CB, ...) made from the color the user picked for the string.
	ColorMap BuildStringColors(const RSColor& stringColor, int strIdx, bool colorBlind);

	float Min(float fR, float fG, float fB);
	float Max(float fR, float fG, float fB);
	void SetColors(RSColor);
	void RGB2HSL(float inR, float inG, float inB, int& outH, float& outS, float& outL);
	void HSL2RGB(float inH, float inS, float inL, float& outR, float& outG, float& outB);

	RSColor GetColor();
	inline int H;
	inline float S, L, R, G, B;

	// Use Exact Colors. These keep no shared state, unlike the H / S / L above.
	struct HSLColor {
		// Degrees, [0, 360)
		float h = 0.0f;
		float s = 0.0f;
		float l = 0.0f;
	};

	HSLColor ToHSL(const RSColor& color);
	// Wraps any hue and clamps saturation and lightness to [0, 1].
	RSColor FromHSL(const HSLColor& color);
	// Moves pixel, shaded for anchor, to the same shade of target: the hue shifts by target - anchor, the saturation
	// scales, and the lightness is remapped so anchor's lands on target's. Returns pixel when target == anchor.
	RSColor Recolor(const RSColor& pixel, const RSColor& anchor, const RSColor& target);
	float ColorDistance(const RSColor& a, const RSColor& b);
	// Index of the candidate closest to target; ties go to preferred, which must be a valid index.
	size_t NearestColor(const RSColor& target, const ColorList& candidates, size_t preferred);
};