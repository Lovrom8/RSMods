#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

// How fast Menu Speed runs on each screen, and the clock it scales, with no game calls, so both are testable.
namespace MenuSpeedPolicy {
	// The game runs its own logic by the clock on these, and videos keep time with their sound.
	inline constexpr std::array<std::string_view, 3> normalSpeedMenus = {
		"SessionMode_Game",
		"GuidedExperience_Game",
		"VideoPlayer"
	};

	// songFactor is 1 unless the player asked for faster animations in songs. Pause menus and tuners are menus.
	// Guitarcade keeps one menu name for its rounds and score screens, so the caller says whether a round is on.
	constexpr int Speed(std::string_view menu, int menuFactor, int songFactor, bool guitarcadeRound) noexcept {
		for (const std::string_view normal : normalSpeedMenus) {
			if (menu.find(normal) != std::string_view::npos)
				return 1;
		}

		if (menu.find("Guitarcade_Game") != std::string_view::npos)
			return guitarcadeRound ? 1 : menuFactor;

		return menu.ends_with("_Game") ? songFactor : menuFactor;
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
			const Anchor anchor = Snapshot([] {});
			Publish({ real, Read(anchor.At(real)), factor });
		}

		T ReadAt(T real) noexcept {
			return ReadAt(real, [] {});
		}

		// pause runs halfway through the copy, so tests can change the speed there.
		template <typename Pause>
		T ReadAt(T real, Pause pause) noexcept {
			return Read(Snapshot(pause).At(real));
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

		// The version is odd while the fields are being written.
		struct Slot {
			std::atomic<std::uint32_t> version = 0;
			std::atomic<T> real{};
			std::atomic<T> scaled{};
			std::atomic<int> factor = 1;
		};

		// A torn copy is thrown away and read again. The writer fills the other slot, so a reader never waits on it.
		template <typename Pause>
		Anchor Snapshot(Pause pause) const noexcept {
			for (;;) {
				const Slot& slot = slots_[current_.load(std::memory_order_acquire)];
				const std::uint32_t before = slot.version.load(std::memory_order_acquire);
				Anchor anchor;
				anchor.real = slot.real.load(std::memory_order_relaxed);
				pause();
				anchor.scaled = slot.scaled.load(std::memory_order_relaxed);
				anchor.factor = slot.factor.load(std::memory_order_relaxed);
				std::atomic_thread_fence(std::memory_order_acquire);

				if ((before & 1u) == 0 && slot.version.load(std::memory_order_relaxed) == before)
					return anchor;
			}
		}

		// Returns the later of the value and the newest one handed out, and remembers it.
		T Read(T value) noexcept {
			T newest = newest_.load(std::memory_order_relaxed);
			while (static_cast<Signed>(value - newest) > 0) {
				if (newest_.compare_exchange_weak(newest, value, std::memory_order_relaxed))
					return value;
			}

			return newest;
		}

		void Publish(const Anchor& anchor) noexcept {
			const std::size_t next = current_.load(std::memory_order_relaxed) ^ 1u;
			Slot& slot = slots_[next];
			const std::uint32_t version = slot.version.load(std::memory_order_relaxed);

			slot.version.store(version + 1, std::memory_order_relaxed);
			std::atomic_thread_fence(std::memory_order_release);
			slot.real.store(anchor.real, std::memory_order_relaxed);
			slot.scaled.store(anchor.scaled, std::memory_order_relaxed);
			slot.factor.store(anchor.factor, std::memory_order_relaxed);
			slot.version.store(version + 2, std::memory_order_release);

			current_.store(next, std::memory_order_release);
		}

		std::array<Slot, 2> slots_{};
		std::atomic<std::size_t> current_ = 0;
		std::atomic<T> newest_{};
	};
}
