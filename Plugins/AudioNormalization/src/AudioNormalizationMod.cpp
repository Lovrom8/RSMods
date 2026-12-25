#include "AudioNormalizationMod.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <stdexcept>
#include <utility>

using RSModsSdk::Context;
using RSModsSdk::SettingDef;
using RSModsSdk::SettingDefs;

namespace AudioNorm {
	namespace {
		constexpr char kSection[] = "Plugin.AudioNormalization";

		constexpr char kEnabled[] = "AudioNormalizationEnabled";
		constexpr char kTargetLufs[] = "AudioNormalizationTargetLufs";
		constexpr char kMaxBoostDb[] = "AudioNormalizationMaxBoostDb";
		constexpr char kMaxCutDb[] = "AudioNormalizationMaxCutDb";
		constexpr char kPreviews[] = "AudioNormalizationPreviews";
		constexpr char kPreviewOffsetDb[] = "AudioNormalizationPreviewOffsetDb";
		constexpr char kShowHud[] = "AudioNormalizationShowHud";
		constexpr char kShowGraph[] = "AudioNormalizationLiveMeter";
		constexpr char kLouderKey[] = "AudioNormalizationTrimUpKey";
		constexpr char kQuieterKey[] = "AudioNormalizationTrimDownKey";
		constexpr char kResetKey[] = "AudioNormalizationResetKey";

		constexpr auto kMessageTime = std::chrono::seconds(4);

		// Long enough for the largest cut of a preview to be undone.
		constexpr auto kFadeOutTime = std::chrono::milliseconds(1200);

		SettingDef Toggle(std::string_view key, std::string_view label, std::string_view fallback) {
			return Framework::Toggle(key, label).Ini(kSection, key).Default(fallback);
		}

		SettingDef Number(std::string_view key, std::string_view label, std::string_view fallback, int least, int most) {
			return Framework::Numeric(key, label).Ini(kSection, key).Default(fallback).Range(least, most).WithVisibleWhen(kEnabled);
		}

		SettingDef Key(std::string_view key, std::string_view label, std::string_view fallback) {
			return Framework::KeyBind(key, label, fallback).Ini(kSection, key).ListedUnder(kEnabled);
		}

		GainRange SongRange(const Context& ctx) {
			GainRange range;
			range.targetLufs = static_cast<float>(ctx.Int(kTargetLufs));
			range.maxBoostDb = static_cast<float>(std::max(0, ctx.Int(kMaxBoostDb)));
			range.maxCutDb = static_cast<float>(std::max(0, ctx.Int(kMaxCutDb)));
			return range;
		}

		// Previews differ more from each other than songs do, so their gain goes further. A limit of 0 stays 0.
		GainRange PreviewRange(const Context& ctx) {
			GainRange range = SongRange(ctx);
			range.targetLufs += static_cast<float>(std::min(0, ctx.Int(kPreviewOffsetDb)));
			if (range.maxBoostDb > 0.0f)
				range.maxBoostDb = std::min(range.maxBoostDb + 8.0f, 20.0f);
			if (range.maxCutDb > 0.0f)
				range.maxCutDb = std::min(range.maxCutDb + 8.0f, 30.0f);

			return range;
		}

		// The song that is playing, or whose preview played last. Empty while the game can't say.
		std::string CurrentSongKey(const Context& ctx) {
			const auto state = ctx.State();
			return state ? state->songKey : std::string();
		}

		std::array<char, 16> KeyLabel(const Context& ctx, std::string_view setting) {
			std::string name = ctx.Value(setting);
			if (name.starts_with("VK_"))
				name.erase(0, 3);

			std::array<char, 16> label{};
			name.copy(label.data(), label.size() - 1);
			return label;
		}
	}

