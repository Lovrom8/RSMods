#pragma once

#include <atomic>
#include <d3d9.h>

#include "../RSColor.h"

namespace ERMode {
	void Toggle7StringMode();
	void DoRainbow();
	void StopRainbowThread();
	void ToggleRainbowMode();
	void ToggleRainbowNotes();
	void SetRainbowNotes(bool enabled);
	bool IsRainbowEnabled();
	bool IsRainbowNotesEnabled();
	void ResetString(int strIndex);
	bool ResetAllStrings();
	void SetCustomColors(int strIdx, const ColorMap& customColorMap);
	void SetCustomColors();
	ColorMap GetCustomColors(int strIdx, bool CB);
	void GenerateStringTextures(IDirect3DDevice9* pDevice);
	void GenerateNoteTextures(IDirect3DDevice9* pDevice);
	void GenerateRainbowTextures(IDirect3DDevice9* pDevice);
	void RegenerateTextures(IDirect3DDevice9* pDevice);
	void ReleaseTextures();
	void Initialize();
	void InitStrings(std::vector<uintptr_t>& strings, int state);
	void SetColors(std::vector<uintptr_t> strings, std::vector<RSColor> colors);
	void SetColors(std::vector<uintptr_t> strings, const std::string& colorType);
	void SaveGameStringColors();
	void SetExactColors(bool colorBlind);
	bool CaptureNoteColorRamp(IDirect3DDevice9* pDevice);

	inline LPDIRECT3DTEXTURE9 customStringColorTexture = nullptr;
	inline LPDIRECT3DTEXTURE9 customNoteColorTexture = nullptr;
	inline float rainbowSpeed = 2.f;
	inline std::vector<LPDIRECT3DTEXTURE9> rainbowTextures((const unsigned int)(360.0f / rainbowSpeed));

	inline bool Is7StringSong = false;

	inline std::atomic<bool> RainbowEnabled = false;
	inline std::atomic<bool> RainbowNotesEnabled = false;

	inline bool ColorsSaved = false;
	inline bool AttemptedERInTuner = false; // If true, then we are safe to look for the ER In Tuner variable.
	inline bool UseERInTuner = false; // If true, ER Mode will toggle on in the tuner.
	inline bool UseEROrColorsInThisSong = false; // If true, ER Mode will toggle on (includes custom colors).
	inline bool UseERExclusivelyInThisSong = false; // If true, ER Mode will toggle on.
	inline bool AttemptedERInThisSong = false; // If true, then we are safe to look for the ER variable.
	inline std::atomic<bool> UseCustomColorsInLesson = false; // Lesson screens use the custom note colours.

	inline int currentOffsetIdx = 0;
	inline int currColor = 0;
	inline bool saveDefaults = true;
	inline bool restoreDefaults = false;

	inline std::vector<ColorMap> customColors;
	// Written by the rainbow worker, read by the render thread as an index into rainbowTextures.
	inline std::atomic<int> customNoteColorH = 0;

	inline std::vector<RSColor> colorsTest = {
		{0.382f, 0.213f, 0.435f},
		{0.382f, 0.213f, 0.435f},
		{0.382f, 0.213f, 0.435f},
		{0.382f, 0.213f, 0.435f},
		{0.382f, 0.213f, 0.435f},
		{0.382f, 0.213f, 0.435f}
	};

	inline std::vector<RSColor> colorsWhite = {
		{0.0f, 0.0f, 0.0f},
		{0.0f, 0.0f, 0.0f},
		{0.0f, 0.0f, 0.0f},
		{0.0f, 0.0f, 0.0f},
		{0.0f, 0.0f, 0.0f},
		{0.0f, 0.0f, 0.0f}
	};

	inline std::vector<RSColor> colorsBlack = {
		{1.0f, 1.0f, 1.0f},
		{1.0f, 1.0f, 1.0f},
		{1.0f, 1.0f, 1.0f},
		{1.0f, 1.0f, 1.0f},
		{1.0f, 1.0f, 1.0f},
		{1.0f, 1.0f, 1.0f}
	};

	inline std::vector<RSColor> colorsPegsTuning = {
		{ 0.003921569f, 0.55f, 0.3417647f },
		{ 0.7490196f, 0.0f, 0.05882353f },
		{ 0.6862745f, 0.4588235f, 0.0f },
		{ 0.0f, 0.3764706f, 0.7294118f },
		{ 0.6980392f, 0.2196078f, 0.0f },
		{ 0.1254902f, 0.5490196f, 0.0f },
	};

	inline std::vector<RSColor> colorsNormal = {
		{ 0.0f, 0.7764706f, 0.5568628f },
		{ 0.7490196f, 0.372549f, 0.372549f },
		{ 0.7490196f, 0.7176471f, 0.372549f },
		{ 0.3686275f, 0.6156863f, 0.7372549f },
		{ 0.7490196f, 0.5529412f, 0.372549f },
		{ 0.372549f, 0.7490196f, 0.5921569f },
	};

