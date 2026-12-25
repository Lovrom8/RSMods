#pragma once

#include <chrono>
#include <string>
#include <string_view>
#include <vector>

#include "PlaybackNormalizer.hpp"
#include "PreviewSession.hpp"
#include "RSModsSdk.hpp"
#include "SongLibrary.hpp"
#include "SongSession.hpp"
#include "StatusWindow.hpp"

namespace AudioNorm {
	// Plays every song and every preview equally loud, and remembers each one's level for the next time.
	class AudioNormalizationMod final : public RSModsSdk::Mod {
	public:
		std::string_view Id() const override { return "AudioNormalization"; }
		RSModsSdk::SettingDefs Settings() const override;
		std::vector<std::string_view> Needs() const override;
		bool IsEnabled(const RSModsSdk::Context& ctx) const override;

		void OnInitialize(RSModsSdk::Context& ctx) override;
		void OnShutdown(RSModsSdk::Context& ctx) override;
		void OnSettingsChanged(RSModsSdk::Context& ctx) override;
		void OnDisabled(RSModsSdk::Context& ctx) override;
		void OnMenuTick(RSModsSdk::Context& ctx) override;
		void OnSongEnter(RSModsSdk::Context& ctx) override;
		void OnSongTick(RSModsSdk::Context& ctx) override;
		void OnSongExit(RSModsSdk::Context& ctx) override;

	private:
		void OpenLibrary(RSModsSdk::Context& ctx);
		void Stop(RSModsSdk::Context& ctx);

		void OnLouderKey(RSModsSdk::Context& ctx);
		void OnQuieterKey(RSModsSdk::Context& ctx);
		void OnResetKey(RSModsSdk::Context& ctx);
		void HandleButton(RSModsSdk::Context& ctx);
		[[nodiscard]] bool CanAdjust(const RSModsSdk::Context& ctx) const;

		void UpdatePreview(RSModsSdk::Context& ctx);
		void StartSong(const RSModsSdk::Context& ctx, const std::string& songKey);
		void LogSources(const RSModsSdk::Context& ctx) const;
		void Nudge(RSModsSdk::Context& ctx, float db);
		void AskToReset(RSModsSdk::Context& ctx);
		void StopAsking(RSModsSdk::Context& ctx);
		void ResetSong(RSModsSdk::Context& ctx);

		void Say(std::string text);
		void ShowMessage(RSModsSdk::Context& ctx);
		void ShowStatus(RSModsSdk::Context& ctx);

		SongLibrary library_;
		PlaybackNormalizer playback_;
		SongSession song_{ playback_, library_ };
		PreviewSession preview_{ playback_, library_ };
		StatusWindow window_{ playback_ };

		// The player's switch as of the last settings change. The mod goes on for a moment after it is switched off.
		bool switchedOn_ = false;
		std::chrono::steady_clock::time_point fadedOutAt_;

		bool hasWindows_ = false;
		bool askingToReset_ = false;

		std::string message_;
		std::chrono::steady_clock::time_point messageUntil_;
	};
}