	SettingDefs AudioNormalizationMod::Settings() const {
		return {
			Toggle(kEnabled, "Audio Normalization", "on")
				.Hint("Plays quiet and loud songs at the same volume, and remembers each song for next time. "
					"Your guitar's volume doesn't change.")
				.Heading(Framework::SettingHeading::Audio),
			Number(kTargetLufs, "Target Volume (LUFS)", "-16", -30, -8)
				.Hint("How loud songs are after normalization. Closer to 0 is louder: -20 is about as loud as the game's own songs, "
					"-16 as loud as a YouTube video."),
			Number(kMaxBoostDb, "Max Boost (dB)", "12", 0, 18)
				.Hint("How far a quiet song may be turned up. Peaks that would clip are rounded off."),
			Number(kMaxCutDb, "Max Cut (dB)", "18", 0, 24)
				.Hint("How far a loud song may be turned down."),
			Toggle(kPreviews, "Normalize Song Previews", "on")
				.Hint("Evens out the previews in the song lists too.")
				.WithVisibleWhen(kEnabled),
			Number(kPreviewOffsetDb, "Preview Volume Offset (dB)", "-12", -24, 0)
				.Hint("How much quieter previews are than songs. -12 is about as loud as the game's own previews."),
			Toggle(kShowHud, "Show Volume Changes On Screen", "on")
				.Hint("Briefly shows the adjustment at the bottom right when a song starts or its volume changes.")
				.WithVisibleWhen(kEnabled),
			Toggle(kShowGraph, "Always Show Volume Graph", "off")
				.Hint("Keeps a small graph of the original and the adjusted volume at the bottom right. "
					"The in-game menu has a larger one.")
				.WithVisibleWhen(kEnabled),
			Key(kLouderKey, "Song Louder (+1 dB) / Confirm Reset", "K"),
			Key(kQuieterKey, "Song Quieter (-1 dB) / Cancel Reset", "J"),
			Key(kResetKey, "Reset Song Volume", "H"),
		};
	}

	// Without the settings it would stay off, and only the game's state says which song is playing.
	std::vector<std::string_view> AudioNormalizationMod::Needs() const {
		return { RS_PLAYBACK_INTERFACE, RS_GAME_INTERFACE, RS_SETTINGS_INTERFACE };
	}

	// RSMods stops calling the audio code the moment a mod is off, and the volume would jump back with a click. So it
	// stays on until its gain has faded out.
	bool AudioNormalizationMod::IsEnabled(const Context& ctx) const {
		return ctx.IsOn(kEnabled) || std::chrono::steady_clock::now() < fadedOutAt_;
	}

	// --- Starting and stopping ---

	void AudioNormalizationMod::OnInitialize(Context& ctx) {
		if (!ctx.AddProcessor(playback_))
			throw std::runtime_error("RSMods can't get at the game's playback, so volumes stay as they are");

		switchedOn_ = ctx.IsOn(kEnabled);
		OpenLibrary(ctx);
		hasWindows_ = window_.Register(ctx);
		if (!hasWindows_)
			ctx.Log("This RSMods has another version of ImGui, so there is no volume graph and the reset key doesn't ask", RSLogWarning);

		ctx.BindKey(kLouderKey, [this](Context& context) { OnLouderKey(context); });
		ctx.BindKey(kQuieterKey, [this](Context& context) { OnQuieterKey(context); });
		ctx.BindKey(kResetKey, [this](Context& context) { OnResetKey(context); }, { .edge = RSEdgeUp });
	}

	void AudioNormalizationMod::OpenLibrary(Context& ctx) {
		const std::filesystem::path folder = ctx.Folder();
		if (folder.empty()) {
			ctx.Log("The plugin's folder isn't known, so measured volumes last until the game closes", RSLogWarning);
			return;
		}

		const std::size_t songs = library_.Open(folder / "AudioNormalization_Cache.txt");
		ctx.Log(std::format("Loaded the volume of {} songs", songs));
	}

	void AudioNormalizationMod::OnShutdown(Context&) {
		preview_.Leave();
		song_.Leave();
		library_.Close();
	}

