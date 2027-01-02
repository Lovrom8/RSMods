#include "../stdafx.h"
#include "VolumeControl.hpp"
#include "HeldVolume.hpp"
#include "../SitePatchGroup.hpp"
#include "../VersioningStruct.h"

#include <memory>
#include <optional>

namespace {
	using namespace Framework::InstructionPatch;
	using namespace SitePatch;

	// These groups are changed by mod lifecycle callbacks on MainThread.
	PatchedSiteGroup songPreviewPatch("VOLUME CONTROL");
	PatchedSiteGroup focusPatch("VOLUME CONTROL");

	SiteDescriptor<16> SongPreviewSite() {
		// The last word of the event name format becomes "Invalid", which is the same length.
		return SameInBothBuilds("song-preview event", Offsets::patch_SongPreviewWwiseEvent.GetValue(),
			MakeBytes(0x50, 0x6C, 0x61, 0x79, 0x5F, 0x25, 0x73, 0x5F,
				0x50, 0x72, 0x65, 0x76, 0x69, 0x65, 0x77, 0x00),
			MakeBytes(0x50, 0x6C, 0x61, 0x79, 0x5F, 0x25, 0x73, 0x5F,
				0x49, 0x6E, 0x76, 0x61, 0x6C, 0x69, 0x64, 0x00));
	}

	SiteDescriptor<8> FocusSetterSite(const std::array<std::uint8_t, 8>& replacement) {
		const std::uintptr_t immediate = Offsets::ptr_WindowNotInFocusValue.GetValue();
		return MakeSite("focus-state setter", immediate ? immediate - 6 : 0, VersionedPattern<8>{
			ExactPattern(MakeBytes(0xC6, 0x05, 0x78, 0x1A, 0x25, 0x01, 0x00, 0xC3)),
			ExpandLnpPattern<8>("C6 05 @E52A78 00 C3")
		}, replacement);
	}

	SiteDescriptor<1> FocusVariableSite() {
		// The flag is live data and its neighbours are runtime state, so no byte of it is checked.
		// The setter instruction identifies the site: it encodes this address.
		const auto any = MaskedPattern(MakeBytes(0x00), MakeBytes(0x00));
		return MakeSite("focus-state variable", Offsets::ptr_IsWindowInFocus.GetValue(),
			VersionedPattern<1>{ any, any }, MakeBytes(0x01));
	}

	SiteDescriptor<6> FocusLostPauseSite() {
		// Suppress only the focus-loss caller; cable errors use the same native event.
		return MakeSite("focus-loss pause call", Offsets::patch_FocusLostPauseCall.GetValue(), VersionedPattern<6>{
			ExactPattern(MakeBytes(0x56, 0xE8, 0x0F, 0x63, 0xE5, 0xFF)),
			ExactPattern(MakeBytes(0x56, 0xE8, 0x1F, 0x65, 0xE5, 0xFF))
		}, MakeBytes(0x90, 0x90, 0x90, 0x90, 0x90, 0x90));
	}

	HeldVolume heldSongVolume;

	std::optional<float> ReadLiveVolume(const char* mixer) {
		float volume = 0;
		RTPCValue_type type = RTPCValue_GameObject;

		const AKRESULT result = Wwise::SoundEngine::Query::GetRTPCValue(mixer, AK_INVALID_GAME_OBJECT, &volume, &type);
		const bool available = result == AK_Success || result == AK_PartialSuccess;
		return available ? std::optional(volume) : std::nullopt;
	}

	float LiveVolume(const char* mixer) {
		return ReadLiveVolume(mixer).value_or(0.f);
	}

	void SetLiveVolume(const char* mixer, float volume) {
		Wwise::SoundEngine::SetRTPCValue(mixer, volume, AK_INVALID_GAME_OBJECT, 0, AkCurveInterpolation_Linear);
		Wwise::SoundEngine::SetRTPCValue(mixer, volume, 0x1234, 0, AkCurveInterpolation_Linear);
	}

	bool IsSong(std::string_view mixer) {
		return mixer == Settings::Setting::Channel::Music;
	}
}

/// <summary>
/// Increase Volume of Mixer's Backend
/// </summary>
/// <param name="amountToIncrease"> - How much should we increase by?</param>
/// <param name="mixerToIncrease"> - Name of Mixer Value</param>
void VolumeControl::IncreaseVolume(int amountToIncrease, std::string mixerToIncrease) {
	const float volume = CurrentVolume(mixerToIncrease.c_str()) + static_cast<float>(amountToIncrease);
	SetVolume(mixerToIncrease.c_str(), std::min(volume, 100.f));
}

