#include "CollectColors.hpp"

#include <algorithm>
#include <array>
#include <cmath>

/*
This is probably pretty janky, but it's based on the research I did below
https://docs.google.com/spreadsheets/d/1X3UjY68Z5oOuZpV_UpckOy-G-XZe7lWaskc31C7FxOs/edit?usp=sharing
*/

namespace {
	struct Shade {
		// Degrees from the string's hue
		int hueShift;
		float saturation;
		float lightness;
	};

	struct DerivedColor {
		const char* name;
		Shade normal;
		Shade colorBlind;
	};

	// The colors that take only their hue from the string.
	constexpr std::array kDerivedColors{
		DerivedColor{ "Ambient", { 4, 0.423f, 0.558f }, { -1, 0.423f, 0.558f } },
		DerivedColor{ "Glow", { -4, 1.0f, 0.5f }, { -4, 1.0f, 0.5f } },
		DerivedColor{ "PegsTuning", { 0, 1.0f, 0.25f }, { 0, 1.0f, 0.25f } },
		DerivedColor{ "PegsReset", { 0, 0.0f, 0.0f }, { 0, 0.0f, 0.0f } },
		DerivedColor{ "PegsSuccess", { 0, 0.0f, 0.0f }, { 0, 0.0f, 1.0f } },
		DerivedColor{ "PegsInTune", { 4, 1.0f, 0.349f }, { -1, 1.0f, 0.349f } },
		DerivedColor{ "PegsOutTune", { 0, 0.0f, 1.0f }, { 0, 0.0f, 1.0f } },
		DerivedColor{ "TextIndicator", { 3, 1.0f, 0.625f }, { 2, 1.0f, 0.624f } },
		DerivedColor{ "ForkParticles", { 5, 1.0f, 0.625f }, { 5, 1.0f, 0.624f } },
		DerivedColor{ "NotewayAccent", { 3, 0.909f, 0.761f }, { 3, 0.909f, 0.761f } },
		DerivedColor{ "NotewayPreview", { -1, 0.219f, 0.206f }, { 0, 0.212f, 0.204f } },
	};

	// strIdx is the string# from thickest to thinnest (zero-indexed).
	float GuitarcadeLightness(int strIdx) {
		switch (strIdx) {
		// B string (Normally lime green)
		case 4: return 0.429f;
		// e string (Normally purple-ish)
		case 5: return 0.375f;
		default: return 0.5f;
		}
	}

	// hue may be out of range by a few degrees: a red (hue 0) string's shades ask for -1 or -4. HSL2RGB has no case
	// for that, so wrap it into [0, 360).
	RSColor ColorFromHue(int hue, float saturation, float lightness) {
		const int wrapped = ((hue % 360) + 360) % 360;

		float r = 0.0f;
		float g = 0.0f;
		float b = 0.0f;
		CollectColors::HSL2RGB(static_cast<float>(wrapped), saturation, lightness, r, g, b);
		return RSColor(r, g, b);
	}
}

/// <param name="fR"> - Red</param>
/// <param name="fG"> - Green</param>
/// <param name="fB"> - Blue</param>
/// <returns>Lowest value</returns>
float CollectColors::Min(float fR, float fG, float fB) {
	float fMin = fR;
	if (fG < fMin)
	{
		fMin = fG;
	}
	if (fB < fMin)
	{
		fMin = fB;
	}
	return fMin;
}

/// <param name="fR"> - Red</param>
/// <param name="fG"> - Green</param>
/// <param name="fB"> - Blue</param>
/// <returns>Highest value</returns>
float CollectColors::Max(float fR, float fG, float fB) {
	float fMax = fR;
	if (fG > fMax)
	{
		fMax = fG;
	}
	if (fB > fMax)
	{
		fMax = fB;
	}
	return fMax;
}

/// <summary>
/// Convert RGB to HSL. From pseudocode in Agoston's Computer Graphics and Geometric Modeling: Implementation and Algorithms
/// </summary>
/// <param name="R"> - Red **INPUT**</param>
/// <param name="G"> - Green **INPUT**</param>
/// <param name="B"> - Blue **INPUT**</param>
/// <param name="H"> - Hue **OUTPUT**</param>
/// <param name="S"> - Saturation **OUTPUT**</param>
/// <param name="L"> - Lightness **OUTPUT**</param>
void CollectColors::RGB2HSL(float inR, float inG, float inB, int& outH, float& outS, float& outL) { //R,G,B [0,1], H [0,360], S,L [0,1] 
	float minVal = Min(inR, inG, inB);
	float maxVal = Max(inR, inG, inB);
	float d, h;

	outL = (minVal + maxVal) / 2;

	// A grey has no hue or saturation. Callers read both, so set them rather than leave them as they came in.
	outH = 0;
	outS = 0.0f;

	if (maxVal != minVal) {
		d = maxVal - minVal;

		outS = (outL <= 0.5) ? (d / (minVal + maxVal)) : (d / (2 - maxVal - minVal));

		if (inR == maxVal)
			h = (inG - inB) / d;
		else if (inG == maxVal)
			h = 2 + (inB - inR) / d;
		else if (inB == maxVal)
			h = 4 + (inR - inG) / d;
		else
			h = 0.0f;

		outH = static_cast<int>(60 * h);

		if (outH < 0)
			outH += 360;
	}
}