	void AudioNormalizationMod::OnDisabled(Context& ctx) {
		Stop(ctx);
	}

	void AudioNormalizationMod::Stop(Context& ctx) {
		StopAsking(ctx);
		song_.Leave();
		preview_.Leave();
		playback_.SetMode(Mode::Off);
		message_.clear();
		ShowMessage(ctx);
		ShowStatus(ctx);
	}

	void AudioNormalizationMod::OnSettingsChanged(Context& ctx) {
		const bool wasOn = std::exchange(switchedOn_, ctx.IsOn(kEnabled));
		if (switchedOn_) {
			fadedOutAt_ = {};
			song_.SetRange(SongRange(ctx));
		}
		else if (wasOn) {
			fadedOutAt_ = std::chrono::steady_clock::now() + kFadeOutTime;
			Stop(ctx);
		}
	}

	// --- Menus ---

	void AudioNormalizationMod::OnMenuTick(Context& ctx) {
		if (!switchedOn_)
			return;

		if (!ctx.IsOn(kPreviews)) {
			preview_.Leave();
			playback_.SetMode(Mode::Menu);
		}
		else if (ctx.State()) {
			// A preview starts within a moment of its song being selected.
			ctx.RequestFastTick();
			UpdatePreview(ctx);
		}

		HandleButton(ctx);
		ShowMessage(ctx);
		ShowStatus(ctx);
	}

	void AudioNormalizationMod::UpdatePreview(Context& ctx) {
		const std::string songKey = CurrentSongKey(ctx);
		const GainRange range = PreviewRange(ctx);
		if (!preview_.Update(songKey, range))
			return;

		const PreviewReading& reading = preview_.Reading();
		ctx.Log(std::format("{}: preview of {:.1f} LUFS, so {:+.1f} dB from now on. It was noticed {} ms after it started", songKey,
			reading.lufs, range.GainFor(reading.lufs), reading.noticedAfterMs));
	}

	// --- Songs ---

	void AudioNormalizationMod::OnSongEnter(Context&) {
		if (!switchedOn_)
			return;

		preview_.Leave();
		song_.Enter();
	}

	void AudioNormalizationMod::OnSongTick(Context& ctx) {
		if (!switchedOn_)
			return;

		const std::string songKey = CurrentSongKey(ctx);
		if (!songKey.empty() && songKey != song_.SongKey())
			StartSong(ctx, songKey);

		if (song_.Update(SongRange(ctx))) {
			Say(std::format("Volume: {:+.1f} dB (saved)", song_.GainDb()));
			ctx.Log(std::format("{}: {:.1f} LUFS through a mixer gain of {:+.1f} dB, so {:+.1f} dB from now on", songKey, song_.Lufs(),
				song_.Mixer().Db(), song_.GainDb()));
		}

		HandleButton(ctx);
		ShowMessage(ctx);
		ShowStatus(ctx);
	}

	void AudioNormalizationMod::StartSong(const Context& ctx, const std::string& songKey) {
		LogSources(ctx);
		song_.Start(songKey, SongRange(ctx));

		if (song_.Percent() == 0)
			Say("Volume: measuring...");
		else if (song_.Complete())
			Say(std::format("Volume: {:+.1f} dB", song_.GainDb()));
		else
			Say(std::format("Volume: {:+.1f} dB, {}% measured", song_.GainDb(), song_.Percent()));
	}

	void AudioNormalizationMod::OnSongExit(Context& ctx) {
		StopAsking(ctx);
		LogSources(ctx);
		song_.Leave();
		playback_.SetMode(Mode::Menu);
		message_.clear();
	}

	// A song that stays too loud or too quiet may have been taken for another stream.
	void AudioNormalizationMod::LogSources(const Context& ctx) const {
		if (song_.Playing())
			ctx.Log(std::format("{}: {}% measured, {}", song_.SongKey(), song_.Percent(), song_.Sources()));
	}

	// --- Keys and buttons ---

