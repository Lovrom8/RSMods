#pragma once

#include "../MemUtil.hpp"

namespace VolumeControl {
	void IncreaseVolume(int amountToIncrease, std::string mixerToIncrease);
	void DecreaseVolume(int amountToDecrease, std::string mixerToDecrease);
	float CurrentVolume(const char* mixer, float unreadable = 0.f);
	void SetVolume(const char* mixer, float volume);
	void SilenceSong();
	void RestoreSong();
	bool IsSongSilenced();
	MemUtil::PatchResult DisableSongPreviewAudio();
	MemUtil::PatchResult EnableSongPreviewAudio();
	MemUtil::PatchResult AllowAltTabbingWithAudio();
	MemUtil::PatchResult DisableAltTabbingWithAudio();
	inline bool disabledSongPreviewAudio = false;
	inline bool allowedAltTabbingWithAudio = false;
	inline bool focusSetterPatched = false;
}