/// <summary>
/// Convert HSL to RGB.  From pseudocode in Agoston's Computer Graphics and Geometric Modeling: Implementation and Algorithms
/// </summary>
/// <param name="H"> - Hue **INPUT**</param>
/// <param name="S"> - Saturation **INPUT**</param>
/// <param name="L"> - Lightness **INPUT**</param>
/// <param name="R"> - Red **OUTPUT**</param>
/// <param name="G"> - Green **OUTPUT**</param>
/// <param name="B"> - Blue **OUTPUT**</param>
void CollectColors::HSL2RGB(float inH, float inS, float inL, float& outR, float& outG, float& outB) {
	float v, minVal, sv, fract, vsf, mid1, mid2;
	int sextant;

	v = (float)(((double)inL <= 0.5) ? ((double)inL * (1.0 + (double)inS)) : ((double)inL + (double)inS - (double)inL * (double)inS));

	if (v > 0) {
		minVal = 2 * inL - v;
		sv = (v - minVal) / v;
		inH = (inH == 360) ? 0 : inH / 60;

		sextant = (int)floor(inH);
		fract = inH - sextant;
		vsf = v * sv * fract;
		mid1 = minVal + vsf;
		mid2 = v - vsf;

		switch (sextant)
		{
			case 0: outR = v; outG = mid1; outB = minVal; break;
			case 1: outR = mid2; outG = v; outB = minVal; break;
			case 2: outR = minVal; outG = v; outB = mid1; break;
			case 3: outR = minVal; outG = mid2; outB = v; break;
			case 4: outR = mid1; outG = minVal; outB = v; break;
			case 5: outR = v; outG = minVal; outB = mid2; break;
		}
	}
	else {
		outR = 0.0f;
		outG = 0.0f;
		outB = 0.0f;
	}
}

namespace {
	float WrapHue(float hue) {
		hue = fmodf(hue, 360.0f);
		if (hue < 0.0f)
			hue += 360.0f;

		return hue;
	}

	float Clamp01(float value) {
		return (std::min)((std::max)(value, 0.0f), 1.0f);
	}

	// One RGB channel of an HSL color, t being the hue shifted for that channel, in turns.
	float HueChannel(float p, float q, float t) {
		if (t < 0.0f)
			t += 1.0f;
		if (t > 1.0f)
			t -= 1.0f;

		if (t < 1.0f / 6.0f)
			return p + (q - p) * 6.0f * t;
		if (t < 0.5f)
			return q;
		if (t < 2.0f / 3.0f)
			return p + (q - p) * (2.0f / 3.0f - t) * 6.0f;
		return p;
	}
}

CollectColors::HSLColor CollectColors::ToHSL(const RSColor& color) {
	const float maxVal = Max(color.r, color.g, color.b);
	const float minVal = Min(color.r, color.g, color.b);
	const float delta = maxVal - minVal;

	HSLColor out;
	out.l = (maxVal + minVal) / 2.0f;

	// A grey has no hue or saturation.
	if (delta <= 0.0f)
		return out;

	out.s = out.l <= 0.5f ? delta / (maxVal + minVal) : delta / (2.0f - maxVal - minVal);

	float hue = 0.0f;
	if (color.r == maxVal)
		hue = (color.g - color.b) / delta;
	else if (color.g == maxVal)
		hue = 2.0f + (color.b - color.r) / delta;
	else
		hue = 4.0f + (color.r - color.g) / delta;

	out.h = WrapHue(hue * 60.0f);
	return out;
}

RSColor CollectColors::FromHSL(const HSLColor& color) {
	const float s = Clamp01(color.s);
	const float l = Clamp01(color.l);
	if (s <= 0.0f)
		return RSColor(l, l, l);

	const float q = l < 0.5f ? l * (1.0f + s) : l + s - l * s;
	const float p = 2.0f * l - q;
	const float h = WrapHue(color.h) / 360.0f;

	return RSColor(HueChannel(p, q, h + 1.0f / 3.0f), HueChannel(p, q, h), HueChannel(p, q, h - 1.0f / 3.0f));
}