	bool AudioNormalizationMod::CanAdjust(const Context& ctx) const {
		const auto state = ctx.State();
		return song_.Playing() && state && !state->paused;
	}

	void AudioNormalizationMod::OnLouderKey(Context& ctx) {
		if (askingToReset_)
			ResetSong(ctx);
		else if (CanAdjust(ctx))
			Nudge(ctx, 1.0f);
	}

	void AudioNormalizationMod::OnQuieterKey(Context& ctx) {
		if (askingToReset_)
			StopAsking(ctx);
		else if (CanAdjust(ctx))
			Nudge(ctx, -1.0f);
	}

	void AudioNormalizationMod::OnResetKey(Context& ctx) {
		if (askingToReset_)
			StopAsking(ctx);
		else if (CanAdjust(ctx))
			AskToReset(ctx);
	}

	void AudioNormalizationMod::HandleButton(Context& ctx) {
		const Button button = window_.TakePress();
		if (button == Button::ResetPreview && !song_.Playing())
			preview_.Forget(PreviewRange(ctx));
		if (!song_.Playing())
			return;

		if (button == Button::Louder)
			Nudge(ctx, 1.0f);
		else if (button == Button::Quieter)
			Nudge(ctx, -1.0f);
		else if (button == Button::ResetSong)
			ResetSong(ctx);
	}

	void AudioNormalizationMod::Nudge(Context& ctx, float db) {
		const bool moved = song_.Nudge(db, SongRange(ctx));
		Say(std::format("Volume: {:+.1f} dB ({})", song_.GainDb(), moved ? "yours" : "limit"));
	}

	// The song waits for the answer. Without windows there is nothing to ask with.
	void AudioNormalizationMod::AskToReset(Context& ctx) {
		if (!hasWindows_) {
			ResetSong(ctx);
			return;
		}

		ctx.PauseSong(true);
		askingToReset_ = true;
	}

	void AudioNormalizationMod::StopAsking(Context& ctx) {
		if (!askingToReset_)
			return;

		ctx.PauseSong(false);
		askingToReset_ = false;
	}

	void AudioNormalizationMod::ResetSong(Context& ctx) {
		StopAsking(ctx);
		song_.Forget();
		ctx.RestartSong();
		Say("Volume: measuring again...");
	}

	// --- On screen ---

	void AudioNormalizationMod::Say(std::string text) {
		message_ = std::move(text);
		messageUntil_ = std::chrono::steady_clock::now() + kMessageTime;
	}

	void AudioNormalizationMod::ShowMessage(Context& ctx) {
		RSModsSdk::HudText line;
		line.anchor = RSHudBottomRight;
		line.order = 20;
		line.text = message_;
		line.visible = ctx.IsOn(kShowHud) && !message_.empty() && std::chrono::steady_clock::now() < messageUntil_;
		ctx.SetHud("audio-normalization", line);
	}

	void AudioNormalizationMod::ShowStatus(Context& ctx) {
		Status status;
		status.graphAlwaysShown = ctx.IsOn(kShowGraph);
		status.askingToReset = askingToReset_;
		status.confirmKey = KeyLabel(ctx, kLouderKey);
		status.cancelKey = KeyLabel(ctx, kQuieterKey);
		status.resetKey = KeyLabel(ctx, kResetKey);

		if (song_.Playing()) {
			status.subject = Status::Subject::Song;
			status.complete = song_.Complete();
			status.percent = song_.Percent();
			status.lufs = song_.Lufs();
			status.targetLufs = SongRange(ctx).targetLufs;
		}
		else if (preview_.Any()) {
			const PreviewReading& reading = preview_.Reading();
			status.subject = Status::Subject::Preview;
			status.complete = preview_.Complete();
			status.percent = std::min(reading.blocks * 100 / reading.neededBlocks, 99u);
			status.lufs = reading.lufs;
			status.targetLufs = PreviewRange(ctx).targetLufs;
		}

		window_.Show(status);
	}
}