	inline std::vector<RSColor> colorsGlow = {
		{ 0.0f, 1.0f, 0.6470588f },
		{ 1.0f, 0.0f, 0.0627451f },
		{ 1.0f, 0.7803922f, 0.0f },
		{ 0.0f, 0.6627451f, 1.0f },
		{ 1.0f, 0.4470588f, 0.0f },
		{ 0.2627451f, 1.0f, 0.0f },
	};

	inline std::vector<RSColor> colorsDisabled = {
		{ 0.0f, 0.2980392f, 0.2117647f },
		{ 0.2980392f, 0.09019608f, 0.1058824f },
		{ 0.2980392f, 0.254902f, 0.0f },
		{ 0.03529412f, 0.2117647f, 0.2980392f },
		{ 0.2980392f, 0.1647059f, 0.02352941f },
		{ 0.09019608f, 0.2980392f, 0.01568628f },
	};

	inline std::vector<RSColor> colorsAmbient = {
		{ 0.372549f, 0.7490196f, 0.6431373f },
		{ 0.7490196f, 0.372549f, 0.372549f },
		{ 0.7490196f, 0.7176471f, 0.372549f },
		{ 0.3686275f, 0.6156863f, 0.7372549f },
		{ 0.7490196f, 0.5529412f, 0.372549f },
		{ 0.372549f, 0.7490196f, 0.5921569f },
	};

	inline std::vector<RSColor> colorsStrEna = {
		{ 0.0f, 0.7764706f, 0.5568628f },
		{ 1.0f, 0.3098039f, 0.3529412f },
		{ 0.8862745f, 0.7568628f, 0.007843138f },
		{ 0.1137255f, 0.6745098f, 0.9764706f },
		{ 1.0f, 0.572549f, 0.08627451f },
		{ 0.2470588f, 0.8f, 0.04705882f },
	};

	inline std::vector<RSColor> colorsPegNotInTune = {
		{ 0.003921569f, 0.6f, 0.4117647f },
		{ 0.7490196f, 0.0f, 0.05882353f },
		{ 0.6862745f, 0.4588235f, 0.0f },
		{ 0.0f, 0.3764706f, 0.7294118f },
		{ 0.6980392f, 0.2196078f, 0.0f },
		{ 0.1254902f, 0.5490196f, 0.0f },
	};

	inline std::vector<RSColor> colorsPegInTune = {
		{ 0.003921569f, 0.6f, 0.4117647f },
		{ 0.7490196f, 0.0f, 0.05882353f },
		{ 0.6862745f, 0.4588235f, 0.0f },
		{ 0.0f, 0.3764706f, 0.7294118f },
		{ 0.6980392f, 0.2196078f, 0.0f },
		{ 0.1254902f, 0.5490196f, 0.0f },
	};

	inline std::vector<RSColor> colorsText = {
		{ 0.2470588f, 1.0f, 0.7843137f },
		{ 1.0f, 0.2509804f, 0.2509804f },
		{ 1.0f, 1.0f, 0.2509804f },
		{ 0.2509804f, 0.5019608f, 1.0f },
		{ 1.0f, 0.627451f, 0.2509804f },
		{ 0.2509804f, 1.0f, 0.2509804f },
	};

	inline std::vector<RSColor> colorsPart = {
		{ 0.2470588f, 1.0f, 0.7843137f },
		{ 1.0f, 0.2509804f, 0.2509804f },
		{ 1.0f, 1.0f, 0.2509804f },
		{ 0.2509804f, 0.5019608f, 1.0f },
		{ 1.0f, 0.627451f, 0.2509804f },
		{ 0.2509804f, 1.0f, 0.2509804f },
	};

	inline std::vector<RSColor> colorsBodyNorm = {
		{ 0.0f, 0.7764706f, 0.5568628f },
		{ 1.0f, 0.0f, 0.0f },
		{ 1.0f, 1.0f, 0.0f },
		{ 0.0f, 0.1176471f, 1.0f },
		{ 1.0f, 0.5450981f, 0.1843137f },
		{ 0.0f, 1.0f, 0.1764706f },
	};

	inline std::vector<RSColor> colorsBodyAcc = {
		{ 1.0f, 1.0f, 1.0f },
		{ 0.9764706f, 0.572549f, 0.5372549f },
		{ 0.9843137f, 0.9490196f, 0.5843138f },
		{ 0.5490196f, 0.9098039f, 0.9921569f },
		{ 0.9882353f, 0.8196079f, 0.5254902f },
		{ 0.6901961f, 0.9568627f, 0.5137255f },
	};

	inline std::vector<RSColor> colorsBodyPrev = {
		{ 0.1607843f, 0.2470588f, 0.2235294f },
		{ 0.2509804f, 0.1607843f, 0.1607843f },
		{ 0.2509804f, 0.227451f, 0.1607843f },
		{ 0.1607843f, 0.2078431f, 0.2509804f },
		{ 0.2509804f, 0.2f, 0.1607843f },
		{ 0.1647059f, 0.2509804f, 0.1607843f },
	};
};


