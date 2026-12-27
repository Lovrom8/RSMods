#include "Framework/InputCapture.hpp"

#include <cstddef>
#include <cstdint>

using Framework::InputCapture;

namespace {
	// DIMOUSESTATE2 layout, without pulling dinput.h into a host-agnostic test.
	struct MouseState2 {
		int32_t x, y, z;
		uint8_t buttons[8];
	};
	static_assert(sizeof(MouseState2) == InputCapture::kMouseState2Size);

	struct KeyboardState {
		uint8_t keys[InputCapture::kKeyboardStateSize];
	};
	static_assert(sizeof(KeyboardState) == InputCapture::kKeyboardStateSize);

	// DIDEVICEOBJECTDATA: dwOfs, dwData, then the timestamp, sequence and application data.
	struct KeyboardEvent {
		uint32_t offset;
		uint32_t data;
		uint32_t timeStamp;
		uint32_t sequence;
		uintptr_t appData;
	};
	static_assert(offsetof(KeyboardEvent, data) == InputCapture::kObjectDataValueOffset);

	constexpr uint32_t kDown = 0x80;
	constexpr uint32_t kShift = 0x2A;
	constexpr uint32_t kEnter = 0x1C;

	KeyboardEvent Event(uint32_t offset, uint32_t data, uint32_t sequence = 0) {
		return { offset, data, 0, sequence, 0 };
	}

	MouseState2 Moving() { return { 5, -3, 120, { 0x80, 0, 0x80, 0, 0, 0, 0, 0x80 } }; }

	KeyboardState Pressed() {
		KeyboardState state{};
		state.keys[0x2A] = 0x80;
		state.keys[0x53] = 0x80;
		return state;
	}

	bool IsBlank(const MouseState2& s) {
		if (s.x || s.y || s.z)
			return false;
		for (uint8_t b : s.buttons) {
			if (b)
				return false;
		}
		return true;
	}

	bool IsBlank(const KeyboardState& state) {
		for (uint8_t key : state.keys) {
			if (key)
				return false;
		}
		return true;
	}
}

TEST(InputCapture, NotCapturedPassesThrough) {
	InputCapture ic;
	MouseState2 s = Moving();
	uint32_t count = 4;
	EXPECT_TRUE(!ic.FilterDeviceState(true, sizeof(s), &s) && s.z == 120) << "uncaptured state untouched";
	EXPECT_TRUE(!ic.FilterDeviceData(true, &count) && count == 4) << "uncaptured events untouched";

	KeyboardState keys = Pressed();
	count = 4;
	EXPECT_TRUE(!ic.FilterKeyboardDeviceState(true, sizeof(keys), &keys)
		&& keys.keys[0x2A] == 0x80) << "uncaptured keyboard state untouched";
	KeyboardEvent events[2] = { Event(kEnter, kDown), Event(kEnter, 0) };
	count = 2;
	EXPECT_TRUE(!ic.FilterKeyboardDeviceData(true, events, sizeof(KeyboardEvent), &count) && count == 2
		&& events[0].data == kDown) << "uncaptured keyboard events untouched";
}

TEST(InputCapture, CapturedBlanksMouse) {
	InputCapture ic;
	ic.SetMouseCaptured(true);
	MouseState2 s = Moving();
	EXPECT_TRUE(ic.FilterDeviceState(true, sizeof(s), &s) && IsBlank(s)) << "captured DIMOUSESTATE2 blanked";

	MouseState2 small = Moving();
	EXPECT_TRUE(ic.FilterDeviceState(true, InputCapture::kMouseStateSize, &small)
		&& small.x == 0 && small.z == 0 && small.buttons[3] == 0) << "captured DIMOUSESTATE blanked";
	EXPECT_TRUE(small.buttons[7] == 0x80) << "DIMOUSESTATE leaves bytes past its size";

	uint32_t count = 4;
	EXPECT_TRUE(ic.FilterDeviceData(true, &count) && count == 0) << "captured events dropped";
}

TEST(InputCapture, CapturedBlanksKeyboard) {
	InputCapture ic;
	ic.SetKeyboardCaptured(true);
	KeyboardState keys = Pressed();
	EXPECT_TRUE(ic.FilterKeyboardDeviceState(true, sizeof(keys), &keys) && IsBlank(keys)) << "captured keyboard state blanked";

	keys = Pressed();
	EXPECT_TRUE(!ic.FilterKeyboardDeviceState(true, sizeof(keys) - 1, &keys) && keys.keys[0x2A] == 0x80)
		<< "unexpected keyboard state size untouched";
}

TEST(InputCapture, CapturedKeyboardDataDropsPressesAndKeepsReleases) {
	InputCapture ic;
	ic.SetKeyboardCaptured(true);
	KeyboardEvent events[5] = {
		Event(kEnter, kDown, 1), Event(kShift, kDown, 2), Event(kEnter, 0, 3), Event(0x1E, kDown, 4), Event(kShift, 0, 5),
	};
	uint32_t count = 5;

	EXPECT_TRUE(ic.FilterKeyboardDeviceData(true, events, sizeof(KeyboardEvent), &count));
	EXPECT_EQ(count, 2u) << "only the two releases remain";
	EXPECT_TRUE(events[0].offset == kEnter && events[0].data == 0 && events[0].sequence == 3) << "release of Enter, whole event";
	EXPECT_TRUE(events[1].offset == kShift && events[1].data == 0 && events[1].sequence == 5) << "release of Shift, whole event";
}

