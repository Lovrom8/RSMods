#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <optional>

namespace Framework {
	// Player 1 and player 2, as rsmods.detection numbers them.
	inline constexpr std::uint32_t kDetectionPlayers = 2;

	// How far a mod may move a reference, in cents either way.
	inline constexpr std::int32_t kMaxDetectionShift = 2400;

	// 440 * 2^(cents / 1200): what the game builds note detection's reference from an arrangement's cent offset.
	float ReferenceHzOf(std::int32_t cents);

	// Whether a value read out of a detection object can be its reference; a misidentified object fails this.
	bool PlausibleReference(float hz);

	// Note detection's reference for each player, moved by the mod that claims "tuning-controller". The game builds
	// a reference once per arrangement on its loading thread, where the DLL's hook calls OnBuilt; everything else
	// runs on MainThread.
	class DetectionReference {
	public:
		// Loading thread: never allocates, locks or logs. Records the stamp for Identify and returns the cents the
		// game should build with. An object not yet known as player 2's takes player 1's shift.
		std::int32_t OnBuilt(std::uintptr_t detection, std::int32_t cents) noexcept;

		void SetShift(std::uint32_t player, std::int32_t cents);
		[[nodiscard]] std::int32_t Shift(std::uint32_t player) const;

		// Sorts the recorded stamps into players. `playerOne` is player 1's detection object, or 0 while the game
		// can't say, in which case the stamps wait. Any other object stamped after player 1's is player 2's.
		void Identify(std::uintptr_t playerOne);

		// Player 2's detection object, or 0 until a stamp identified it.
		[[nodiscard]] std::uintptr_t PlayerTwo() const;

		// The reference `player`'s arrangement was built with before any shift, in Hz.
		[[nodiscard]] std::optional<float> AuthoredHz(std::uint32_t player) const;

		// For an arrangement built before the hook went in, so never recorded: what is stamped is the authored
		// reference. Ignored once that player's is known.
		void AdoptStamp(std::uint32_t player, float hz);

		// What `player`'s stamp should read: the authored reference moved by the shift.
		[[nodiscard]] std::optional<float> TargetHz(std::uint32_t player) const;

		// What to write over `stamped`, read from `player`'s detection object. Nullopt when it already reads its target, or
		// can't be that player's reference.
		[[nodiscard]] std::optional<float> Correction(std::uint32_t player, float stamped);

	private:
		// The most recent stamps; a power of two, since slots are picked by masking a counter.
		static constexpr std::uint32_t kSlots = 8;

		struct Stamp {
			std::atomic<std::uintptr_t> detection{ 0 };
			std::atomic<std::int32_t> cents{ 0 };
		};

		struct Pending {
			std::uintptr_t detection = 0;
			std::int32_t cents = 0;
		};

		void SortStamp(std::uintptr_t playerOne, std::uintptr_t detection, std::int32_t cents);
		void IdentifyPlayerTwo(std::uintptr_t detection, std::int32_t cents);
		[[nodiscard]] bool CanBeStampOf(std::uint32_t player, float hz) const;

		// Written by OnBuilt; the published count moves only after its slot is filled.
		std::array<Stamp, kSlots> stamps_;
		std::atomic<std::uint32_t> reserved_{ 0 };
		std::atomic<std::uint32_t> published_{ 0 };

		// Read by OnBuilt, written on MainThread.
		std::array<std::atomic<std::int32_t>, kDetectionPlayers> shifts_{};
		std::atomic<std::uintptr_t> playerTwo_{ 0 };

		// MainThread only.
		std::uint32_t consumed_ = 0;
		bool sawPlayerOne_ = false;
		std::optional<Pending> unmatched_;
		std::array<std::optional<float>, kDetectionPlayers> authored_{};
	};

	DetectionReference& Detection();
}