/// <summary>
/// Decrease Volume of Mixer's Backend
/// </summary>
/// <param name="amountToDecrease"> - How much show we decrease by?</param>
/// <param name="mixerToDecrease"> - Name of Mixer Value</param>
void VolumeControl::DecreaseVolume(int amountToDecrease, std::string mixerToDecrease) {
	const float volume = CurrentVolume(mixerToDecrease.c_str()) - static_cast<float>(amountToDecrease);
	SetVolume(mixerToDecrease.c_str(), std::max(volume, 0.f));
}

/// <summary>
/// Reads the volume (0-100) the player has set for a mixer channel. For a silenced song, that is the volume it goes back to.
/// </summary>
/// <param name="mixer"> - Name of the Mixer Value (see Settings::Setting::Channel).</param>
/// <param name="unreadable"> - Returned when the game can't report the volume.</param>
float VolumeControl::CurrentVolume(const char* mixer, float unreadable) {
	const std::optional<float> live = ReadLiveVolume(mixer);
	const bool silenced = IsSong(mixer) && heldSongVolume.IsHeld();
	if (silenced)
		return heldSongVolume.Current(live.value_or(0.f));

	return live.value_or(unreadable);
}

/// <summary>
/// Sets the volume (0-100) of a mixer channel. A silenced song stays silent and goes back to this volume.
/// </summary>
/// <param name="mixer"> - Name of the Mixer Value (see Settings::Setting::Channel).</param>
void VolumeControl::SetVolume(const char* mixer, float volume) {
	const bool silenced = IsSong(mixer) && heldSongVolume.IsHeld() && LiveVolume(mixer) <= 0.f;
	if (silenced) {
		heldSongVolume.Hold(volume);
	}
	else {
		SetLiveVolume(mixer, volume);
	}

	LOG_INFO("Set volume of " << mixer << " to " << volume << std::endl);
}

/// <summary>
/// Silences the song until RestoreSong, without changing the volume the player has set.
/// </summary>
void VolumeControl::SilenceSong() {
	if (heldSongVolume.IsHeld())
		return;

	heldSongVolume.Hold(LiveVolume(Settings::Setting::Channel::Music));
	SetLiveVolume(Settings::Setting::Channel::Music, 0.f);
}

/// <summary>
/// Brings a silenced song back, unless the game or an effect has already set its volume.
/// </summary>
void VolumeControl::RestoreSong() {
	if (!heldSongVolume.IsHeld())
		return;

	const bool stillSilent = LiveVolume(Settings::Setting::Channel::Music) <= 0.f;
	if (stillSilent)
		SetLiveVolume(Settings::Setting::Channel::Music, heldSongVolume.Current(0.f));

	heldSongVolume.Release();
}

bool VolumeControl::IsSongSilenced() {
	return heldSongVolume.IsHeld();
}

/// <summary>
/// Disables the song previews when hovering over a song.
/// </summary>
MemUtil::PatchResult VolumeControl::DisableSongPreviewAudio() {
	if (disabledSongPreviewAudio)
		return MemUtil::PatchResult::Installed;

	const auto result = songPreviewPatch.Install("Song previews disabled", ReadSite, SongPreviewSite());
	if (result == MemUtil::PatchResult::Installed)
		disabledSongPreviewAudio = true;
	return result;
}

/// <summary>
/// Enables the song previews when hovering over a song.
/// </summary>
MemUtil::PatchResult VolumeControl::EnableSongPreviewAudio() {
	const auto result = songPreviewPatch.Restore("Song previews restored");
	if (result == MemUtil::PatchResult::Original)
		disabledSongPreviewAudio = false;
	return result;
}

/// <summary>
/// Allows the user to play music in game while Alt+Tabbed.
/// </summary>
MemUtil::PatchResult VolumeControl::AllowAltTabbingWithAudio() {
	const std::uint32_t focusAddress = static_cast<std::uint32_t>(Offsets::ptr_IsWindowInFocus.GetValue());
	const auto setterReplacement = MakeBytes(0xC6, 0x05,
		focusAddress & 0xFF, (focusAddress >> 8) & 0xFF, (focusAddress >> 16) & 0xFF, (focusAddress >> 24) & 0xFF,
		0x01, 0xC3);
	const auto setter = FocusSetterSite(setterReplacement);
	const auto variable = FocusVariableSite();
	const auto result = focusPatch.Install("Background audio", ReadSite, setter, variable, FocusLostPauseSite());
	if (result == MemUtil::PatchResult::Installed) {
		focusSetterPatched = true;
		allowedAltTabbingWithAudio = true;
	}
	return result;
}


/// <summary>
/// Pauses the audio when the user Alt+Tabs. This is the standard behavior of Rocksmith 2014.
/// </summary>
MemUtil::PatchResult VolumeControl::DisableAltTabbingWithAudio() {
	const auto result = focusPatch.Restore("Background audio restore");
	if (result == MemUtil::PatchResult::Original) {
		focusSetterPatched = false;
		allowedAltTabbingWithAudio = false;
	}
	return result;
}