TEST(InputCapture, CapturedKeyboardDataWithOnlyReleasesIsUnchanged) {
	InputCapture ic;
	ic.SetKeyboardCaptured(true);
	KeyboardEvent events[2] = { Event(kEnter, 0, 1), Event(kShift, 0, 2) };
	uint32_t count = 2;

	EXPECT_TRUE(!ic.FilterKeyboardDeviceData(true, events, sizeof(KeyboardEvent), &count));
	EXPECT_TRUE(count == 2 && events[1].sequence == 2) << "nothing to drop";
}

TEST(InputCapture, CapturedKeyboardDataOfAnyPressEmptiesTheBuffer) {
	InputCapture ic;
	ic.SetKeyboardCaptured(true);
	KeyboardEvent events[2] = { Event(kEnter, kDown), Event(kShift, kDown) };
	uint32_t count = 2;

	EXPECT_TRUE(ic.FilterKeyboardDeviceData(true, events, sizeof(KeyboardEvent), &count) && count == 0);
}

TEST(InputCapture, KeyboardDataStrideFollowsTheObjectSize) {
	InputCapture ic;
	ic.SetKeyboardCaptured(true);

	// DIDEVICEOBJECTDATA_DX3: 16 bytes, no application data.
	struct Dx3Event {
		uint32_t offset;
		uint32_t data;
		uint32_t timeStamp;
		uint32_t sequence;
	};
	Dx3Event events[3] = { { kEnter, kDown, 0, 1 }, { kEnter, 0, 0, 2 }, { kShift, kDown, 0, 3 } };
	uint32_t count = 3;

	EXPECT_TRUE(ic.FilterKeyboardDeviceData(true, events, sizeof(Dx3Event), &count));
	EXPECT_TRUE(count == 1 && events[0].sequence == 2) << "a 16-byte event keeps its own layout";

	KeyboardEvent tooSmall[1] = { Event(kEnter, kDown) };
	count = 1;
	EXPECT_TRUE(!ic.FilterKeyboardDeviceData(true, tooSmall, 4, &count) && count == 1) << "size too small to hold dwData";
}

TEST(InputCapture, OtherDevicesUntouched) {
	InputCapture ic;
	ic.SetMouseCaptured(true);
	MouseState2 s = Moving();
	uint32_t count = 4;
	EXPECT_TRUE(!ic.FilterDeviceState(false, sizeof(s), &s) && s.x == 5) << "keyboard state untouched";
	EXPECT_TRUE(!ic.FilterDeviceData(false, &count) && count == 4) << "keyboard events untouched";

	KeyboardState keys = Pressed();
	EXPECT_TRUE(!ic.FilterKeyboardDeviceState(true, sizeof(keys), &keys) && keys.keys[0x2A] == 0x80)
		<< "mouse capture leaves keyboard state untouched";
	KeyboardEvent press[1] = { Event(kEnter, kDown) };
	count = 1;
	EXPECT_TRUE(!ic.FilterKeyboardDeviceData(true, press, sizeof(KeyboardEvent), &count) && count == 1)
		<< "mouse capture leaves keyboard events untouched";

	// DIJOYSTATE: not a mouse format even if the device claims to be one.
	uint8_t joystick[80] = { 1 };
	EXPECT_TRUE(!ic.FilterDeviceState(true, sizeof(joystick), joystick) && joystick[0] == 1) << "unknown format untouched";
}

TEST(InputCapture, NullBuffersIgnored) {
	InputCapture ic;
	ic.SetMouseCaptured(true);
	EXPECT_TRUE(!ic.FilterDeviceState(true, InputCapture::kMouseStateSize, nullptr)) << "null state ignored";
	EXPECT_TRUE(!ic.FilterDeviceData(true, nullptr)) << "null count ignored";

	ic.SetKeyboardCaptured(true);
	EXPECT_TRUE(!ic.FilterKeyboardDeviceState(true, InputCapture::kKeyboardStateSize, nullptr)) << "null keyboard state ignored";
	KeyboardEvent press[1] = { Event(kEnter, kDown) };
	EXPECT_TRUE(!ic.FilterKeyboardDeviceData(true, press, sizeof(KeyboardEvent), nullptr)) << "null keyboard count ignored";
	uint32_t count = 1;
	EXPECT_TRUE(!ic.FilterKeyboardDeviceData(true, nullptr, sizeof(KeyboardEvent), &count) && count == 1)
		<< "null keyboard buffer ignored";
}

TEST(InputCapture, ReleaseRestoresInput) {
	InputCapture ic;
	ic.SetMouseCaptured(true);
	ic.SetMouseCaptured(false);
	MouseState2 s = Moving();
	EXPECT_TRUE(!ic.FilterDeviceState(true, sizeof(s), &s) && s.x == 5) << "released -> state passes";

	ic.SetKeyboardCaptured(true);
	ic.SetKeyboardCaptured(false);
	KeyboardState keys = Pressed();
	EXPECT_TRUE(!ic.FilterKeyboardDeviceState(true, sizeof(keys), &keys) && keys.keys[0x2A] == 0x80)
		<< "released -> keyboard state passes";
}
