#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <type_traits>

namespace AudioNorm {
	// Hands the newest value from one thread to one other without locks: each side has a copy to itself, and the third
	// changes hands.
	template <typename T>
		requires std::is_trivially_copyable_v<T>
	class Latest {
	public:
		// The writing thread.
		void Write(const T& value) noexcept {
			copies_[writing_] = value;
			writing_ = shared_.exchange(writing_ | kFresh, std::memory_order_acq_rel) & kIndex;
		}

		// The reading thread. The reference holds until its next Read.
		const T& Read() noexcept {
			if (shared_.load(std::memory_order_acquire) & kFresh)
				reading_ = shared_.exchange(reading_, std::memory_order_acq_rel) & kIndex;

			return copies_[reading_];
		}

	private:
		static constexpr std::uint32_t kFresh = 4;
		static constexpr std::uint32_t kIndex = 3;

		std::array<T, 3> copies_{};
		std::uint32_t writing_ = 0;
		std::atomic<std::uint32_t> shared_{ 1 };
		std::uint32_t reading_ = 2;
	};
}
