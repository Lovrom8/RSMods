#pragma once

#include "../RSColor.h"

namespace CollectColors {
	// Every string color (Ambient_N, Glow_CB, ...) made from the color the user picked for the string.
	ColorMap BuildStringColors(const RSColor& stringColor, int strIdx, bool colorBlind);

	float Min(float fR, float fG, float fB);
	float Max(float fR, float fG, float fB);
	void RGB2HSL(float inR, float inG, float inB, int& outH, float& outS, float& outL);
	void HSL2RGB(float inH, float inS, float inL, float& outR, float& outG, float& outB);

	// Use Exact Colors.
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