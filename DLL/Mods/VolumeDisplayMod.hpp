#pragma once

#include <array>
#include <chrono>
#include <string>

#include "../Framework/Framework.hpp"
#include "PlayerMute.hpp"

class VolumeDisplayMod : public Framework::IMod {
public:
	MOD_ID(VolumeDisplayMod)

	void OnInitialize(Framework::ModContext& c) override;
	void OnMenuTick(Framework::ModContext& c) override;
	void OnSongTick(Framework::ModContext& c) override;

	Framework::SettingDefs Settings() const override;

private:
	struct Channel { const char* key; const char* downKey; const char* channel; const char* label; };
	struct Mute { const char* key; const char* channel; const char* name; bool songOnly; };

	// The channels this mod adjusts and shows, in mixer order. The row index is the selected-channel index.
	static constexpr std::array<Channel, 7> channels = { {
		{ Settings::Setting::Key::MasterVolume,     Settings::Setting::Key::MasterVolumeDown,     Settings::Setting::Channel::Master,    "Master Volume: "     },
		{ Settings::Setting::Key::SongVolume,       Settings::Setting::Key::SongVolumeDown,       Settings::Setting::Channel::Music,     "Song Volume: "       },
		{ Settings::Setting::Key::Player1Volume,    Settings::Setting::Key::Player1VolumeDown,    Settings::Setting::Channel::Player1,   "Player 1 Volume: "   }, // Guitar + Bass, P1
		{ Settings::Setting::Key::Player2Volume,    Settings::Setting::Key::Player2VolumeDown,    Settings::Setting::Channel::Player2,   "Player 2 Volume: "   }, // Guitar + Bass, P2
		{ Settings::Setting::Key::MicrophoneVolume, Settings::Setting::Key::MicrophoneVolumeDown, Settings::Setting::Channel::Mic,       "Microphone Volume: " },
		{ Settings::Setting::Key::VoiceOverVolume,  Settings::Setting::Key::VoiceOverVolumeDown,  Settings::Setting::Channel::VoiceOver, "Voice-Over Volume: " }, // Rocksmith Dad VO
		{ Settings::Setting::Key::SFXVolume,        Settings::Setting::Key::SFXVolumeDown,        Settings::Setting::Channel::SFX,       "SFX Volume: "        },
	} };

	// The mute keys, one per channel. The players' keys only work during a song.
	static constexpr std::array<Mute, 7> mutes = { {
		{ Settings::Setting::Key::MuteMaster,     Settings::Setting::Channel::Master,    "Master",     false },
		{ Settings::Setting::Key::MuteSong,       Settings::Setting::Channel::Music,     "Song",       false },
		{ Settings::Setting::Key::MutePlayer1,    Settings::Setting::Channel::Player1,   "Player 1",   true  },
		{ Settings::Setting::Key::MutePlayer2,    Settings::Setting::Channel::Player2,   "Player 2",   true  },
		{ Settings::Setting::Key::MuteMicrophone, Settings::Setting::Channel::Mic,       "Microphone", false },
		{ Settings::Setting::Key::MuteVoiceOver,  Settings::Setting::Channel::VoiceOver, "Voice-Over", false },
		{ Settings::Setting::Key::MuteSFX,        Settings::Setting::Channel::SFX,       "SFX",        false },
	} };

	std::array<PlayerMute::ChannelMute, mutes.size()> channelMutes;

	// View state, owned by the mod. The render thread sees nothing but the HudElements this mod publishes.
	std::array<PlayerMute::Popup, mutes.size()> mutePopups;
	int currentIndex = 0;                                // selected channel (index into `channels`)
	bool showMixer = false;                              // full mixer held via the DisplayMixer key
	bool showPopup = false;                              // transient popup after a volume change
	std::chrono::steady_clock::time_point popupRaised{}; // when the popup was last raised

	void ToggleMute(size_t index);
	void ChangeVolume(const Framework::ModContext& c, int index, bool decrease);
	void RaisePopup(int index);
	void SyncPopup(Framework::ModContext& c);
	void SyncMixer(Framework::ModContext& c);
	std::string LineFor(int index) const;
	bool PopupExpired() const;
};
