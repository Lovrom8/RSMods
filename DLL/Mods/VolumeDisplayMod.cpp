#include "../stdafx.h"
#include "VolumeDisplayMod.hpp"
#include "VolumeControl.hpp"

using Framework::ModContext;
using Framework::KeyEdge;
using Framework::Availability;
using Framework::KeyEvent;
using Framework::SettingDefs;
using Framework::Toggle;
using Framework::Numeric;
namespace Setting = Settings::Setting;

namespace {
	Framework::SettingDef AudioKey(std::string_view key, std::string_view label, std::string_view defaultKey) {
		return Framework::KeyBind(key, label, defaultKey).Ini("Audio Keybindings", key).Category("Audio Keybindings");
	}
}

SettingDefs VolumeDisplayMod::Settings() const {
	return {
		Toggle(Setting::VolumeControlEnabled, "VolumeControl", "Volume Control")
			.Hint("Allows you to control how loud the game is using the in-game mixer without needing to open it.\nAlso includes a hidden \"Master Volume\" control.")
			.Heading(Framework::SettingHeading::Audio),
		Numeric(Setting::VolumeControlInterval, "Volume Control Interval")
			.Hint("How many volume steps each key press adjusts the volume by.")
			.Ini("Mod Settings", "VolumeControlInterval")
			.Default("5")
			.Range(1, 100)
			.WithVisibleWhen(Setting::VolumeControlEnabled),
		AudioKey(Setting::Key::MasterVolume, "Master Volume", "5"),
		AudioKey(Setting::Key::SongVolume, "Song Volume", "6"),
		AudioKey(Setting::Key::Player1Volume, "Player 1 Volume", "7"),
		AudioKey(Setting::Key::Player2Volume, "Player 2 Volume", "8"),
		AudioKey(Setting::Key::MicrophoneVolume, "Microphone Volume", "9"),
		AudioKey(Setting::Key::VoiceOverVolume, "Voice-Over Volume", "0"),
		AudioKey(Setting::Key::SFXVolume, "SFX Volume", "S"),
		AudioKey(Setting::Key::MasterVolumeDown, "Master Volume Down", ""),
		AudioKey(Setting::Key::SongVolumeDown, "Song Volume Down", ""),
		AudioKey(Setting::Key::Player1VolumeDown, "Player 1 Volume Down", ""),
		AudioKey(Setting::Key::Player2VolumeDown, "Player 2 Volume Down", ""),
		AudioKey(Setting::Key::MicrophoneVolumeDown, "Microphone Volume Down", ""),
		AudioKey(Setting::Key::VoiceOverVolumeDown, "Voice-Over Volume Down", ""),
		AudioKey(Setting::Key::SFXVolumeDown, "SFX Volume Down", ""),
		AudioKey(Setting::Key::DisplayMixer, "Display Mixer", "P"),
		AudioKey(Setting::Key::MuteMaster, "Mute / Unmute Master", ""),
		AudioKey(Setting::Key::MuteSong, "Mute / Unmute Song", ""),
		AudioKey(Setting::Key::MutePlayer1, "Mute / Unmute Player 1 (in song)", ""),
		AudioKey(Setting::Key::MutePlayer2, "Mute / Unmute Player 2 (in song)", ""),
		AudioKey(Setting::Key::MuteMicrophone, "Mute / Unmute Microphone", ""),
		AudioKey(Setting::Key::MuteVoiceOver, "Mute / Unmute Voice-Over", ""),
		AudioKey(Setting::Key::MuteSFX, "Mute / Unmute SFX", ""),
		AudioKey(Setting::Key::ChangedSelectedVolume, "Change Selected Volume", "B"),
	};
}

