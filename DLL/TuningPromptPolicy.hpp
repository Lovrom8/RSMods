#pragma once

#include <array>
#include <cstddef>

// Decides when a player with no instrument input is asked whether to tune before a song.
// Each player is asked once per tuning: answering "not now", or leaving the tuner, marks that tuning as handled
// until a song with a different tuning, capo, cent offset or instrument comes up. Nothing here outlives the game session.
namespace TuningPromptPolicy {
	inline constexpr std::size_t kPlayers = 2;

	struct TuningKey {
		std::array<int, 6> offsets{};
		int capo = 0;
		int cents = 0;
		int instrument = 0;

		bool operator==(const TuningKey&) const = default;
	};

	class PromptState {
	public:
		// Records the tuning a player's next song needs. Returns whether that player should be asked.
		bool Observe(std::size_t player, const TuningKey& key) {
			if (!BeginCheck(player))
				return false;

			Player& state = players_[player];
			state.current = key;
			state.hasCurrent = true;
			pending_[player] = !(state.hasAcknowledged && state.acknowledged == key);
			return pending_[player];
		}

		// A player whose tuning couldn't be read is left to the game and not asked.
		void NotAsking(std::size_t player) {
			BeginCheck(player);
		}

		bool AnyPending() const {
			return pending_[0] || pending_[1];
		}

		bool SecondPlayerChecked() const {
			return secondPlayerChecked_;
		}

		// "Not now": every player who was asked plays this tuning without tuning.
		void Decline() {
			for (std::size_t i = 0; i < kPlayers; ++i) {
				if (pending_[i])
					Acknowledge(i);
			}
		}

		// "Yes": every player who was asked is sent to the tuner, and the tuning counts as handled once they leave it.
		void Accept() {
			for (std::size_t i = 0; i < kPlayers; ++i) {
				if (pending_[i])
					players_[i].awaitingTuner = true;
			}
		}

		// The tuner reported a player done, finished or skipped.
		void TunerFinished(std::size_t player) {
			if (player >= kPlayers || !players_[player].awaitingTuner)
				return;

			players_[player].awaitingTuner = false;
			Acknowledge(player);
		}

		void Reset() {
			*this = PromptState{};
		}

	private:
		struct Player {
			TuningKey current{};
			TuningKey acknowledged{};
			bool hasCurrent = false;
			bool hasAcknowledged = false;
			bool awaitingTuner = false;
		};

		// The first player is always checked first, so checking it starts a fresh question.
		bool BeginCheck(std::size_t player) {
			if (player >= kPlayers)
				return false;

			if (player == 0) {
				pending_ = {};
				secondPlayerChecked_ = false;
			}
			else {
				secondPlayerChecked_ = true;
			}
			pending_[player] = false;
			return true;
		}

		void Acknowledge(std::size_t player) {
			Player& state = players_[player];
			if (!state.hasCurrent)
				return;
			state.acknowledged = state.current;
			state.hasAcknowledged = true;
		}

		std::array<Player, kPlayers> players_{};
		std::array<bool, kPlayers> pending_{};
		bool secondPlayerChecked_ = false;
	};
}
