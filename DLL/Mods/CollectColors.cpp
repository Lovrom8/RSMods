#include "CollectColors.hpp"

#include <algorithm>
#include <cmath>

/*
This is probably pretty janky, but it's based on the research I did below
https://docs.google.com/spreadsheets/d/1X3UjY68Z5oOuZpV_UpckOy-G-XZe7lWaskc31C7FxOs/edit?usp=sharing
*/


/// <summary>
/// Convert input color (from INI) to Ambient String Color
/// </summary>
/// <param name="stringHue"> - Hue of input color</param>
/// <param name="colorBlind"> - Should we make a ColorBlind color</param>
RSColor CollectColors::GetAmbientStringColor(int stringHue, bool colorBlind) {
	if (colorBlind)
		H = stringHue - 1;
	else
		H = stringHue + 4;

	S = 0.423f;
	L = 0.558f;

	return GetColor();
}

/// <summary>
/// Convert input color (from INI) to Disabled String Color
/// </summary>
/// <param name="stringHue"> - Hue of input color</param>
/// <param name="stringSaturation"> - Saturation of input color</param>
/// <param name="stringLightness"> - Lightness of input color</param>
/// <param name="colorBlind"> - Should we make a ColorBlind color</param>
RSColor CollectColors::GetDisabledStringColor(int stringHue, float stringSaturation, float stringLightness, bool colorBlind) {
	if (colorBlind) {
		S = stringSaturation - 0.428f;
		L = stringLightness / 2.812f;
	}
	else {
		S = stringSaturation - 0.144f;
		L = stringLightness / 3.136f;
	}

	H = stringHue;

	return GetColor();
}

/// <summary>
/// Convert input color (from INI) to Glow String Color
/// </summary>
/// <param name="stringHue"> - Hue of input color</param>
RSColor CollectColors::GetGlowStringColor(int stringHue) {
	H = stringHue - 4;
	S = 1.0f;
	L = 0.5f;

	return GetColor();
}

/// <summary>
/// Convert input color (from INI) to Tuning Peg Color
/// </summary>
/// <param name="stringHue"> - Hue of input color</param>
RSColor CollectColors::GetTuningPegColor(int stringHue) {
	H = stringHue;
	S = 1.0f;
	L = 0.25f;

	return GetColor();
}

/// <summary>
/// Convert input color (from INI) to Peg Reset Color
/// </summary>
/// <returns>Always returns black</returns>
RSColor CollectColors::GetPegResetColor() {
	H = 0;
	S = 0.0f;
	L = 0.0f;

	return GetColor();
}

/// <summary>
/// Convert input color (from INI) to Peg Success Color
/// </summary>
/// <param name="colorBlind"> - Should we make a ColorBlind color</param>
/// <returns>Returns white if ColorBlind, black if not.</returns>
RSColor CollectColors::GetPegSuccessColor(bool colorBlind) {
	if (colorBlind) {
		L = 1.0f;
	}
	else {
		L = 0.0f;
	}

	H = 0;
	S = 0.0f;

	return GetColor();
}

/// <summary>
/// Convert input color (from INI) to Peg In-Tune Color
/// </summary>
/// <param name="stringHue"> - Hue of input color</param>
/// <param name="colorBlind"> - Should we make a ColorBlind color</param>
RSColor CollectColors::GetPegInTuneColor(int stringHue, bool colorBlind) {
	if (colorBlind) {
		H = stringHue - 1;
	}
	else {
		H = stringHue + 4;
	}

	S = 1.0f;
	L = 0.349f;

	return GetColor();
}

/// <summary>
/// Convert input color (from INI) to Peg Out-Tune Color
/// </summary>
/// <returns>Always returns white</returns>
RSColor CollectColors::GetPegOutTuneColor() {
	H = 0;
	S = 0.f;
	L = 1.f;

	return GetColor();
}

/// <summary>
/// Convert input color (from INI) to Reg Text Indicator Color
/// </summary>
/// <param name="stringHue"> - Hue of input color</param>
/// <param name="colorBlind"> - Should we make a ColorBlind color</param>
RSColor CollectColors::GetRegTextIndicatorColor(int stringHue, bool colorBlind) {
	if (colorBlind) {
		H = stringHue + 2;
		L = 0.624f;
	}
	else {
		H = stringHue + 3;
		L = 0.625f;
	}

	S = 1.0f;

	return GetColor();
}

/// <summary>
/// Convert input color (from INI) to Fork Particles Color
/// </summary>
/// <param name="stringHue"> - Hue of input color</param>
/// <param name="colorBlind"> - Should we make a ColorBlind color</param>
RSColor CollectColors::GetRegForkParticlesColor(int stringHue, bool colorBlind) {
	if (colorBlind) {
		L = 0.624f;
	}
	else {
		L = 0.625f;
	}

	H = stringHue + 5;
	S = 1.0f;

	return GetColor();
}

/// <summary>
/// Convert input color (from INI) to Noteway Normal Color
/// </summary>
/// <param name="stringHue"> - Hue of input color</param>
/// <param name="stringSaturation"> - Saturation of input color</param>
/// <param name="stringLightness"> - Lightness of input color</param>
/// <param name="colorBlind"> - Should we make a ColorBlind color</param>
RSColor CollectColors::GetNotewayNormalColor(int stringHue, float stringSaturation, float stringLightness, bool colorBlind) {
	if (colorBlind) {
		H = stringHue;
		S = stringSaturation;
		L = stringLightness;
	}
	else {
		H = stringHue + 5;
		S = 1.0f;
		L = .5f;
	}

	return GetColor();
}