void VolumeDisplayMod::OnInitialize(ModContext& c) {
	auto commands = c.Commands();
	const auto volumeEnabled = [](const ModContext& context, const KeyEvent&) { return context.IsOn(Setting::VolumeControlEnabled); };

	const auto canMutePlayer = [](const ModContext& context, const KeyEvent&) {
		const auto phase = GameState::IsInSong() ? Framework::GamePhase::Song : Framework::GamePhase::Menu;
		return context.IsOn(Setting::VolumeControlEnabled) && PlayerMute::CanToggle(phase, GameState::GetCurrentMenu());
	};

	for (size_t index = 0; index < mutes.size(); ++index) {
		const auto canMute = mutes[index].songOnly
			? Framework::KeyPredicate(canMutePlayer)
			: Framework::KeyPredicate(volumeEnabled);
		commands.BindSetting(mutes[index].key, KeyEdge::Up,
			Availability::Active,
			[this, index](ModContext&, const KeyEvent&) { ToggleMute(index); },
			canMute, std::string("Mute ") + mutes[index].name);
	}

	commands.BindSetting(Setting::Key::DisplayMixer, KeyEdge::Up,
		Availability::Active,
		[this](ModContext&, const KeyEvent&) { showMixer = false; });

	commands.BindSetting(Setting::Key::ChangedSelectedVolume, KeyEdge::Up,
		Availability::Active,
		[this](ModContext&, const KeyEvent&) {
			currentIndex = (currentIndex + 1) % static_cast<int>(channels.size());
		}, volumeEnabled);

	commands.BindSetting(Setting::Key::DisplayMixer, KeyEdge::Down,
		Availability::Active,
		[this](ModContext&, const KeyEvent&) { showMixer = true; },
		volumeEnabled, "Display Mixer");

	for (int index = 0; index < static_cast<int>(channels.size()); ++index) {
		commands.BindSetting(channels[index].key, KeyEdge::Down,
			Availability::Active,
			[this, index](ModContext& context, const KeyEvent& event) {
				ChangeVolume(context, index, event.control);
			}, volumeEnabled);

		commands.BindSetting(channels[index].downKey, KeyEdge::Down,
			Availability::Active,
			[this, index](ModContext& context, const KeyEvent&) {
				ChangeVolume(context, index, true);
			}, volumeEnabled);
	}
}

void VolumeDisplayMod::ToggleMute(size_t index) {
	const Mute& target = mutes[index];
	auto& mute = channelMutes[index];

	const float volume = mute.Toggle(VolumeControl::CurrentVolume(target.channel));
	VolumeControl::SetVolume(target.channel, volume);

	mutePopups[index].Show(target.name, mute.IsMuted(), std::chrono::steady_clock::now());
}

void VolumeDisplayMod::ChangeVolume(const ModContext& c, int index, bool decrease) {
	const int interval = c.Int(Setting::VolumeControlInterval);
	const std::string channel(channels[index].channel);

	if (decrease) {
		VolumeControl::DecreaseVolume(interval, channel);
	}
	else {
		VolumeControl::IncreaseVolume(interval, channel);
	}

	RaisePopup(index);
}

void VolumeDisplayMod::RaisePopup(int index) {
	currentIndex = index;
	showPopup = true;
	popupRaised = std::chrono::steady_clock::now();
}

void VolumeDisplayMod::OnMenuTick(ModContext& c) {
	SyncPopup(c);
	SyncMixer(c);
}

void VolumeDisplayMod::OnSongTick(ModContext& c) {
	SyncPopup(c);
	SyncMixer(c);
}

// Published at order 0, above the mixer band.
void VolumeDisplayMod::SyncPopup(ModContext& c) {
	const auto now = std::chrono::steady_clock::now();
	for (int i = 0; i < static_cast<int>(mutes.size()); ++i) {
		Framework::HudText popup;
		popup.text = mutePopups[i].Text(now);
		popup.visible = !popup.text.empty();
		c.Hud().Set("mute-" + std::to_string(i), { Framework::HudAnchor::TopLeft, 1 + i }, std::move(popup));
	}

	const bool enabled = c.IsOn(Setting::VolumeControlEnabled);

	if (enabled && showPopup && PopupExpired()) {
		showPopup = false;
	}

	Framework::HudText snapshot;
	snapshot.visible = enabled && showPopup && !showMixer; // the held mixer already lists every channel
	if (snapshot.visible) {
		snapshot.text = LineFor(currentIndex);
	}

	c.Hud().Set("current-volume", { Framework::HudAnchor::TopLeft, 0 }, std::move(snapshot));
}

void VolumeDisplayMod::SyncMixer(ModContext& c) {
	const bool visible = c.IsOn(Setting::VolumeControlEnabled) && showMixer;

	for (int index = 0; index < static_cast<int>(channels.size()); ++index) {
		Framework::HudText line;
		line.visible = visible;
		if (visible) {
			line.text = LineFor(index);
		}

		c.Hud().Set("mixer-" + std::to_string(index), { Framework::HudAnchor::TopLeft, 10 + index }, std::move(line));
	}
}

std::string VolumeDisplayMod::LineFor(int index) const {
	const int volume = static_cast<int>(VolumeControl::CurrentVolume(channels[index].channel));
	return std::string(channels[index].label) + std::to_string(volume) + "%";
}

bool VolumeDisplayMod::PopupExpired() const {
	return std::chrono::steady_clock::now() - popupRaised > std::chrono::seconds(3);
}

static Framework::ModRegistrar<VolumeDisplayMod> _volumeDisplayReg;
