#pragma once

#include <algorithm>
#include <array>
#include <optional>
#include <string_view>
#include <utility>

#include "PluginHost.hpp"

// Which song rsmods.game reports. Pure, so the portable tests cover it.
namespace Framework::GameModes {
	using namespace std::string_view_literals;

	// How the names of the screens a song is chosen on end. Back on one, the player left the song's tuner without playing.
	inline constexpr std::array kSongChoiceEndings = {
		"Menu"sv, "_Main"sv, "_Hub"sv, "Options"sv, "_SongOptions_Arrangement"sv, "_SongOptions_Tone"sv, "_Songs"sv,
		"_SongList"sv, "_BandSettings"sv, "_BandsList"sv, "_InstrumentsList"sv, "CategoriesList"sv,
	};

	inline bool ChoosesSong(std::string_view menu) {
		return std::ranges::any_of(kSongChoiceEndings, [menu](std::string_view ending) { return menu.ends_with(ending); });
	}

	enum class SongSource { Tuner, Arrangement };

	// Follows the player from a song's tuner into the song. The tuner can't be read once it closes and the arrangement not
	// until the song has loaded, so in between the tuner's last reading stands. Its reference pitch stands until the
	// song's own can be read.
	class SongFollower {
	public:
		using Reading = PluginHost::SongReading;

		struct Screen {
			std::string_view menu;
			RSGameMode mode = RSModeOther;
			bool inSong = false;
			std::string_view songKey;
		};

		// Once per tick. `read` takes a SongSource and returns its reading, or nullopt while it can't be read.
		template <typename Read>
		std::optional<Reading> Follow(const Screen& screen, const Read& read) {
			if (screen.mode == RSModeSongTuner) {
				approaching_ = true;
				if (std::optional<Reading> tuner = read(SongSource::Tuner)) {
					KeepReference(*tuner);
					tuner_ = std::move(tuner);
				}
				return CurrentTuner(screen.songKey);
			}

			if (screen.inSong) {
				if (std::optional<Reading> song = read(SongSource::Arrangement)) {
					approaching_ = false;
					KeepReference(*song);
					return song;
				}
			}
			else if (screen.mode == RSModeScoreScreen || ChoosesSong(screen.menu))
				Forget();

			if (!approaching_)
				return std::nullopt;

			// A guitar that is in tune can pass the tuner before it was read.
			const std::optional<Reading>& tuner = CurrentTuner(screen.songKey);
			return tuner ? tuner : read(SongSource::Arrangement);
		}

	private:
		const std::optional<Reading>& CurrentTuner(std::string_view songKey) {
			if (tuner_ && tuner_->songKey != songKey)
				tuner_.reset();
			return tuner_;
		}

		void KeepReference(Reading& reading) const {
			const bool sameSong = tuner_ && tuner_->songKey == reading.songKey;
			if (reading.referenceHz == 0.0f && sameSong)
				reading.referenceHz = tuner_->referenceHz;
		}

		void Forget() {
			approaching_ = false;
			tuner_.reset();
		}

		bool approaching_ = false;
		std::optional<Reading> tuner_;
	};
}
