#include "DetectionReference.hpp"

#include <cmath>

namespace Framework {
	namespace {
		// Closer than this, a stamp already holds its target; the game's x87 maths and ours round differently.
		constexpr float kSameHz = 0.001f;
	}

	float ReferenceHzOf(std::int32_t cents) {
		return 440.0f * std::exp2(static_cast<float>(cents) / 1200.0f);
	}

	bool PlausibleReference(float hz) {
		return std::isfinite(hz) && hz >= 100.0f && hz <= 1000.0f;
	}

	std::int32_t DetectionReference::OnBuilt(std::uintptr_t detection, std::int32_t cents) noexcept {
		Stamp& stamp = stamps_[reserved_.fetch_add(1, std::memory_order_relaxed) % kSlots];
		stamp.detection.store(detection, std::memory_order_relaxed);
		stamp.cents.store(cents, std::memory_order_relaxed);
		published_.fetch_add(1, std::memory_order_release);

		const bool playerTwo = detection != 0 && detection == playerTwo_.load(std::memory_order_relaxed);
		return cents + shifts_[playerTwo ? 1 : 0].load(std::memory_order_relaxed);
	}

	void DetectionReference::SetShift(std::uint32_t player, std::int32_t cents) {
		if (player < kDetectionPlayers)
			shifts_[player].store(cents, std::memory_order_relaxed);
	}

	std::int32_t DetectionReference::Shift(std::uint32_t player) const {
		return player < kDetectionPlayers ? shifts_[player].load(std::memory_order_relaxed) : 0;
	}

	void DetectionReference::Identify(std::uintptr_t playerOne) {
		if (!playerOne)
			return;

		// The allocator may hand the last song's player 2 object to this song's player 1.
		if (playerTwo_.load(std::memory_order_relaxed) == playerOne)
			playerTwo_.store(0, std::memory_order_relaxed);

		// Stamps older than the ring holds are already overwritten.
		const std::uint32_t published = published_.load(std::memory_order_acquire);
		if (published - consumed_ > kSlots)
			consumed_ = published - kSlots;

		for (; consumed_ != published; ++consumed_) {
			const Stamp& stamp = stamps_[consumed_ % kSlots];
			const std::uintptr_t detection = stamp.detection.load(std::memory_order_relaxed);
			const std::int32_t cents = stamp.cents.load(std::memory_order_relaxed);
			SortStamp(playerOne, detection, cents);
		}
	}

	// Until player 1's own object has been stamped, a stamp counts as player 1's, so an unexpected game build keeps
	// single player working; it is held, and becomes player 2's once player 1's arrives.
	void DetectionReference::SortStamp(std::uintptr_t playerOne, std::uintptr_t detection, std::int32_t cents) {
		if (detection == playerOne) {
			authored_[0] = ReferenceHzOf(cents);
			sawPlayerOne_ = true;
			if (unmatched_ && unmatched_->detection != playerOne)
				IdentifyPlayerTwo(unmatched_->detection, unmatched_->cents);

			unmatched_.reset();
			return;
		}

		if (sawPlayerOne_) {
			IdentifyPlayerTwo(detection, cents);
			return;
		}

		authored_[0] = ReferenceHzOf(cents);
		unmatched_ = Pending{ detection, cents };
	}

	void DetectionReference::IdentifyPlayerTwo(std::uintptr_t detection, std::int32_t cents) {
		playerTwo_.store(detection, std::memory_order_relaxed);
		authored_[1] = ReferenceHzOf(cents);
	}

	std::uintptr_t DetectionReference::PlayerTwo() const {
		return playerTwo_.load(std::memory_order_relaxed);
	}

	std::optional<float> DetectionReference::AuthoredHz(std::uint32_t player) const {
		return player < kDetectionPlayers ? authored_[player] : std::nullopt;
	}

	void DetectionReference::AdoptStamp(std::uint32_t player, float hz) {
		if (player < kDetectionPlayers && !authored_[player])
			authored_[player] = hz;
	}

	std::optional<float> DetectionReference::TargetHz(std::uint32_t player) const {
		const std::optional<float> authored = AuthoredHz(player);
		if (!authored)
			return std::nullopt;

		return *authored * std::exp2(static_cast<float>(Shift(player)) / 1200.0f);
	}

	std::optional<float> DetectionReference::Correction(std::uint32_t player, float stamped) {
		if (!CanBeStampOf(player, stamped))
			return std::nullopt;

		AdoptStamp(player, stamped);
		const std::optional<float> target = TargetHz(player);
		if (!target || std::fabs(stamped - *target) < kSameHz)
			return std::nullopt;

		return target;
	}

	// A stamp may still hold any earlier shift, which can take it far from what an arrangement is built with.
	bool DetectionReference::CanBeStampOf(std::uint32_t player, float hz) const {
		const std::optional<float> authored = AuthoredHz(player);
		if (!authored)
			return PlausibleReference(hz);
		if (!std::isfinite(hz) || hz <= 0.0f)
			return false;

		// One more cent than a shift may have, for rounding.
		return std::fabs(1200.0f * std::log2(hz / *authored)) <= static_cast<float>(kMaxDetectionShift + 1);
	}

	DetectionReference& Detection() {
		static DetectionReference instance;
		return instance;
	}
}
