#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

// When Menu Speed runs at normal speed, and the clock it scales, with no game calls, so both are testable.
namespace MenuSpeedPolicy {
	// Gameplay that is not driven by a song timer, so the menu name alone keeps it at normal speed.
	inline constexpr std::array<std::string_view, 3> normalSpeedMenus = {
		"Guitarcade_Game",
		"SessionMode_Game",
		"GuidedExperience_Game"
	};

	constexpr int Speed(std::string_view menu, bool songPlaying, int multiplier) noexcept {
		if (songPlaying)
			return 1;

		for (const std::string_view normal : normalSpeedMenus) {
			if (menu.find(normal) != std::string_view::npos)
				return 1;
		}

		return multiplier;
	}

	// A clock that runs faster than the real one and never runs backwards. T is unsigned and may wrap.
	// One thread starts it and changes its speed; any thread may read it, and no call takes a lock.
	template <typename T>
	class ScaledClock {
		static_assert(std::atomic<T>::is_always_lock_free);

	public:
		void Start(T real) noexcept {
			newest_.store(real, std::memory_order_relaxed);
			Publish({ real, real, 1 });
		}

		void SetSpeed(T real, int factor) noexcept {
			const Anchor& anchor = anchors_[current_.load(std::memory_order_relaxed)];
			Publish({ real, Read(anchor.At(real)), factor });
		}

		T ReadAt(T real) noexcept {
			return Read(anchors_[current_.load(std::memory_order_acquire)].At(real));
		}

	private:
		using Signed = std::make_signed_t<T>;

		// Where the scaled time stood at one real time, and how fast it runs from there.
		struct Anchor {
			T real{};
			T scaled{};
			int factor = 1;

			T At(T now) const noexcept {
				const Signed elapsed = static_cast<Signed>(now - real);
				if (elapsed <= 0)
					return scaled;

				return static_cast<T>(scaled + static_cast<T>(elapsed) * static_cast<T>(factor));
			}
		};

		// Returns the later of the value and the newest one handed out, and remembers it.
		T Read(T value) noexcept {
			T newest = newest_.load(std::memory_order_relaxed);
			while (static_cast<Signed>(value - newest) > 0) {
				if (newest_.compare_exchange_weak(newest, value, std::memory_order_relaxed))
					return value;
			}

			return newest;
		}

		// A reader keeps using the anchor it picked up, so a new one goes into the next slot.
		void Publish(const Anchor& anchor) noexcept {
			const std::size_t next = (current_.load(std::memory_order_relaxed) + 1) % anchors_.size();
			anchors_[next] = anchor;
			current_.store(next, std::memory_order_release);
		}

		std::array<Anchor, 8> anchors_{};
		std::atomic<std::size_t> current_ = 0;
		std::atomic<T> newest_{};
	};
}
