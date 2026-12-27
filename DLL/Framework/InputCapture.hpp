#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace Framework {
	// Keeps overlay input away from the game. Rocksmith reads the mouse and keyboard through DirectInput,
	// so swallowing WM_ messages isn't enough. The host patches dinput8 (DirectInputCapture) and routes
	// each read through the filters below; the render thread sets capture flags once per ImGui frame.
	class InputCapture {
	public:
		// DIMOUSESTATE / DIMOUSESTATE2: three LONG axes, then 4 or 8 button bytes.
		static constexpr uint32_t kMouseStateSize = 16;
		static constexpr uint32_t kMouseState2Size = 20;
		static constexpr uint32_t kKeyboardStateSize = 256;
		static constexpr uint32_t kObjectDataValueOffset = 4;
		static constexpr uint32_t kObjectDataPrefixSize = 8;
		static constexpr uint32_t kKeyDownBit = 0x80;

		void SetMouseCaptured(bool captured) { mouseCaptured.store(captured, std::memory_order_relaxed); }
		[[nodiscard]] bool IsMouseCaptured() const { return mouseCaptured.load(std::memory_order_relaxed); }
		void SetKeyboardCaptured(bool captured) { keyboardCaptured.store(captured, std::memory_order_relaxed); }
		[[nodiscard]] bool IsKeyboardCaptured() const { return keyboardCaptured.load(std::memory_order_relaxed); }

		// Wheel is blanked too: scrolling a panel used to scroll the song list behind it.
		bool FilterDeviceState(bool isMouse, uint32_t size, void* state) const {
			if (!isMouse || state == nullptr || !IsMouseCaptured())
				return false;

			if (size != kMouseStateSize && size != kMouseState2Size)
				return false;

			std::memset(state, 0, size);
			return true;
		}

		// GetDeviceData. Every buffered event goes, so a press and its release never split between overlay and game.
		bool FilterDeviceData(bool isMouse, uint32_t* itemCount) const {
			if (!isMouse || itemCount == nullptr || !IsMouseCaptured())
				return false;

			*itemCount = 0;
			return true;
		}

		bool FilterKeyboardDeviceState(bool isKeyboard, uint32_t size, void* state) const {
			if (!isKeyboard || state == nullptr || size != kKeyboardStateSize || !IsKeyboardCaptured())
				return false;

			std::memset(state, 0, size);
			return true;
		}

		// GetDeviceData for the keyboard. Key presses are removed and releases kept, so a key that went down
		// before the capture started does not stay down in the game. `objectSize` is the size of one
		// DIDEVICEOBJECTDATA, which starts with dwOfs and dwData; a press has the high bit of dwData set.
		bool FilterKeyboardDeviceData(bool isKeyboard, void* data, uint32_t objectSize, uint32_t* itemCount) const {
			if (!isKeyboard || data == nullptr || itemCount == nullptr || !IsKeyboardCaptured())
				return false;

			if (objectSize < kObjectDataPrefixSize)
				return false;

			auto* events = static_cast<unsigned char*>(data);
			uint32_t kept = 0;
			for (uint32_t index = 0; index < *itemCount; ++index) {
				unsigned char* event = events + static_cast<size_t>(index) * objectSize;
				uint32_t value = 0;
				std::memcpy(&value, event + kObjectDataValueOffset, sizeof(value));
				if ((value & kKeyDownBit) != 0)
					continue;

				if (kept != index)
					std::memmove(events + static_cast<size_t>(kept) * objectSize, event, objectSize);

				++kept;
			}

			const bool changed = kept != *itemCount;
			*itemCount = kept;
			return changed;
		}

	private:
		std::atomic<bool> mouseCaptured{ false };
		std::atomic<bool> keyboardCaptured{ false };
	};

	inline InputCapture& Input() {
		static InputCapture instance;
		return instance;
	}
}