/// <summary>
/// Convert input color (from INI) to Noteway Accent Color
/// </summary>
/// <param name="stringHue"> - Hue of input color</param>
/// <param name="colorBlind"> - Should we make a ColorBlind color</param>
RSColor CollectColors::GetNotewayAccentColor(int stringHue, bool colorBlind) {
	if (colorBlind) {
		H = 0;
		S = 0.0f;
		L = 1.0f;
	}
	else {
		H = stringHue + 3;
		S = 0.909f;
		L = 0.761f;
	}

	return GetColor();
}

/// <summary>
/// Convert input color (from INI) to Noteway Preview Color
/// </summary>
/// <param name="stringHue"> - Hue of input color</param>
/// <param name="colorBlind"> - Should we make a ColorBlind color</param>
RSColor CollectColors::GetNotewayPreviewColor(int stringHue, bool colorBlind) {
	if (colorBlind) {
		H = stringHue;
		S = 0.212f;
		L = 0.204f;
	}
	else {
		H = stringHue - 1;
		S = 0.219f;
		L = 0.206f;
	}

	return GetColor();
}

/// <summary>
/// Convert input color (from INI) to Guitarcade Main Color
/// </summary>
/// <param name="stringHue"> - Hue of input color</param>
/// <param name="stringNumber"> - String# from thickest to thinnest (zero-indexed)</param>
/// <param name="colorBlind"> - Should we make a ColorBlind color</param>
RSColor CollectColors::GetGuitarcadeMainColor(int stringHue, int stringNumber, bool colorBlind) {
	if (colorBlind) {
		H = stringHue - 4;
	}
	else {
		H = stringHue + 12;
	}

	S = 1.0f;

	if (stringNumber == 4) // B string (Normally lime green)
		L = 0.429f;
	else if (stringNumber == 5) // e string (Normally purple-ish)
		L = 0.375f;
	else // E, A, D, & G strings
		L = 0.50f;

	return GetColor();
}

/// <summary>
/// Convert input color (from INI) to Guitarcade Additive Color
/// </summary>
/// <param name="stringHue"> - Hue of input color</param>
/// <param name="stringNumber"> - String# from thickest to thinnest (zero-indexed)</param>
/// <param name="colorBlind"> - Should we make a ColorBlind color</param>
RSColor CollectColors::GetGuitarcadeAdditiveColor(int stringHue, int stringNumber, bool colorBlind) {
	if (colorBlind) {
		H = stringHue + 2;
	}
	else {
		H = stringHue + 12;
	}

	S = 1.0f;

	if (stringNumber == 4) // B string (Normally lime green)
		L = 0.429f;
	else if (stringNumber == 5) // e string (Normally purple-ish)
		L = 0.375f;
	else // E, A, D, & G strings
		L = 0.50f;

	return GetColor();
}

/// <summary>
/// Convert input color (from INI) to Guitarcade UI Color
/// </summary>
/// <param name="stringHue"> - Hue of input color</param>
/// <param name="stringNumber"> - String# from thickest to thinnest (zero-indexed)</param>
/// <param name="colorBlind"> - Should we make a ColorBlind color</param>
RSColor CollectColors::GetGuitarcadeUIColor(int stringHue, int stringNumber, bool colorBlind) {
	if (colorBlind) {
		H = stringHue + 2;
	}
	else {
		H = stringHue + 12;
	}

	S = 1.0f;

	if (stringNumber == 4) // B string (Normally lime green)
		L = 0.429f;
	else if (stringNumber == 5) // e string (Normally purple-ish)
		L = 0.375f;
	else // E, A, D, & G strings
		L = 0.50f;

	return GetColor();
}

// Functions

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

/// <summary>
/// Convert HSL to RGB
/// </summary>
RSColor CollectColors::GetColor() {
	// The colors above shift the hue by a few degrees, so a red (hue 0) string asks for -1 or -4. HSL2RGB has no
	// case for that and would hand back the last color it made, so wrap it into [0, 360).
	const int hue = ((H % 360) + 360) % 360;
	HSL2RGB((float)hue, S, L, R, G, B);
	return RSColor(R, G, B);
}

/// <summary>
/// Set Global Color
/// </summary>
void CollectColors::SetColors(RSColor color) {
	R = color.r;
	G = color.g;
	B = color.b;

	RGB2HSL(R, G, B, H, S, L);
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

	ColorMap colors = {
		{"Ambient" + ext, GetAmbientStringColor(hue, colorBlind)},
		{"Disabled" + ext, GetDisabledStringColor(hue, S, L, colorBlind)},
		{"Enabled" + ext, stringColor},
		{"Glow" + ext, GetGlowStringColor(hue)},
		{"PegsTuning" + ext, GetTuningPegColor(hue)},
		{"PegsReset" + ext, GetPegResetColor()},
		{"PegsSuccess" + ext, GetPegSuccessColor(colorBlind)},
		{"PegsInTune" + ext, GetPegInTuneColor(hue, colorBlind)},
		{"PegsOutTune" + ext, GetPegOutTuneColor()},
		{"TextIndicator" + ext, GetRegTextIndicatorColor(hue, colorBlind)},
		{"ForkParticles" + ext, GetRegForkParticlesColor(hue, colorBlind)},
		{"NotewayNormal" + ext, GetNotewayNormalColor(hue, S, L, colorBlind)},
		{"NotewayAccent" + ext, GetNotewayAccentColor(hue, colorBlind)},
		{"NotewayPreview" + ext, GetNotewayPreviewColor(hue, colorBlind)},
		{"GC_Main" + ext, GetGuitarcadeMainColor(hue, strIdx, colorBlind)},
		{"GC_Add" + ext, GetGuitarcadeAdditiveColor(hue, strIdx, colorBlind)},
		{"GC_UI" + ext, GetGuitarcadeUIColor(hue, strIdx, colorBlind)}
	};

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