RSColor CollectColors::Recolor(const RSColor& pixel, const RSColor& anchor, const RSColor& target) {
	const HSLColor p = ToHSL(pixel);
	const HSLColor a = ToHSL(anchor);
	const HSLColor t = ToHSL(target);

	HSLColor out;
	out.h = p.h + (t.h - a.h);
	out.s = a.s > 0.0001f ? p.s * (t.s / a.s) : t.s;

	// Darker than the anchor scales towards black, lighter scales towards white.
	if (p.l <= a.l)
		out.l = a.l > 0.0f ? p.l * (t.l / a.l) : t.l;
	else
		out.l = a.l < 1.0f ? t.l + (p.l - a.l) * (1.0f - t.l) / (1.0f - a.l) : t.l;

	return FromHSL(out);
}

float CollectColors::ColorDistance(const RSColor& a, const RSColor& b) {
	const HSLColor x = ToHSL(a);
	const HSLColor y = ToHSL(b);

	float hueDelta = fabsf(x.h - y.h);
	if (hueDelta > 180.0f)
		hueDelta = 360.0f - hueDelta;

	// Hue only counts as much as both colors are saturated, so greys match on lightness alone.
	const float hueTerm = 2.0f * (hueDelta / 180.0f) * (std::min)(x.s, y.s);
	return hueTerm + fabsf(x.s - y.s) + fabsf(x.l - y.l);
}

size_t CollectColors::NearestColor(const RSColor& target, const ColorList& candidates, size_t preferred) {
	size_t best = preferred;
	float bestDistance = ColorDistance(target, candidates[preferred]);

	for (size_t idx = 0; idx < candidates.size(); idx++) {
		const float distance = ColorDistance(target, candidates[idx]);
		if (distance < bestDistance) {
			best = idx;
			bestDistance = distance;
		}
	}

	return best;
}

namespace {
	// The same color with no saturation, at least minLightness light.
	RSColor Grey(const RSColor& color, float minLightness = 0.0f) {
		CollectColors::HSLColor hsl = CollectColors::ToHSL(color);
		hsl.s = 0.0f;
		hsl.l = (std::max)(hsl.l, minLightness);
		return CollectColors::FromHSL(hsl);
	}
}

/// <summary>
/// Every color the game draws a string with, made from the one color the user picked for it.
/// </summary>
/// <param name="stringColor"> - The user's color for the string</param>
/// <param name="strIdx"> - String# from thickest to thinnest (zero-indexed)</param>
/// <param name="colorBlind"> - Make the colorblind (Extended Range) set; the keys end in _CB instead of _N</param>
ColorMap CollectColors::BuildStringColors(const RSColor& stringColor, int strIdx, bool colorBlind) {
	const std::string ext = colorBlind ? "_CB" : "_N";

	int hue = 0;
	float sat = 0.0f;
	float light = 0.0f;
	RGB2HSL(stringColor.r, stringColor.g, stringColor.b, hue, sat, light);

	ColorMap colors = { {"Enabled" + ext, stringColor} };

	for (const DerivedColor& derived : kDerivedColors) {
		const Shade& shade = colorBlind ? derived.colorBlind : derived.normal;
		colors[derived.name + ext] = ColorFromHue(hue + shade.hueShift, shade.saturation, shade.lightness);
	}

	// These also use the string's own saturation and lightness.
	colors["Disabled" + ext] = colorBlind
		? ColorFromHue(hue, sat - 0.428f, light / 2.812f)
		: ColorFromHue(hue, sat - 0.144f, light / 3.136f);
	colors["NotewayNormal" + ext] = colorBlind
		? ColorFromHue(hue, sat, light)
		: ColorFromHue(hue + 5, 1.0f, 0.5f);

	const float guitarcadeLight = GuitarcadeLightness(strIdx);
	colors["GC_Main" + ext] = ColorFromHue(hue + (colorBlind ? -4 : 12), 1.0f, guitarcadeLight);
	colors["GC_Add" + ext] = ColorFromHue(hue + (colorBlind ? 2 : 12), 1.0f, guitarcadeLight);
	colors["GC_UI" + ext] = colors["GC_Add" + ext];

	// White, grey and black have no hue, and the colors above are all made from one. Keep them grey instead of
	// tinting them red (hue 0). The highlight is at least as light as the string itself, so it still stands out.
	if (sat <= 0.0f) {
		const std::string fixedColors[] = { "Enabled", "PegsReset", "PegsSuccess", "PegsOutTune" };
		for (auto& [key, color] : colors) {
			const bool fixed = std::any_of(std::begin(fixedColors), std::end(fixedColors),
				[&](const std::string& name) { return key == name + ext; });
			if (!fixed)
				color = Grey(color, key == "Glow" + ext ? light : 0.0f);
		}
	}

	return colors;
}
